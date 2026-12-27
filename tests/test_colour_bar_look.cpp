// The one colour bar of every viewer, drawn on screen and in a saved picture
// (issue #682): its look does not depend on which view it stands in. Built
// offscreen; needs QtWidgets, QtPrintSupport (QCustomPlot) and VTK (the 3-D
// views' export, RenderExport.cpp), so it is a process of its own.

#include "Bar3dPlacement.h"
#include "ColourBarColumn.h"
#include "ContourLayer.h"
#include "CuttingPlaneColours.h"
#include "LutColourBar.h"
#include "PlotColourBar.h"
#include "VolumeColorbar.h"
#include "qcustomplot/qcustomplot.h"
#include "vtk/RenderExport.h"

#include <vtkAxisActor2D.h>
#include <vtkCallbackCommand.h>
#include <vtkImageData.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkProperty2D.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkTrivialProducer.h>
#include <vtkCamera.h>

#include <QApplication>
#include <QFontInfo>
#include <QCoreApplication>
#include <QEvent>
#include <QImage>
#include <QTemporaryDir>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QtTest>

#include <algorithm>

using namespace Qt::Literals::StringLiterals;

namespace {

VolumeColorbar::Look makeLook(const QString &title, const QString &note, const QString &caption,
                              std::optional<double> threshold)
{
    VolumeColorbar::Look look;
    for (int i = 0; i < 256; ++i)
        look.colours << QColor(i, 40, 255 - i);
    for (int i = 0; i <= 4; ++i)
        look.ticks << qMakePair(i / 4.0, QString::number(i * 0.25));
    look.title = title;
    look.note = note;
    look.thresholdCaption = caption;
    look.threshold = threshold;
    return look;
}

int luma(QRgb c)
{
    return (299 * qRed(c) + 587 * qGreen(c) + 114 * qBlue(c)) / 1000;
}

/// The first and last row of `image` in column `x` that carry the colour map (not the
/// grey ink of text and outline): the bar's strip of colour.
QPair<int, int> swatchRows(const QImage &image, int x)
{
    int first = -1, last = -1;
    for (int y = 0; y < image.height(); ++y) {
        const QColor c = image.pixelColor(x, y);
        // Not grey (the ink) and not the strip's near-black: the colour map, dimmed or not.
        const int spread = std::max({ c.red(), c.green(), c.blue() })
                - std::min({ c.red(), c.green(), c.blue() });
        if (spread > 8) {
            if (first < 0)
                first = y;
            last = y;
        }
    }
    return { first, last };
}

/// The left-most inked column of `image`, from `from` on.
int firstInkedColumn(const QImage &image, int from, const QColor &background)
{
    for (int x = from; x < image.width(); ++x)
        for (int y = 0; y < image.height(); ++y)
            if (image.pixelColor(x, y) != background)
                return x;
    return -1;
}

QCPColorMap *demoMap(QCustomPlot *plot, const QCPRange &range)
{
    auto *map = new QCPColorMap(plot->xAxis, plot->yAxis);
    map->data()->setSize(4, 4);
    map->data()->setRange(QCPRange(0, 3), QCPRange(0, 3));
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            map->data()->setCell(i, j, i + j);
    map->setDataRange(range);
    map->setGradient(QCPColorGradient::gpJet);
    plot->rescaleAxes();
    return map;
}

} // namespace

class TestColourBarLook : public QObject
{
    Q_OBJECT

private slots:
    void aMovieFrameCarriesTheBarsInTheirColumn();
    void aFrameCarriesTheContoursOfItsChannel();
    void aPlotBarOffOnScreenIsStillSaved();
    void barsOfAStripShareTheirGeometry();
    void aBarKeepsItsWidthWhateverTheChannelWrites();
    void aSlimBarKeepsEveryTickThatFitsAndItsName();
    void aLoneSlimBarHasNoNameAndASideColumnGivesTheTooltip();
    void aNoteAddedLaterRealignsTheStrip();
    void everyBarOfAHostTakesANewSpan();
    void bars3InAShortStripKeepAReadableSwatch();
    void aBarHiddenOrRemovedRepaintsItsNeighbour();
    void aMidGreyStripGetsTheMoreReadableInk();
    void everyViewDrawsTheSameBar();
    void noHaloOnAnyBackground();
    void aSavedPlotCarriesTheBarBesideTheData();
    void a3dExportKeepsTheBarOutsideTheData();
    void theBarFontIsTheScreensAndNotMonospace();
    void aLongDescriptionDoesNotWidenTheBar();
    void the3dBarsOverlayAFullWidthViewAtTheEdge();
    void theOverlayFollowsThePageOnScreen();
    void aPaneWithNoRoomKeepsItsBarsBesideTheView();
    void aTracedOrBlindPageStandsBesideTheView();
    void everyPaneStandsItsBarsAtTheEdgeInTheSameBand();
    void theBarsFloorFollowsTheChannelStrip();
    void barsOfEqualHostsAreIdenticalWhateverTheirLabelsAndCaption();
    void theCuttingPlaneKeepsTheChannelWhileTheSliceWearsAMap();
};

void TestColourBarLook::aBarKeepsItsWidthWhateverTheChannelWrites()
{
    // Two channels of one cube write "-0.988" and "-1.23" ... "3.2": without a reserve a slim bar
    // changes width (and the picture beside it changes scale, #841); with the reserve of the
    // cube's whole range it is one width. A full bar keeps the room of the worst-case label
    // whatever its labels are (#993), so it is one width either way.
    const QFontMetrics fm(VolumeColorbar::barFont());
    const auto advance = [&fm](const QString &t) { return fm.horizontalAdvance(t); };
    VolumeColorbar::Look a = makeLook(u"K"_s, QString(), QString(), std::nullopt);
    VolumeColorbar::Look b = a;
    a.ticks = { qMakePair(0.0, u"-0.1"_s), qMakePair(1.0, u"0.5"_s) };
    b.ticks = { qMakePair(0.0, u"-0.988"_s), qMakePair(1.0, u"0.85"_s) };
    QCOMPARE(VolumeColorbar::widthFor(fm, a), VolumeColorbar::widthFor(fm, b));
    a.slim = b.slim = true;
    QVERIFY(VolumeColorbar::widthFor(fm, a) < VolumeColorbar::widthFor(fm, b));
    const QString reserve = visivo::colourbar::labelReserve(-1.5, 3.2, advance);
    a.labelReserve = b.labelReserve = reserve;
    QCOMPARE(VolumeColorbar::widthFor(fm, a), VolumeColorbar::widthFor(fm, b));
    a.slim = b.slim = false;
    QCOMPARE(VolumeColorbar::widthFor(fm, a), VolumeColorbar::widthFor(fm, b));
}

void TestColourBarLook::aSlimBarKeepsEveryTickThatFitsAndItsName()
{
    namespace cb = visivo::colourbar;
    const QFontMetrics fm(VolumeColorbar::barFont());
    VolumeColorbar::Look look = makeLook(u"Hi-GAL Mosaic 160 um"_s, QString(), QString(), std::nullopt);
    look.slim = true;
    // The name is part of the slim width, and the whole title is not (it is the tooltip).
    const int without = VolumeColorbar::widthFor(fm, look);
    look.slimName = u"a rather long layer name"_s;
    QVERIFY(VolumeColorbar::widthFor(fm, look) > without);
    QCOMPARE(VolumeColorbar::widthFor(fm, look),
             cb::slimBarWidth(VolumeColorbar::labelsWidth(fm, look), 0,
                              fm.horizontalAdvance(VolumeColorbar::slimNameRow(fm, look))));
    // A name past the limit is shortened, so the bar stays narrow.
    look.slimName = QString(80, QLatin1Char('W'));
    QVERIFY(fm.horizontalAdvance(VolumeColorbar::slimNameRow(fm, look)) <= cb::kSlimCaptionPx);
    look.slimName = u"160 um"_s;
    // The slim bar is drawn: the number of tick marks beside its strip follows its height.
    const auto tickMarks = [&](int height) {
        QImage image(VolumeColorbar::widthFor(fm, look) + 4, height, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::black);
        {
            QPainter painter(&image);
            VolumeColorbar::paint(painter, image.rect(), fm, look);
        }
        // Only inside the strip's own rows: the name row above it can ink the same column.
        const int x = cb::kSlimPad + cb::kSwatchWidth + 1;
        const QPair<int, int> strip = swatchRows(image, cb::kSlimPad + 1);
        int marks = 0;
        bool inMark = false;
        for (int y = strip.first; y <= strip.second; ++y) {
            const bool ink = luma(image.pixel(x, y)) > 60;
            marks += ink && !inMark;
            inMark = ink;
        }
        return marks;
    };
    QCOMPARE(tickMarks(400), 5);   // tall: all five fit
    const int shortMarks = tickMarks(50);   // short: the ends and the middle at most
    QVERIFY(shortMarks >= 1 && shortMarks <= 3);
}

void TestColourBarLook::aLoneSlimBarHasNoNameAndASideColumnGivesTheTooltip()
{
    namespace cb = visivo::colourbar;
    const QFontMetrics fm(VolumeColorbar::barFont());
    const auto titled = [](const QString &title) {
        return makeLook(title, QString(), QString(), std::nullopt);
    };
    // One bar in the pane: no name, so its width is what it was (the strip and its labels).
    QWidget host;
    host.resize(300, 400);
    auto *first = new VolumeColorbar(&host);
    first->setLook(titled(u"Hi-GAL Mosaic 160 um"_s));
    first->attachTo(&host);
    host.show();
    ColourBarColumn::fitToPane(&host, 300.0, 40.0, 0.0);
    QVERIFY(first->look().slimName.isEmpty());
    VolumeColorbar::Look slim = first->look();
    slim.slim = true;
    QCOMPARE(VolumeColorbar::widthFor(fm, slim),
             cb::slimBarWidth(VolumeColorbar::labelsWidth(fm, slim)));
    // Two bars: each gets the part of its title that differs.
    auto *second = new VolumeColorbar(&host);
    second->setLook(titled(u"Hi-GAL Mosaic 250 um"_s));
    second->attachTo(&host);
    second->show();   // a child made after the host was shown starts hidden
    ColourBarColumn::fitToPane(&host, 300.0, 40.0, 0.0);
    QCOMPARE(first->look().slimName, u"160 um"_s);
    QCOMPARE(second->look().slimName, u"250 um"_s);
    // A bar on a view (not in a column) keeps the mouse transparency its owner gave it.
    first->setSlim(true);
    QVERIFY(first->toolTip().isEmpty());
    QVERIFY(first->testAttribute(Qt::WA_TransparentForMouseEvents));

    // In a side column a named slim bar shows the whole title and takes the mouse for it; back
    // to the full form it is transparent again.
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    auto *view = new QWidget(&parent);
    layout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrap(view);
    auto *a = new VolumeColorbar(column);
    a->setLook(titled(u"Hi-GAL Mosaic 160 um"_s));
    auto *b = new VolumeColorbar(column);
    b->setLook(titled(u"Hi-GAL Mosaic 250 um"_s));
    a->setSlimName(u"160 um"_s);
    a->setSlim(true);
    QCOMPARE(a->toolTip(), u"Hi-GAL Mosaic 160 um"_s);
    QVERIFY(!a->testAttribute(Qt::WA_TransparentForMouseEvents));
    // A layer from a cutout: the survey's name, then the file it came from.
    a->setFullTitle(u"Hi-GAL Mosaic 160 um"_s, u"Hi-GAL_Mosaic_160_um_l005.751_b-00.518__0a1b2c3d.fits"_s);
    QCOMPARE(a->toolTip(),
             u"Hi-GAL Mosaic 160 um\nHi-GAL_Mosaic_160_um_l005.751_b-00.518__0a1b2c3d.fits"_s);
    a->setSlim(false);
    QVERIFY(a->toolTip().isEmpty());
    QVERIFY(a->testAttribute(Qt::WA_TransparentForMouseEvents));
}

// A movie frame of a zoomed 2-D view (#1080): the column the render keeps clear for the bars
// carries them, not a black block; with the bars off the picture runs to the edge.
void TestColourBarLook::aMovieFrameCarriesTheBarsInTheirColumn()
{
    constexpr int kWidth = 640, kHeight = 480;
    QWidget host;
    host.resize(kWidth, kHeight);

    vtkNew<vtkRenderWindow> window;
    window->SetOffScreenRendering(1);
    window->SetSize(kWidth, kHeight);
    vtkNew<vtkRenderer> renderer;
    window->AddRenderer(renderer);
    // A green picture far larger than the view, as a zoomed slice is.
    vtkNew<vtkImageData> image;
    image->SetDimensions(2000, 2000, 1);
    image->SetOrigin(-1000, -1000, 0);
    image->AllocateScalars(VTK_UNSIGNED_CHAR, 3);
    auto *pixels = static_cast<unsigned char *>(image->GetScalarPointer());
    for (int i = 0; i < 2000 * 2000; ++i) {
        pixels[3 * i] = 0;
        pixels[3 * i + 1] = 200;
        pixels[3 * i + 2] = 0;
    }
    vtkNew<vtkImageSliceMapper> mapper;
    mapper->SetInputData(image);
    vtkNew<vtkImageSlice> slice;
    slice->SetMapper(mapper);
    slice->GetProperty()->SetColorWindow(255);
    slice->GetProperty()->SetColorLevel(127.5);
    renderer->AddViewProp(slice);
    renderer->GetActiveCamera()->ParallelProjectionOn();
    renderer->GetActiveCamera()->SetParallelScale(100);
    renderer->GetActiveCamera()->SetPosition(0, 0, 1000);
    renderer->ResetCameraClippingRange(-1000, 1000, -1000, 1000, -1, 1);

    LutColourBar bar(&host);
    LutColourBar::keepDataClear(&host, window, renderer);
    vtkNew<vtkLookupTable> lut;
    lut->SetRange(0.0, 1.0);
    lut->SetHueRange(0.0, 0.0);   // red only, so the bar is told from the picture
    lut->SetSaturationRange(1.0, 1.0);
    lut->SetValueRange(1.0, 1.0);
    lut->Build();
    bar.setLookupTable(lut);
    host.show();
    bar.setShown(true);
    QCoreApplication::processEvents();

    const auto isData = [](const QColor &c) { return c.green() > 150 && c.red() < 60; };
    const auto isBar = [](const QColor &c) { return c.red() > 200 && c.green() < 60; };
    const auto count = [](const QImage &frame, const QRect &where, const auto &is) {
        int n = 0;
        for (int y = where.top(); y <= where.bottom(); ++y)
            for (int x = where.left(); x <= where.right(); ++x)
                n += is(frame.pixelColor(x, y));
        return n;
    };

    QString error;
    const QImage frame =
            LutColourBar::frameWithBars(window, renderer, &host, QSize(kWidth, kHeight), &error);
    QVERIFY2(!frame.isNull(), qPrintable(error));
    QCOMPARE(frame.size(), QSize(kWidth, kHeight));
    // The bar stands where its widget does, over the column the picture was kept out of.
    const QRect column = bar.bar()->geometry();
    QVERIFY(column.right() > kWidth * 3 / 4);
    QVERIFY(count(frame, column, isBar) > column.height() * 5);
    QCOMPARE(count(frame, column, isData), 0);
    QVERIFY(isData(frame.pixelColor(column.left() / 2, kHeight / 2)));

    // Another shape of frame: the view as it is, fitted into it, nothing cut away.
    const QImage wide =
            LutColourBar::frameWithBars(window, renderer, &host, QSize(1280, 480), &error);
    QCOMPARE(wide.size(), QSize(1280, 480));
    QVERIFY(count(wide, column.translated(320, 0), isBar) > column.height() * 5);

    // A frame larger than the view is drawn at that size (1440 x 1080 inside 1920 x 1080),
    // with what is laid out in pixels grown by the same factor, not the small picture enlarged.
    struct Seen
    {
        QSize size;
        int dpi{ 0 };
        float line{ 0 };
        int tick{ 0 };
    } seen;
    const int dpi = window->GetDPI();
    vtkNew<vtkAxisActor2D> axis;
    axis->SetTickLength(6);
    axis->GetProperty()->SetLineWidth(2.0);
    renderer->AddViewProp(axis);
    // As the slice's axis overlay: the ticks are set again before every frame.
    vtkNew<vtkCallbackCommand> overlay;
    overlay->SetClientData(axis.Get());
    overlay->SetCallback([](vtkObject *, unsigned long, void *client, void *) {
        static_cast<vtkAxisActor2D *>(client)->SetTickLength(6);
    });
    const unsigned long overlayTag = window->AddObserver(vtkCommand::StartEvent, overlay);
    vtkNew<vtkCallbackCommand> watch;
    auto record = [&, kWidth] {
        const int *now = window->GetSize();
        if (now[0] >= seen.size.width() && now[0] > kWidth)
            seen = { QSize(now[0], now[1]), window->GetDPI(), axis->GetProperty()->GetLineWidth(),
                     axis->GetTickLength() };
    };
    watch->SetClientData(&record);
    watch->SetCallback([](vtkObject *, unsigned long, void *client, void *) {
        (*static_cast<decltype(record) *>(client))();
    });
    // After each draw, when the sizes are the ones it was drawn with.
    window->AddObserver(vtkCommand::EndEvent, watch);
    QList<double> scales;
    const QImage large = LutColourBar::frameWithBars(
            window, renderer, &host, QSize(1920, 1080), &error,
            [&scales](double k) { scales << k; });
    QVERIFY2(!large.isNull(), qPrintable(error));
    QCOMPARE(large.size(), QSize(1920, 1080));
    QCOMPARE(seen.size, QSize(1440, 1080));
    QCOMPARE(seen.dpi, int(std::lround(dpi * 2.25)));
    QCOMPARE(seen.line, 4.5f);
    QCOMPARE(seen.tick, 14);
    QCOMPARE(scales, QList<double>({ 2.25, 1.0 }));
    // Everything is put back.
    QCOMPARE(QSize(window->GetSize()[0], window->GetSize()[1]), QSize(kWidth, kHeight));
    QCOMPARE(window->GetDPI(), dpi);
    QCOMPARE(axis->GetProperty()->GetLineWidth(), 2.0f);
    QCOMPARE(axis->GetTickLength(), 6);
    // The bar and its plate, 2.25 times as large, inside the side margins of 240.
    const QRect grown(240 + int(column.left() * 2.25), int(column.top() * 2.25),
                      int(column.width() * 2.25), int(column.height() * 2.25));
    QVERIFY(count(large, grown, isBar) > grown.height() * 10);
    QCOMPARE(count(large, grown, isData), 0);
    QVERIFY(isData(large.pixelColor(240 + grown.left() / 4, 540)));
    // Every row of the bar is its colour in the enlarged frame: no stripes of the ground.
    int swatchX = grown.left(), most = 0;
    for (int x = grown.left(); x <= grown.right(); ++x) {
        const int n = count(large, QRect(x, grown.top(), 1, grown.height()), isBar);
        if (n > most) {
            most = n;
            swatchX = x;
        }
    }
    int first = -1, last = -1;
    for (int y = grown.top(); y <= grown.bottom(); ++y)
        if (isBar(large.pixelColor(swatchX, y))) {
            first = first < 0 ? y : first;
            last = y;
        }
    QVERIFY(last - first > grown.height() / 2);
    // The table is one colour: a row that lets the black ground through is darker.
    const int flat = large.pixelColor(swatchX, (first + last) / 2).red();
    QVERIFY(flat > 240);
    int striped = 0;
    for (int y = first + 3; y <= last - 3; ++y)   // inside the outline
        striped += std::abs(large.pixelColor(swatchX, y).red() - flat) > 2;
    QCOMPARE(striped, 0);
    renderer->RemoveViewProp(axis);
    window->RemoveObserver(watch);
    window->RemoveObserver(overlayTag);

    bar.setShown(false);
    const QImage bare =
            LutColourBar::frameWithBars(window, renderer, &host, QSize(kWidth, kHeight), &error);
    QVERIFY(isData(bare.pixelColor(kWidth - 3, kHeight / 2)));
    QCOMPARE(count(bare, column, isBar), 0);
}

// A channel-scan frame read right after its channel is set: the contours are that channel's,
// though the layer builds them on a worker.
void TestColourBarLook::aFrameCarriesTheContoursOfItsChannel()
{
    constexpr int kSide = 400;
    // Channel k: a bright square, on the left for k = 0, on the right for k = 1.
    const auto channel = [](int k) {
        vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
        image->SetDimensions(100, 100, 1);
        image->AllocateScalars(VTK_FLOAT, 1);
        auto *p = static_cast<float *>(image->GetScalarPointer());
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 100; ++x)
                p[y * 100 + x] = y >= 40 && y < 60 && x >= 10 + 60 * k && x < 30 + 60 * k;
        return image;
    };
    vtkNew<vtkRenderWindow> window;
    window->SetOffScreenRendering(1);
    window->SetSize(kSide, kSide);
    vtkNew<vtkRenderer> renderer;
    window->AddRenderer(renderer);
    vtkCamera *camera = renderer->GetActiveCamera();
    camera->ParallelProjectionOn();
    camera->SetParallelScale(50);
    camera->SetFocalPoint(50, 50, 0);
    camera->SetPosition(50, 50, 100);

    vtkNew<vtkTrivialProducer> slice;
    slice->SetOutput(channel(0));
    ContourLayer layer;
    layer.attach(renderer);
    layer.setInputConnection(slice->GetOutputPort());
    visivo::contours::Settings settings;
    settings.levelMode = visivo::contours::LevelMode::List;
    settings.list = u"0.5"_s;
    settings.colourMode = visivo::contours::ColourMode::Single;
    settings.colour = u"#ff0000"_s;
    settings.lineWidth = 3.0;
    layer.setSettings(settings);
    layer.setVisible(true);

    const auto lines = [](const QImage &frame, bool right) {
        int n = 0;
        for (int y = 0; y < frame.height(); ++y)
            for (int x = right ? frame.width() / 2 : 0;
                 x < (right ? frame.width() : frame.width() / 2); ++x)
                n += frame.pixelColor(x, y).red() > 200;
        return n;
    };
    QString error;
    for (int k : { 0, 1, 0, 1 }) {
        slice->SetOutput(channel(k));
        slice->Modified();
        window->Render();   // as the channel is drawn: the layer only starts its worker
        layer.finish();
        const QImage frame = LutColourBar::frameWithBars(window, renderer, nullptr,
                                                         QSize(800, 800), &error);
        QVERIFY2(!frame.isNull(), qPrintable(error));
        QVERIFY2(lines(frame, k == 1) > 100, qPrintable(QString::number(k)));
        QCOMPARE(lines(frame, k != 1), 0);
    }
    // An answer of the worker that arrives late does not put an older channel back.
    QTRY_VERIFY(!layer.busy());
    const QImage after = LutColourBar::frameWithBars(window, renderer, nullptr,
                                                     QSize(400, 400), &error);
    QVERIFY(lines(after, true) > 100);
    QCOMPARE(lines(after, false), 0);
    layer.attach(nullptr);
}

// View > Colour Bars on a PV diagram (#1084): the plot takes the bar's room, the file keeps it.
void TestColourBarLook::aPlotBarOffOnScreenIsStillSaved()
{
    QWidget window;
    auto *layout = new QVBoxLayout(&window);
    auto *plot = new QCustomPlot(&window);
    layout->addWidget(plot);
    auto *map = new QCPColorMap(plot->xAxis, plot->yAxis);
    map->data()->setSize(4, 4);
    map->setGradient(QCPColorGradient::gpHot);
    map->setDataRange(QCPRange(0.0, 1.0));
    PlotColourBar bar(plot);
    bar.follow(map);
    window.resize(500, 300);
    window.show();
    QCoreApplication::processEvents();
    const int beside = plot->width();

    QTemporaryDir dir;
    QVERIFY(bar.savePng(dir.filePath(u"on.png"_s), 400, 300));
    bar.setShown(false);
    QCoreApplication::processEvents();
    QVERIFY(plot->width() > beside);
    QVERIFY(bar.savePng(dir.filePath(u"off.png"_s), 400, 300));
    QCOMPARE(QImage(dir.filePath(u"off.png"_s)).size(), QImage(dir.filePath(u"on.png"_s)).size());
    QVERIFY(bar.bar()->isHidden());

    bar.setShown(true);
    QCoreApplication::processEvents();
    QCOMPARE(plot->width(), beside);
}

void TestColourBarLook::barsOfAStripShareTheirGeometry()
{
    // One bar names a note and a threshold, the other only a title: their strips of
    // colour still start and end together (two fields of a slice, #682).
    ColourBarColumn::Snapshot snapshot;
    snapshot.background = QColor(0, 0, 4);
    snapshot.span = QPair<int, int>(20, 300);
    const VolumeColorbar::Look rich = makeLook(u"rho"_s, u"smoothed"_s, u"threshold 0.1"_s, 0.4);
    const VolumeColorbar::Look plain = makeLook(u"prs"_s, QString(), QString(), std::nullopt);
    snapshot.bars << qMakePair(rich, 0);
    const QFontMetrics fm(VolumeColorbar::barFont());
    const int offset = VolumeColorbar::widthFor(fm, rich) + visivo::colourbar::kBarGap;
    snapshot.bars << qMakePair(plain, offset);
    const int stripWidth = visivo::colourbar::columnWidth(
            { VolumeColorbar::widthFor(fm, rich), VolumeColorbar::widthFor(fm, plain) });

    QImage image(QSize(stripWidth, 360), QImage::Format_ARGB32_Premultiplied);
    image.fill(snapshot.background);
    {
        QPainter painter(&image);
        ColourBarColumn::paint(painter, image.size(), snapshot);
    }
    // The swatch's middle column, per bar.
    const int mid = visivo::colourbar::kPad + visivo::colourbar::kSwatchWidth / 2;
    const auto rowsOf = [&](const VolumeColorbar::Look &look, int rightOffset) {
        const QRect r = VolumeColorbar::placement(image.size(), fm, look, rightOffset, snapshot.span);
        return swatchRows(image, r.left() + mid);
    };
    const QPair<int, int> a = rowsOf(rich, 0);
    const QPair<int, int> b = rowsOf(plain, offset);
    QVERIFY(a.first >= 0 && b.first >= 0);
    QCOMPARE(a.first, b.first);
    QCOMPARE(a.second, b.second);

    // The same on screen: bars standing in a column.
    ColourBarColumn column;
    column.setBackground(snapshot.background);
    auto *barA = new VolumeColorbar(&column);
    auto *barB = new VolumeColorbar(&column);
    barA->attachTo(&column);
    barB->attachTo(&column);
    barA->setLook(rich);
    barB->setLook(plain);
    ColourBarColumn::setSpanOnAll(&column, snapshot.span);
    barA->setRightOffset(0);
    barB->setRightOffset(offset);
    barA->show();
    barB->show();
    column.resize(stripWidth, 360);
    QCOMPARE(barA->height(), barB->height());
    QCOMPARE(barA->y(), barB->y());
    const QImage screen =
            column.grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    const auto onScreen = [&](const VolumeColorbar *bar) {
        return swatchRows(screen, bar->x() + mid);
    };
    QVERIFY(onScreen(barA).first >= 0);
    QCOMPARE(onScreen(barA).first, onScreen(barB).first);
    QCOMPARE(onScreen(barA).second, onScreen(barB).second);
}

void TestColourBarLook::everyBarOfAHostTakesANewSpan()
{
    // Fields stacked beside a 2-D slice: the image was refitted, so the span changed. Each bar
    // is raised as it is placed, which reorders the host's children: none may be left on the
    // old span (it was drawn taller than its neighbours until the next redraw).
    QWidget host;
    host.resize(400, 360);
    QList<VolumeColorbar *> bars;
    for (int i = 0; i < 4; ++i) {
        auto *bar = new VolumeColorbar(&host);
        bar->attachTo(&host);
        bar->setLook(makeLook(u"tr%1"_s.arg(i), QString(), QString(), std::nullopt));
        bar->show();
        bars << bar;
    }
    ColourBarColumn::setSpanOnAll(&host, QPair<int, int>(20, 300));
    ColourBarColumn::setSpanOnAll(&host, QPair<int, int>(60, 200));
    for (const VolumeColorbar *bar : bars) {
        QCOMPARE(bar->y(), 60);
        QCOMPARE(bar->height(), 200);
    }
    // A bar made after the span was set takes the host's.
    auto *late = new VolumeColorbar(&host);
    late->attachTo(&host);
    late->setLook(makeLook(u"late"_s, QString(), QString(), std::nullopt));
    QCOMPARE(late->y(), 60);
    QCOMPARE(late->height(), 200);
}

void TestColourBarLook::bars3InAShortStripKeepAReadableSwatch()
{
    // Three bars with a title, a note and a threshold caption in a short host (a small
    // window): the colour strip must not collapse to a dash. The rows go first (caption, then
    // note), all bars alike so their strips still end together; with room nothing is dropped.
    const QFontMetrics fm(VolumeColorbar::barFont());
    const int line = fm.height() + 2;
    const auto swatchHeights = [&](int hostHeight, QList<QPair<int, int>> &rows) {
        ColourBarColumn column;
        column.setBackground(QColor(0, 0, 4));
        QList<VolumeColorbar *> bars;
        int offset = 0;
        for (int i = 0; i < 3; ++i) {
            auto *bar = new VolumeColorbar(&column);
            bar->attachTo(&column);
            bar->setLook(makeLook(u"tr%1"_s.arg(i), u"auto: volume"_s, u"> 0.2"_s, 0.3));
            bar->setRightOffset(offset);
            offset += bar->width() + visivo::colourbar::kBarGap;
            bar->show();
            bars << bar;
        }
        ColourBarColumn::setSpanOnAll(&column, QPair<int, int>(0, hostHeight));
        column.resize(column.reservedWidth(), hostHeight);
        const int mid = visivo::colourbar::kPad + visivo::colourbar::kSwatchWidth / 2;
        const QImage screen =
                column.grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        rows.clear();
        for (const VolumeColorbar *bar : std::as_const(bars))
            rows << swatchRows(screen, bar->x() + mid);
    };
    QList<QPair<int, int>> tall, shortHost;
    swatchHeights(400, tall);
    swatchHeights(120, shortHost);
    // With room: the strip starts under the title and the note, as it always did.
    QVERIFY(tall[0].first >= visivo::colourbar::kPad + 2 * line);
    QCOMPARE(tall[0], tall[1]);
    // Short: rows were shed, the strip is at least as tall as the rule wants, and level.
    for (const auto &rows : std::as_const(shortHost))
        QVERIFY2(rows.second - rows.first + 1 >= 4 * line - 4,
                 qPrintable(u"%1..%2"_s.arg(rows.first).arg(rows.second)));
    QCOMPARE(shortHost[0], shortHost[1]);
    QCOMPARE(shortHost[1], shortHost[2]);
}

void TestColourBarLook::aNoteAddedLaterRealignsTheStrip()
{
    // A bar given a note after the strip was drawn: its neighbour is repainted, so
    // the strips of colour still end together.
    ColourBarColumn column;
    column.setBackground(QColor(0, 0, 4));
    auto *barA = new VolumeColorbar(&column);
    auto *barB = new VolumeColorbar(&column);
    barA->attachTo(&column);
    barB->attachTo(&column);
    barA->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    barB->setLook(makeLook(u"prs"_s, QString(), QString(), std::nullopt));
    ColourBarColumn::setSpanOnAll(&column, QPair<int, int>(20, 300));
    barA->setRightOffset(0);
    barB->setRightOffset(barA->width() + visivo::colourbar::kBarGap);
    barA->show();
    barB->show();
    column.resize(column.reservedWidth(), 360);
    const int mid = visivo::colourbar::kPad + visivo::colourbar::kSwatchWidth / 2;
    const auto rowsOf = [&](const VolumeColorbar *bar) {
        const QImage screen =
                column.grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        return swatchRows(screen, bar->x() + mid);
    };
    const QPair<int, int> before = rowsOf(barB);
    VolumeColorbar::Look noted = barA->look();
    noted.note = u"smoothed"_s;
    barA->setLook(noted);
    QCOMPARE(rowsOf(barA), rowsOf(barB));
    QVERIFY2(rowsOf(barB).first > before.first,
             qPrintable(u"%1 -> %2"_s.arg(before.first).arg(rowsOf(barB).first)));   // the neighbour moved with it
}

namespace {
struct PaintCounter : QObject
{
    int paints = 0;
    bool eventFilter(QObject *, QEvent *e) override
    {
        if (e->type() == QEvent::Paint)
            ++paints;
        return false;
    }
};
} // namespace

void TestColourBarLook::aBarHiddenOrRemovedRepaintsItsNeighbour()
{
    // The only bar with a note leaves the strip (hidden, then deleted): the bar
    // left beside it lays out again, without the row the note took.
    ColourBarColumn column;
    column.setBackground(QColor(0, 0, 4));
    auto *barA = new VolumeColorbar(&column);
    auto *barB = new VolumeColorbar(&column);
    barA->attachTo(&column);
    barB->attachTo(&column);
    barA->setLook(makeLook(u"rho"_s, u"smoothed"_s, QString(), std::nullopt));
    barB->setLook(makeLook(u"prs"_s, QString(), QString(), std::nullopt));
    barA->show();
    barB->show();
    column.resize(column.reservedWidth(), 360);
    column.show();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();

    PaintCounter counter;
    barB->installEventFilter(&counter);
    barA->hide();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY2(counter.paints > 0, "the neighbour is repainted when a bar is hidden");

    barA->show();
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    counter.paints = 0;
    delete barA;
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY2(counter.paints > 0, "the neighbour is repainted when a bar is removed");
    barB->removeEventFilter(&counter);
}

void TestColourBarLook::aMidGreyStripGetsTheMoreReadableInk()
{
    // On #8c8c8c dark ink reads at about 4.9:1, light ink at about 2.8:1.
    QCOMPARE(VolumeColorbar::inkFor(QColor(0x8c, 0x8c, 0x8c)), QColor(32, 32, 32));
    QCOMPARE(VolumeColorbar::inkFor(QColor(0x40, 0x40, 0x40)), QColor(235, 235, 235));
}

void TestColourBarLook::everyViewDrawsTheSameBar()
{
    // The PV diagram's bar (PlotColourBar) and any other view's (a VolumeColorbar in
    // a ColourBarColumn) take the one path: same look, same pixels.
    QWidget host;
    auto *layout = new QVBoxLayout(&host);
    auto *plot = new QCustomPlot(&host);
    layout->addWidget(plot);
    QCPColorMap *map = demoMap(plot, QCPRange(0.0101, 0.0109));
    auto *pv = new PlotColourBar(plot);
    pv->follow(map);
    pv->setTitle(u"Jy/beam"_s);
    pv->setBackground(Qt::white);
    host.resize(500, 400);
    host.show();
    QApplication::processEvents();

    const VolumeColorbar::Look pvLook = pv->bar()->look();
    QVERIFY(!pvLook.colours.isEmpty());
    QVERIFY(!pvLook.slim);
    // Distinct ticks on a narrow range.
    QStringList texts;
    for (const auto &t : pvLook.ticks)
        texts << t.second;
    QCOMPARE(QSet<QString>(texts.begin(), texts.end()).size(), texts.size());

    // The same look in a plain column, on the same ground.
    ColourBarColumn plain;
    plain.setBackground(Qt::white);
    auto *other = new VolumeColorbar(&plain);
    other->attachTo(&plain);
    other->setLook(pvLook);
    other->show();
    plain.resize(plain.reservedWidth(), 300);
    const QImage a =
            plain.grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);

    QImage b(a.size(), QImage::Format_ARGB32_Premultiplied);
    b.fill(Qt::white);
    {
        QPainter painter(&b);
        ColourBarColumn::paint(painter, a.size(), plain.snapshot());
    }
    QCOMPARE(a, b);
    // Dark ink on the white strip, light on a dark one.
    QCOMPARE(VolumeColorbar::inkFor(Qt::white), QColor(32, 32, 32));
    QCOMPARE(VolumeColorbar::inkFor(QColor(0, 0, 4)), QColor(235, 235, 235));
}

void TestColourBarLook::noHaloOnAnyBackground()
{
    // The bar is on a plain strip, never over the data: no dark halo round light
    // text and no bevelled frame, on a dark view or a white one.
    for (const QColor &background : { QColor(16, 16, 16), QColor(Qt::white) }) {
        ColourBarColumn::Snapshot snapshot;
        snapshot.background = background;
        VolumeColorbar::Look look = makeLook(u"Jy/beam"_s, QString(), QString(), std::nullopt);
        look.colours = QVector<QColor>(256, background);   // no colour of its own to confuse
        snapshot.bars << qMakePair(look, 0);
        const QFontMetrics fm(VolumeColorbar::barFont());
        QImage image(QSize(VolumeColorbar::widthFor(fm, look) + 30, 200),
                     QImage::Format_ARGB32_Premultiplied);
        image.fill(background);
        {
            QPainter painter(&image);
            ColourBarColumn::paint(painter, image.size(), snapshot);
        }
        const int base = luma(background.rgb());
        const bool dark = base < 128;
        int extreme = base;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int l = luma(image.pixel(x, y));
                // The ink goes one way from the background (lighter on dark, darker
                // on white); a halo would go the other way too.
                if (dark)
                    QVERIFY2(l >= base, "a pixel darker than the dark background (halo)");
                else
                    QVERIFY2(l <= base, "a pixel lighter than the white background (halo)");
                extreme = dark ? std::max(extreme, l) : std::min(extreme, l);
            }
        QVERIFY2(std::abs(extreme - base) > 100, "the ink does not stand out of its background");
    }
}

void TestColourBarLook::aSavedPlotCarriesTheBarBesideTheData()
{
    QWidget host;
    auto *layout = new QVBoxLayout(&host);
    auto *plot = new QCustomPlot(&host);
    layout->addWidget(plot);
    QCPColorMap *map = demoMap(plot, QCPRange(0, 6));
    auto *pv = new PlotColourBar(plot);
    pv->follow(map);
    pv->setTitle(u"Jy/beam"_s);
    pv->setBackground(Qt::white);
    plot->setBackground(Qt::white);
    host.resize(600, 400);
    host.show();
    QApplication::processEvents();
    plot->replot();

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(u"pv.png"_s);
    const int w = 400, h = 300;
    QVERIFY(pv->savePng(path, w, h, 1.0, -1, 0));
    const QImage saved(path);
    const int strip = pv->column()->reservedWidth();
    QVERIFY(strip > 0);
    QCOMPARE(saved.width(), w + strip);
    QCOMPARE(saved.height(), h);
    // The strip holds the bar, none of it over the data.
    const int firstInk = firstInkedColumn(saved, w, QColor(Qt::white));
    QVERIFY2(firstInk >= w, "no bar in the strip");
    QVERIFY(firstInk < w + strip);
    // The swatch is there: a saturated colour in the strip.
    bool coloured = false;
    for (int x = w; x < saved.width() && !coloured; ++x)
        for (int y = 0; y < h; ++y)
            if (saved.pixelColor(x, y).saturation() > 200) {
                coloured = true;
                break;
            }
    QVERIFY(coloured);
}

void TestColourBarLook::a3dExportKeepsTheBarOutsideTheData()
{
    // The 3-D views' Save View As: the picture is untouched, the bar is in a strip
    // added to its right.
    QImage scene(QSize(200, 150), QImage::Format_RGB32);
    scene.fill(QColor(20, 60, 120));
    ColourBarColumn::Snapshot snapshot;
    snapshot.background = QColor(0, 0, 4);
    snapshot.bars << qMakePair(makeLook(u"rho"_s, QString(), QString(), std::nullopt), 0);
    const QFontMetrics fm(VolumeColorbar::barFont());
    const int stripWidth =
            visivo::colourbar::columnWidth({ VolumeColorbar::widthFor(fm, snapshot.bars[0].first) });
    snapshot.width = stripWidth;

    visivo::renderexport::Annotations notes;
    notes.logicalSize = scene.size();
    notes.deviceSize = scene.size();
    notes.columnWidth = stripWidth;
    notes.columnBackground = snapshot.background;
    notes.colourbar = [snapshot](QPainter &painter, const QSize &size) {
        ColourBarColumn::paint(painter, size, snapshot);
    };
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(u"view.png"_s);
    QString error;
    QVERIFY2(visivo::renderexport::writePicture(path, visivo::renderexport::Format::Png, scene,
                                                notes, &error),
             qPrintable(error));
    const QImage out = QImage(path).convertToFormat(QImage::Format_RGB32);
    QCOMPARE(out.width(), scene.width() + stripWidth);
    // Every pixel of the picture is as rendered: nothing drawn over the data.
    QCOMPARE(out.copy(0, 0, scene.width(), scene.height()), scene);
    // The bar is in the strip, light ink on the dark ground.
    QVERIFY(firstInkedColumn(out, scene.width(), snapshot.background) >= scene.width());
    bool light = false;
    for (int x = scene.width(); x < out.width() && !light; ++x)
        for (int y = 0; y < out.height(); ++y)
            if (luma(out.pixel(x, y)) > 200) {
                light = true;
                break;
            }
    QVERIFY(light);
}

void TestColourBarLook::theBarFontIsTheScreensAndNotMonospace()
{
    const QFont font = VolumeColorbar::barFont();
    QCOMPARE(font.family(), u"Lato"_s);
    QCOMPARE(font.styleHint(), QFont::SansSerif);
    QVERIFY(!QFontInfo(font).fixedPitch());
    // The saved picture draws in the screen's own font: the strip painted for a
    // file is, pixel for pixel, the strip a column draws on screen.
    ColourBarColumn column;
    column.setBackground(QColor(0, 0, 4));
    auto *bar = new VolumeColorbar(&column);
    bar->attachTo(&column);
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    bar->show();
    column.resize(column.reservedWidth(), 300);
    const QImage screen =
            column.grab().toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
    QImage file(screen.size(), QImage::Format_ARGB32_Premultiplied);
    file.fill(QColor(0, 0, 4));
    {
        QPainter painter(&file);
        ColourBarColumn::paint(painter, file.size(), column.snapshot());
    }
    QCOMPARE(file, screen);
}

void TestColourBarLook::aLongDescriptionDoesNotWidenTheBar()
{
    // The particle window's bar: "LogMass" over "visual smoothing (Gaussian, uniform width)".
    const QFontMetrics fm(VolumeColorbar::barFont());
    const QString sentence = u"visual smoothing (Gaussian, uniform width)"_s;
    const VolumeColorbar::Look plain = makeLook(u"LogMass"_s, QString(), QString(), std::nullopt);
    const VolumeColorbar::Look noted = makeLook(u"LogMass"_s, sentence, QString(), std::nullopt);
    const int wide = VolumeColorbar::widthFor(fm, noted);
    // Far narrower than the sentence on one row, and no wider than the wrap limit allows.
    QVERIFY(wide < visivo::colourbar::kPad + fm.horizontalAdvance(sentence) + visivo::colourbar::kPad);
    const int limit = visivo::colourbar::textLimitPx(VolumeColorbar::labelsWidth(fm, noted));
    QVERIFY(wide <= std::max(VolumeColorbar::widthFor(fm, plain),
                             visivo::colourbar::kPad + limit + visivo::colourbar::kPad));
    for (const QString &row : VolumeColorbar::noteLines(fm, noted))
        QVERIFY(fm.horizontalAdvance(row) <= limit);
    QVERIFY(VolumeColorbar::noteLines(fm, noted).size() > 1);
    // A long title wraps the same way.
    VolumeColorbar::Look titled = plain;
    titled.title = u"Gas density in M_sun per kpc cubed, smoothed"_s;
    QVERIFY(VolumeColorbar::titleLines(fm, titled).size() > 1);
    QVERIFY(VolumeColorbar::widthFor(fm, titled)
            <= std::max(VolumeColorbar::widthFor(fm, plain),
                        visivo::colourbar::kPad + limit + visivo::colourbar::kPad));
    // A bar with a threshold keeps the same width and rows as the caption changes.
    VolumeColorbar::Look cut = makeLook(u"rho"_s, QString(), u"threshold 0.1"_s, 0.4);
    VolumeColorbar::Look cutOut = cut;
    cutOut.thresholdCaption = u"threshold -8.88e-88 < Min"_s;
    QCOMPARE(VolumeColorbar::widthFor(fm, cut), VolumeColorbar::widthFor(fm, cutOut));
    QCOMPARE(VolumeColorbar::thresholdLines(fm, cut).size(),
             VolumeColorbar::thresholdLines(fm, cutOut).size());
}

void TestColourBarLook::the3dBarsOverlayAFullWidthViewAtTheEdge()
{
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *view = new QWidget(&parent);
    layout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(view);
    column->setBackground(QColor(0, 0, 4));
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(column);
    bar->attachTo(column);   // follows the column's resizes, as in the windows
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    parent.resize(1100, 500);
    parent.show();
    QCoreApplication::processEvents();
    namespace cb = visivo::colourbar;
    QVERIFY(column->isOverlay());
    QVERIFY(column->reservedWidth() > 0);
    // The view keeps the whole host, and the mouse goes through the column to it.
    QCOMPARE(view->geometry(), host->rect());
    QVERIFY(column->testAttribute(Qt::WA_TransparentForMouseEvents));
    // The bars stand at the pane's edge, with no empty band right of them (#980, #993), in a
    // pane much wider than tall and in one only a little wider: the same distance from it.
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), column->width()));
    const int colW = column->width();
    parent.resize(500 + 2 * (40 + colW + 6), 500);
    QCoreApplication::processEvents();
    QVERIFY(column->isOverlay());
    QVERIFY(!column->isBeside());
    QCOMPARE(column->width(), colW);
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), column->width()));
    QCOMPARE(column->height(), host->height());
    // The plate is painted explicitly in the background colour (not the style's), under the bars.
    QImage shot(column->size(), QImage::Format_ARGB32_Premultiplied);
    shot.fill(Qt::transparent);
    column->render(&shot, QPoint(), QRegion(), QWidget::RenderFlags());
    const QRect barRect = bar->geometry();
    QCOMPARE(shot.pixelColor(barRect.left() - 2, barRect.top() - 2), QColor(0, 0, 4));
    // Outside the plate the column is transparent: nothing is painted there.
    QCOMPARE(shot.pixelColor(1, host->height() / 2).alpha(), 0);
}


void TestColourBarLook::theOverlayFollowsThePageOnScreen()
{
    namespace cb = visivo::colourbar;
    // The 3-D windows' arrangement: a stack whose page 0 is a CONTAINER holding the render
    // widget (the cube window), page 1 another page (streamed), page 2 a third (ray-traced).
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *stack = new QStackedWidget(&parent);
    layout->addWidget(stack);
    auto *local = new QWidget(stack);
    auto *localLayout = new QVBoxLayout(local);
    localLayout->setContentsMargins(0, 0, 0, 0);
    auto *render = new QWidget(local);
    localLayout->addWidget(render);
    auto *streamed = new QWidget(stack);
    auto *traced = new QWidget(stack);
    stack->addWidget(local);
    stack->addWidget(streamed);
    stack->addWidget(traced);

    ColourBarColumn *column = ColourBarColumn::wrapOverlay(stack);
    ColourBarColumn::setBottomReserve(column, 300);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(column);
    bar->attachTo(column);
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    column->followPageBackground(stack, [&](QWidget *page) {
        return page == traced ? QColor(0, 0, 0) : page == streamed ? QColor(15, 15, 25) : QColor(0, 0, 4);
    });
    parent.resize(1100, 500);
    parent.show();
    QCoreApplication::processEvents();

    // The bars stand at the edge on every page; the plate colour follows the page.
    stack->setCurrentWidget(streamed);
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), column->width()));
    QCOMPARE(column->background(), QColor(15, 15, 25));
    stack->setCurrentWidget(traced);
    QCOMPARE(column->background(), QColor(0, 0, 0));
    stack->setCurrentWidget(local);
    QCOMPARE(column->background(), QColor(0, 0, 4));

    // The plate never reaches into the strip a control keeps along the bottom: below the
    // reserve the column is transparent, although the plate is padded past the bars.
    QImage shot(column->size(), QImage::Format_ARGB32_Premultiplied);
    shot.fill(Qt::transparent);
    column->render(&shot, QPoint(), QRegion(), QWidget::RenderFlags());
    const int floor = column->height() - 300;
    QVERIFY(floor > 0);
    const int x = bar->geometry().left() - 2;
    QCOMPARE(shot.pixelColor(x, floor + 2).alpha(), 0);
}

void TestColourBarLook::aTracedOrBlindPageStandsBesideTheView()
{
    namespace cb = visivo::colourbar;
    // The particle window's stack: the local page, the streamed one and a ray-traced one.
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *stack = new QStackedWidget(&parent);
    layout->addWidget(stack);
    auto *local = new QWidget(stack);
    auto *streamed = new QWidget(stack);
    auto *traced = new QWidget(stack);
    stack->addWidget(local);
    stack->addWidget(streamed);
    stack->addWidget(traced);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(stack);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(column);
    bar->attachTo(column);
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    bool streamedBlind = false;
    column->keepBesideOn(stack, [&](QWidget *page) {
        return page == traced || (page == streamed && streamedBlind);
    });
    parent.resize(1200, 300);   // wide and short: room right of the box
    parent.show();
    QCoreApplication::processEvents();
    const int colW = column->reservedWidth();
    QVERIFY(!column->isBeside());
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), colW));
    stack->setCurrentWidget(streamed);
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), colW));

    // The backend gives no camera: the bars stand beside the view, with the room there is.
    streamedBlind = true;
    column->refreshMode();
    QVERIFY(column->isBeside());
    streamedBlind = false;
    column->refreshMode();
    QVERIFY(!column->isBeside());

    // A ray-traced page has no camera at all: beside, and back over the view on another page.
    stack->setCurrentWidget(traced);
    QVERIFY(column->isBeside());
    stack->setCurrentWidget(local);
    QVERIFY(!column->isBeside());
}

void TestColourBarLook::aPaneWithNoRoomKeepsItsBarsBesideTheView()
{
    namespace cb = visivo::colourbar;
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *view = new QWidget(&parent);
    layout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(view);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(column);
    bar->attachTo(column);
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    parent.resize(1000, 600);
    parent.show();
    QCoreApplication::processEvents();
    const int colW = column->reservedWidth();
    QVERIFY(colW > 0);
    // Room right of the box: over the view, which keeps the whole host.
    QVERIFY(cb::bar3dAsideRoom(host->width(), host->height(), colW) >= cb::kMinAsideRoom);
    QCOMPARE(view->width(), host->width());
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), colW));
    // About as wide as tall: no room. The view stops at the bars and the bars stand beside it,
    // and the view's own resize carries the narrower width.
    parent.resize(780, 600);
    QCoreApplication::processEvents();
    QCOMPARE(cb::bar3dAsideRoom(host->width(), host->height(), colW), 0);
    QCOMPARE(view->width(), host->width() - colW);
    QCOMPARE(column->x(), view->width());
    QCOMPARE(view->geometry().right() + 1, column->x());
    // Widening a little keeps it beside (the hysteresis); widening a lot takes the overlay back.
    parent.resize(780 + cb::kMinAsideRoom + 8, 600);
    QCoreApplication::processEvents();
    QCOMPARE(view->width(), host->width() - colW);
    parent.resize(1000, 600);
    QCoreApplication::processEvents();
    QCOMPARE(view->width(), host->width());
    QCOMPARE(column->x(), cb::bar3dEdgeX(host->width(), colW));
}

void TestColourBarLook::everyPaneStandsItsBarsAtTheEdgeInTheSameBand()
{
    namespace cb = visivo::colourbar;
    // Two panes of one height and different widths, one with a channel strip below.
    const auto make = [](QWidget &host, int w, int h) {
        host.resize(w, h);
        auto *bar = new VolumeColorbar(&host);
        bar->setLook(makeLook(u"K"_s, QString(), QString(), std::nullopt));
        bar->attachTo(&host);   // follows its host's resizes
        host.show();
        bar->show();
        return bar;
    };
    QWidget narrow, wide, stripped;
    VolumeColorbar *a = make(narrow, 500, 600);
    VolumeColorbar *b = make(wide, 1400, 600);
    VolumeColorbar *c = make(stripped, 900, 600);
    // At the host's right edge, the column margin from it, whatever the width (#993).
    QCOMPARE(a->geometry().right() + 1 + cb::kColumnMargin, narrow.width());
    QCOMPARE(b->geometry().right() + 1 + cb::kColumnMargin, wide.width());
    // The same top, bottom and height in both: the band depends on the height alone.
    QCOMPARE(a->geometry().top(), b->geometry().top());
    QCOMPARE(a->geometry().height(), b->geometry().height());
    const QPair<int, int> band = cb::paneBarSpan(600);
    QCOMPARE(a->geometry().top(), band.first);
    QCOMPARE(a->geometry().top() + a->geometry().height(), band.first + band.second);
    // A strip along the bottom: the bar stops just above it, the top stays; taking it away puts
    // the bar back at once.
    ColourBarColumn::setBottomReserve(&stripped, 48);
    QCOMPARE(c->geometry().top(), band.first);
    QCOMPARE(c->geometry().top() + c->geometry().height(), 600 - 48);
    ColourBarColumn::setBottomReserve(&stripped, 0);
    QCOMPARE(c->geometry().top() + c->geometry().height(), band.first + band.second);
    // The columns' room is what the bars take at the edge: the image is centred in what is left.
    QCOMPARE(ColourBarColumn::roomIfFull(&narrow), ColourBarColumn::widthNeeded(&narrow));
}

void TestColourBarLook::theBarsFloorFollowsTheChannelStrip()
{
    namespace cb = visivo::colourbar;
    // The 3-D view: an overlay column and the channel strip over the same host. The bars stop
    // above the strip while it shows and run to the margin when it is hidden (the ray-traced
    // page has none), not by a constant reserve.
    QWidget parent;
    auto *layout = new QVBoxLayout(&parent);
    layout->setContentsMargins(0, 0, 0, 0);
    auto *view = new QWidget(&parent);
    layout->addWidget(view);
    ColourBarColumn *column = ColourBarColumn::wrapOverlay(view);
    QWidget *host = column->parentWidget();
    auto *bar = new VolumeColorbar(column);
    bar->attachTo(column);
    bar->setLook(makeLook(u"rho"_s, QString(), QString(), std::nullopt));
    auto *strip = new QWidget(host);
    strip->setGeometry(0, 0, 100, 28);
    column->keepStripOnTop(strip, 48);
    parent.resize(1100, 500);
    parent.show();
    QCoreApplication::processEvents();
    QCOMPARE(ColourBarColumn::bottomReserveOf(column), 48);
    QCOMPARE(bar->geometry().top() + bar->geometry().height(), host->height() - 48);
    strip->hide();
    QCOMPARE(ColourBarColumn::bottomReserveOf(column), 0);
    QCOMPARE(bar->geometry().top() + bar->geometry().height(), host->height() - cb::kColumnMargin);
    strip->show();
    QCOMPARE(bar->geometry().top() + bar->geometry().height(), host->height() - 48);
}

void TestColourBarLook::barsOfEqualHostsAreIdenticalWhateverTheirLabelsAndCaption()
{
    namespace cb = visivo::colourbar;
    const QFontMetrics fm(VolumeColorbar::barFont());
    // A 3-D bar (long labels, a threshold with its caption) and a 2-D one (short labels, none).
    VolumeColorbar::Look three = makeLook(u"rho"_s, u"g/cm3"_s, u"threshold 1.50e-03 < Min"_s, 0.3);
    three.threshold = 0.3;
    three.ticks.clear();
    for (int i = 0; i <= 4; ++i)
        three.ticks << qMakePair(i / 4.0, QString::number(-1.23456e10 * i, 'e', 2));
    three.labelReserve = three.ticks.last().second;
    VolumeColorbar::Look two = makeLook(u"Jy/beam"_s, u"g/cm3"_s, QString(), std::nullopt);
    // The same host size: the same widget rect, so the same distance from the edge, top and height.
    const QSize host(900, 700);
    QCOMPARE(VolumeColorbar::widthFor(fm, three), VolumeColorbar::widthFor(fm, two));
    const QRect a = VolumeColorbar::placement(host, fm, three);
    const QRect b = VolumeColorbar::placement(host, fm, two);
    QCOMPARE(a, b);
    // And the same colour strip inside it: x from the pane's edge, top and bottom.
    const auto strip = [&](VolumeColorbar::Look look) {
        look.background = QColor(0, 0, 4);
        QImage image(host, QImage::Format_ARGB32_Premultiplied);
        image.fill(look.background);
        QPainter painter(&image);
        VolumeColorbar::paint(painter, VolumeColorbar::placement(host, fm, look), fm, look);
        painter.end();
        const int x = VolumeColorbar::placement(host, fm, look).left() + cb::kPad + cb::kSwatchWidth / 2;
        return qMakePair(x, swatchRows(image, x));
    };
    // A plot's bar is snug: only as wide as its own text, as before.
    VolumeColorbar::Look plot = two;
    plot.snug = true;
    QVERIFY(VolumeColorbar::widthFor(fm, plot) < VolumeColorbar::widthFor(fm, two));
    const auto s3 = strip(three);
    const auto s2 = strip(two);
    QCOMPARE(s3.first, s2.first);
    QVERIFY(s3.second.first >= 0);
    QCOMPARE(s3.second.first, s2.second.first);
    QCOMPARE(s3.second.second, s2.second.second);
}

void TestColourBarLook::theCuttingPlaneKeepsTheChannelWhileTheSliceWearsAMap()
{
    const auto plane1x1 = [](float value) {
        auto image = vtkSmartPointer<vtkImageData>::New();
        image->SetDimensions(1, 1, 1);
        image->AllocateScalars(VTK_FLOAT, 1);
        static_cast<float *>(image->GetScalarPointer())[0] = value;
        return image;
    };
    const auto red = [](CuttingPlaneColours &plane) {
        plane.outputPort()->GetProducer()->Update();
        auto *out = vtkImageData::SafeDownCast(
                plane.outputPort()->GetProducer()->GetOutputDataObject(0));
        return int(static_cast<unsigned char *>(out->GetScalarPointer())[0]);
    };
    // The slice's table: black to white over the channel's range.
    vtkNew<vtkLookupTable> slice;
    slice->SetNumberOfTableValues(256);
    for (int i = 0; i < 256; ++i)
        slice->SetTableValue(i, i / 255.0, i / 255.0, i / 255.0);
    slice->SetTableRange(0.0, 1.0);

    CuttingPlaneColours plane;
    plane.setSliceTable(slice);
    plane.setChannel(plane1x1(1.0f));
    QCOMPARE(plane.table(), slice.Get());
    QCOMPARE(red(plane), 255);

    // A moment map goes on the slice (#1094): its range is far from the channel's.
    plane.keepChannelLook();
    slice->SetTableRange(0.0, 1000.0);
    QVERIFY(plane.table() != slice.Get());
    QCOMPARE(plane.table()->GetRange()[1], 1.0);
    QCOMPARE(red(plane), 255);
    // The channel steps under the map: the plane follows, on the channel's own range.
    plane.setChannel(plane1x1(4.0f));
    followChannelRange(plane.table(), LutScale::Mode::Linear, nullptr, 0.0, 8.0);
    QVERIFY(std::abs(red(plane) - 128) <= 1);
    invertTable(plane.table());
    QVERIFY(std::abs(red(plane) - 127) <= 1);

    plane.followSlice();
    QCOMPARE(plane.table(), slice.Get());
}

QTEST_MAIN(TestColourBarLook)
#include "test_colour_bar_look.moc"
