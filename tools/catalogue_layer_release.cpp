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
#include <vtkTextActor.h>
#include <vtkWeakPointer.h>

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
void measureQueryWorker(int queries, int step)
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
    const QUrl url(QStringLiteral("http://127.0.0.1:%1/tap").arg(server.serverPort()));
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

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    int sources = 3000, cycles = 5;
    for (int i = 1; i + 1 < argc; ++i) {
        if (!std::strcmp(argv[i], "--sources"))
            sources = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--cycles"))
            cycles = std::atoi(argv[i + 1]);
    }

    for (int i = 1; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--queries")) {
            measureQueryWorker(i + 1 < argc ? std::atoi(argv[i + 1]) : 40, 10);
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
