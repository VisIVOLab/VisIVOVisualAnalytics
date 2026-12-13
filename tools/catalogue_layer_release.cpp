// Does removing a catalogue overlay of the image window give everything back (#889)?
//
// Builds overlays of the size of a Hi-GAL query (thousands of sources, each with a 49-vertex
// outline, a name and a hundred catalogue fields), puts them on a renderer as the window does,
// takes them off with removeFrom() + release() and drops the layer, then checks that
//   - every VTK object the layer made (actors, mappers, poly data, points, cells, label
//     actors) is destroyed (a vtkWeakPointer is null), and the renderer holds none of them;
//   - the heap in use (malloc zone statistics, which is what the program holds, not the
//     resident size the allocator may keep for itself) is back where it was, after the same
//     cycle repeated, so a leak shows as growth.
// No window and no OpenGL context are needed. Exit status 0 when everything is released.
//
// Build: cmake --build build --target catalogue_layer_release
// Run:   build/catalogue_layer_release [--sources 3000] [--cycles 5]

#include "CatalogueOverlayLayer.h"

#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkMapper.h>
#include <vtkPolyData.h>
#include <vtkPoints.h>
#include <vtkRenderer.h>
#include <vtkRenderWindow.h>
#include <vtkCellData.h>
#include <vtkTextActor.h>
#include <vtkUnsignedCharArray.h>
#include <vtkTextProperty.h>
#include <vtkWeakPointer.h>

#include "CatalogueTableModel.h"
#include "HeapHistogram.h"

#include <QApplication>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QPointer>
#include <QTreeView>
#include <QCoreApplication>
#include <QEventLoop>
#include <QFuture>
#include <QFutureWatcher>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtConcurrentRun>

#include <memory>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef __APPLE__
#include <malloc/malloc.h>
static std::size_t heapInUse()
{
    malloc_statistics_t s;
    malloc_zone_statistics(nullptr, &s);
    return s.size_in_use;
}
#else
#include <malloc.h>
static std::size_t heapInUse()
{
    return static_cast<std::size_t>(mallinfo().uordblks);
}
#endif

namespace {

void fill(CatalogueOverlayLayer &L, int sources)
{
    for (int i = 0; i < sources; ++i) {
        CatalogueOverlayEntry e;
        e.frame = CatalogueOverlayEntry::Frame::Image;
        e.shape = CatalogueOverlayEntry::Shape::Polyline;
        e.label = QStringLiteral("G%1.%2 (Band 250 um)").arg(i).arg(i * 7 % 1000);
        e.band = QStringLiteral("250");
        for (int f = 0; f < 100; ++f)
            e.extra.append({ QStringLiteral("column_%1").arg(f), QString::number(i * 0.001 * f, 'g', 10) });
        e.sedRows = { i, i + 1, i + 2 };
        std::vector<std::array<double, 2>> ring;
        for (int k = 0; k <= 48; ++k)
            ring.push_back({ i * 0.5 + k * 0.1, i * 0.25 + k * 0.05 });
        e.polyline = ring;
        L.entries.push_back(e);
        L.pixels.push_back(ring.front());
        L.sourceFirstPolyline.push_back(i);
        L.sourcePolylineCount.push_back(1);
        L.polylines.push_back(ring);
        L.polylineColors.push_back({ 255, 115, 38 });
        L.polylineBand.push_back(QStringLiteral("250"));
        L.labelTexts.push_back(e.label);
        L.labelIndices.push_back(i);
    }
    // What rebuildCatalogueOverlay() puts in the VTK objects.
    for (const auto &poly : L.polylines) {
        L.cells->InsertNextCell(static_cast<vtkIdType>(poly.size()));
        for (const auto &p : poly)
            L.cells->InsertCellPoint(L.points->InsertNextPoint(p[0], p[1], 0.0));
    }
    L.data->SetPoints(L.points);
    L.data->SetLines(L.cells);
    for (int i = 0; i < std::min(sources, 200); ++i) {   // the window draws at most 200 labels
        auto label = vtkSmartPointer<vtkTextActor>::New();
        label->SetInput("label");
        L.labelActors.push_back(label);
    }
}

struct Watched
{
    std::vector<vtkWeakPointer<vtkObject>> objects;
    void add(vtkObject *o)
    {
        if (o)
            objects.emplace_back(o);
    }
    int alive() const
    {
        int n = 0;
        for (const auto &w : objects)
            n += w.GetPointer() ? 1 : 0;
        return n;
    }
};

}   // namespace

/// What a VLKB query returns: every column of every row, as the worker builds it.
VlkbCatalogueRaw makeRaw(int sources)
{
    VlkbCatalogueRaw raw;
    raw.valid = true;
    for (int i = 0; i < sources; ++i) {
        VlkbCatalogueRaw::Ellipse e{};
        e.band = QStringLiteral("250");
        e.label = QStringLiteral("G%1 (Band 250 um)").arg(i);
        for (int f = 0; f < 100; ++f)
            e.fields.append({ QStringLiteral("column_%1").arg(f), QString::number(i * 0.001 * f, 'g', 10) });
        e.rows = { i, i + 1 };
        raw.ellipses.push_back(e);
    }
    return raw;
}

// The worker of a VLKB query as the window runs it: one QNetworkAccessManager per request,
// made and destroyed on the thread pool's thread (vlkbGet in vtkWindowImage_Catalogue.cpp).
// A local server answers, so no network is needed. Returns the bytes read.
QByteArray getOnWorkerThread(const QUrl &url)
{
    QNetworkAccessManager nam;
    QEventLoop loop;
    QNetworkReply *reply = nam.get(QNetworkRequest(url));
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    loop.exec();
    const QByteArray body = reply->readAll();
    reply->deleteLater();
    return body;
}

// Heap in use after `queries` requests of that kind, sampled every `step`. Plain http: the
// real service is https, whose TLS state this does not exercise.
void measureQueryWorker(int queries, int step, const QString &remoteUrl)
{
    QTcpServer server;
    server.listen(QHostAddress::LocalHost, 0);
    QObject::connect(&server, &QTcpServer::newConnection, [&server]() {
        QTcpSocket *socket = server.nextPendingConnection();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket]() {
            socket->readAll();
            const QByteArray body(200000, 'x');
            socket->write("HTTP/1.1 200 OK\r\nContent-Length: " + QByteArray::number(body.size())
                          + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
    });
    // A remote url (https) is what the window does; without one, the local server answers.
    const QUrl url = remoteUrl.isEmpty()
            ? QUrl(QStringLiteral("http://127.0.0.1:%1/tap").arg(server.serverPort()))
            : QUrl(remoteUrl);
    std::size_t first = 0;
    for (int q = 1; q <= queries; ++q) {
        QFutureWatcher<QByteArray> watcher;
        QEventLoop loop;
        QObject::connect(&watcher, &QFutureWatcher<QByteArray>::finished, &loop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run([url]() { return getOnWorkerThread(url); }));
        loop.exec();
        (void) watcher.result();
        QCoreApplication::processEvents();
        if (q == 2)
            first = heapInUse();   // after the one-off start-up allocations
        if (q % step == 0)
            std::printf("query %d: heap in use %.2f MB (%.2f MB more than after query 2)\n", q,
                        double(heapInUse()) / 1e6, q > 2 ? (double(heapInUse()) - double(first)) / 1e6 : 0.0);
    }
}

// The same cycle with an off-screen OpenGL render window (no window is shown): what drawing
// the overlay leaves behind once it is taken off, beyond the VTK objects.
void measureDrawn(int sources, int cycles)
{
    auto window = vtkSmartPointer<vtkRenderWindow>::New();
    window->SetOffScreenRendering(1);
    window->SetSize(800, 600);
    auto renderer = vtkSmartPointer<vtkRenderer>::New();
    window->AddRenderer(renderer);
    window->Render();
    std::printf("render window: %s, size %dx%d, drawn %s\n", window->GetClassName(), window->GetSize()[0],
                window->GetSize()[1], window->GetMapped() ? "mapped" : "offscreen");
    std::size_t first = 0;
    for (int c = 1; c <= cycles; ++c) {
        auto layer = CatalogueOverlayLayer::create();
        layer->addTo(renderer);
        fill(*layer, sources);
        {   // the band colours: one colour per outline, as rebuildCatalogueOverlay() sets them
            auto colours = vtkSmartPointer<vtkUnsignedCharArray>::New();
            colours->SetNumberOfComponents(3);
            colours->SetName("colors");
            for (int i = 0; i < sources; ++i) {
                const unsigned char rgb[3] = { static_cast<unsigned char>(i % 256), 115, 38 };
                colours->InsertNextTypedTuple(rgb);
            }
            layer->data->GetCellData()->SetScalars(colours);
            layer->actor->GetMapper()->SetScalarModeToUseCellData();
            layer->actor->GetMapper()->SetColorModeToDirectScalars();
            layer->actor->GetMapper()->ScalarVisibilityOn();
        }
        int k = 0;
        for (const auto &label : layer->labelActors) {   // as drawn when the labels are on
            label->SetInput(("G" + std::to_string(c * 1000 + k) + ".12 (Band 250 um)").c_str());
            label->GetTextProperty()->SetFontSize(12);
            label->GetTextProperty()->SetShadow(true);
            if (const char *font = std::getenv("VISIVO_TEST_FONT")) {   // the window's Lato file
                label->GetTextProperty()->SetFontFamily(VTK_FONT_FILE);
                label->GetTextProperty()->SetFontFile(font);
            }
            label->SetPosition(10 + (k % 20) * 35, 10 + (k / 20) * 30);
            renderer->AddViewProp(label);
            ++k;
        }
        window->Render();
        window->Render();
        layer->removeFrom(renderer);
        layer->release();
        layer.reset();
        window->Render();
        if (c == 1)
            first = heapInUse();
        std::printf("drawn cycle %d: heap in use %.2f MB (%.2f MB more than after cycle 1)\n", c,
                    double(heapInUse()) / 1e6, (double(heapInUse()) - double(first)) / 1e6);
    }
}

// The Catalogue table as the window drives it (refreshCatalogueTable / detachCatalogueTable):
// one model and one view for good, filled for an overlay and emptied when it is removed.
// The compact-sources overlay has about a hundred catalogue fields and children per source.
void measureTable(int sources, int cycles)
{
    CatalogueTableModel model;
    QTreeView view;
    view.setModel(&model);
    view.setUniformRowHeights(true);
    view.setRootIsDecorated(true);
    view.setSelectionBehavior(QAbstractItemView::SelectRows);
    view.header()->setStretchLastSection(false);
    QStringList fields;
    for (int f = 0; f < 100; ++f)
        fields << QStringLiteral("column_%1").arg(f);
    std::size_t first = 0;
    for (int c = 1; c <= cycles; ++c) {
        std::vector<CatalogueOverlayEntry> entries;
        for (int i = 0; i < sources; ++i) {
            CatalogueOverlayEntry e;
            e.label = QStringLiteral("G%1.%2").arg(i).arg(i % 1000);
            e.band = (i % 5 == 0) ? QStringLiteral("ft") : QStringLiteral("250");
            e.groupKey = QString::number(i / 5);
            e.hasSkyPosition = true;
            for (int f = 0; f < 100; ++f)
                e.extra.append({ fields[f], QString::number(i * 0.001 * f, 'g', 10) });
            entries.push_back(e);
        }
        model.setFrameLabel(QStringLiteral("Galactic"));
        model.setExtraFields(fields);
        model.setEntries(&entries);
        for (int col = 0; col < model.columnCount(); ++col)
            view.resizeColumnToContents(col);
        view.setCurrentIndex(model.index(3, 0));
        view.expand(model.index(3, 0));
        QCoreApplication::processEvents();
        model.setEntries(nullptr);
        model.setExtraFields({});
        model.setFrameLabel(QString());
        entries.clear();
        entries.shrink_to_fit();
        QCoreApplication::processEvents();
        if (c == 1)
            first = heapInUse();
        std::printf("table cycle %d: heap in use %.2f MB (%.2f MB more than after cycle 1)\n", c,
                    double(heapInUse()) / 1e6, (double(heapInUse()) - double(first)) / 1e6);
    }
}

// The band colours block as ensureVlkbBandPanel() builds it, twice per load and replaced each
// time (the older one deleted later), then dropped when the last band overlay goes; the
// settings read it makes each time; and the Catalogue table shown, not only filled.
void measurePanel(int cycles, bool showTable)
{
    QWidget host;
    QVBoxLayout hostLayout(&host);
    QWidget parking;
    CatalogueTableModel model;
    QTreeView view;
    view.setModel(&model);
    view.setUniformRowHeights(true);
    if (showTable) {
        hostLayout.addWidget(&view);
        host.resize(900, 400);
        host.show();
    }
    QStringList fields;
    for (int f = 0; f < 100; ++f)
        fields << QStringLiteral("column_%1").arg(f);
    QPointer<QWidget> current;
    const auto build = [&]() {
        QSettings settings;   // loadVlkbBandColours()
        (void) settings.value(QStringLiteral("catalogue/vlkbBandColours/250"));
        auto *content = new QWidget(&host);
        auto *layout = new QVBoxLayout(content);
        for (const char *band : { "ft", "21", "22", "24", "70", "160", "250", "350", "500", "870", "1100" }) {
            auto *row = new QWidget(content);
            auto *rowLayout = new QHBoxLayout(row);
            auto *cb = new QCheckBox(row);
            cb->setToolTip(QStringLiteral("Show or hide this band's sources."));
            rowLayout->addWidget(cb);
            QPixmap swatch(16, 16);
            swatch.fill(Qt::red);
            auto *pick = new QToolButton(row);
            pick->setIcon(QIcon(swatch));
            pick->setText(QString::fromLatin1(band));
            pick->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            rowLayout->addWidget(pick, 1);
            layout->addWidget(row);
        }
        layout->addWidget(new QPushButton(QStringLiteral("Reset colours"), content));
        content->setParent(&parking);   // what the Inspector does with a block it no longer shows
        content->show();
        QWidget *old = current;
        current = content;
        if (old)
            old->deleteLater();
    };
    std::size_t first = 0;
    for (int c = 1; c <= cycles; ++c) {
        std::vector<CatalogueOverlayEntry> entries;
        for (int i = 0; i < 2889; ++i) {
            CatalogueOverlayEntry e;
            e.label = QStringLiteral("G%1.%2").arg(i).arg(i % 1000);
            e.band = (i % 5 == 0) ? QStringLiteral("ft") : QStringLiteral("250");
            e.groupKey = QString::number(i / 5);
            for (int f = 0; f < 100; ++f)
                e.extra.append({ fields[f], QString::number(i * 0.001 * f, 'g', 10) });
            entries.push_back(e);
        }
        model.setExtraFields(fields);
        model.setEntries(&entries);
        for (int col = 0; col < model.columnCount(); ++col)
            view.resizeColumnToContents(col);
        build();
        build();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        model.setEntries(nullptr);
        model.setExtraFields({});
        entries.clear();
        entries.shrink_to_fit();
        if (current)
            current->deleteLater();
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (c == 1)
            first = heapInUse();
        std::printf("panel cycle %d: heap in use %.2f MB (%.2f MB more than after cycle 1)\n", c,
                    double(heapInUse()) / 1e6, (double(heapInUse()) - double(first)) / 1e6);
    }
}

// Checks the size histogram on a known retention: 5000 blocks of 200 bytes held on purpose.
void selfCheckHistogram()
{
    static visivo::HeapHistogram before, after;
    visivo::takeHeapHistogram(before);
    std::vector<char *> kept;
    for (int i = 0; i < 5000; ++i)
        kept.push_back(new char[200]);
    visivo::takeHeapHistogram(after);
    long grew = 0;
    for (std::size_t c = 0; c < visivo::HeapHistogram::kClasses; ++c)
        if (after.blocks[c] > before.blocks[c] + 2000)
            grew = static_cast<long>(c * visivo::HeapHistogram::kClass), std::printf("class %ld B grew by %d blocks\n", grew, int(after.blocks[c]) - int(before.blocks[c]));
    for (char *p : kept)
        delete[] p;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--histogram")) {
            selfCheckHistogram();
            return 0;
        }
    int sources = 3000, cycles = 5;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--sources"))
            sources = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--cycles"))
            cycles = std::atoi(argv[i + 1]);
    }

    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--gl")) {
            measureDrawn(sources, cycles);
            return 0;
        }
        if (!std::strcmp(argv[i], "--panel")) {
            measurePanel(cycles, i + 1 < argc && !std::strcmp(argv[i + 1], "shown"));
            return 0;
        }
        if (!std::strcmp(argv[i], "--table")) {
            measureTable(sources, cycles);
            return 0;
        }
        if (!std::strcmp(argv[i], "--queries")) {
            measureQueryWorker(i + 1 < argc ? std::atoi(argv[i + 1]) : 40, 10,
                               i + 2 < argc ? QString::fromLocal8Bit(argv[i + 2]) : QString());
            return 0;
        }
    }
    auto renderer = vtkSmartPointer<vtkRenderer>::New();
    int status = 0;
    const std::size_t before = heapInUse();
    std::size_t held = 0;
    for (int c = 0; c < cycles; ++c) {
        auto layer = CatalogueOverlayLayer::create();
        Watched watched;
        for (vtkObject *o : { static_cast<vtkObject *>(layer->actor), static_cast<vtkObject *>(layer->hoverActor),
                              static_cast<vtkObject *>(layer->selectionActor), static_cast<vtkObject *>(layer->data),
                              static_cast<vtkObject *>(layer->points), static_cast<vtkObject *>(layer->cells),
                              static_cast<vtkObject *>(layer->hoverData), static_cast<vtkObject *>(layer->selectionData) })
            watched.add(o);
        watched.add(layer->actor->GetMapper());
        watched.add(layer->hoverActor->GetMapper());
        watched.add(layer->selectionActor->GetMapper());
        layer->addTo(renderer);
        fill(*layer, sources);
        for (const auto &label : layer->labelActors) {
            watched.add(label);
            renderer->AddViewProp(label);   // the window adds each label to the renderer
        }
        const std::size_t loaded = heapInUse();

        // What removeCatalogueLayer() does.
        layer->removeFrom(renderer);
        layer->release();
        layer.reset();
        const std::size_t after = heapInUse();

        const int alive = watched.alive();
        const int onRenderer = renderer->GetViewProps()->GetNumberOfItems();
        std::printf("cycle %d: %d sources, heap %.1f MB loaded, %.1f MB after removal; VTK objects alive %d of %zu, "
                    "props left on the renderer %d\n",
                    c + 1, sources, double(loaded - before) / 1e6, double(after - before) / 1e6, alive,
                    watched.objects.size(), onRenderer);
        if (alive != 0 || onRenderer != 0)
            status = 1;
        held = after - before;
    }
    // The answer of a query, as the window's future holds it until the next query. By value
    // (before) the future keeps its copy of every column of every row after the handler has
    // read it; by pointer, moved out (now), what is left is an empty payload.
    {
        const std::size_t base = heapInUse();
        QFuture<VlkbCatalogueRaw> byValue = QtConcurrent::run([sources]() { return makeRaw(sources); });
        byValue.waitForFinished();
        {
            const VlkbCatalogueRaw read = byValue.result();   // the handler's copy, freed at its end
            (void) read;
        }
        const double keptByValue = double(heapInUse() - base) / 1e6;
        byValue = QFuture<VlkbCatalogueRaw>();
        const std::size_t base2 = heapInUse();
        QFuture<std::shared_ptr<VlkbCatalogueRaw>> byPointer = QtConcurrent::run(
                [sources]() { return std::make_shared<VlkbCatalogueRaw>(makeRaw(sources)); });
        byPointer.waitForFinished();
        {
            const std::shared_ptr<VlkbCatalogueRaw> held = byPointer.result();
            const VlkbCatalogueRaw read = std::move(*held);
            (void) read;
        }
        const double keptByPointer = double(heapInUse() - base2) / 1e6;
        std::printf("query answer kept by the future after it was read: by value %.1f MB, by pointer moved out %.1f MB\n",
                    keptByValue, keptByPointer);
        if (keptByPointer > 1.0)
            status = 1;
    }
    // A leak grows with the cycles; one cycle's worth of allocator bookkeeping does not.
    std::printf("heap still in use after %d cycles: %.2f MB (loaded size of one overlay: see above)\n", cycles,
                double(held) / 1e6);
    if (held > 2'000'000)
        status = 1;
    std::printf(status == 0 ? "PASS: everything the overlay made is released\n" : "FAIL: something is retained\n");
    return status;
}
