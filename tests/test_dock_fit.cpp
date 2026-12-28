// test_dock_fit.cpp
// What the real-app test of the left dock saw (issue #684): the cube window's
// left dock was cut off on the right in the 2D slice and the PLUTO views with a
// horizontal scrollbar under it, its value columns started at three different x,
// and a colour-map combo read "Ini".
//
// The cube window cannot be made here (no VTK, no backend), so each state of the
// dock is assembled from the same shared builders the window calls: the scrolling
// column (makeDockColumn), the collapsible section, makeKeyValueRow with its
// composites, and the real PhysicalUnitsControl. What is measured is a property
// of those pieces, so it holds for the window that uses them:
//   - the content fits the viewport (no scrollbar, no widget beyond the edge),
//   - nothing the user reads is elided or cut,
//   - every label/value row has the same value column.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "DockFitCheck.h"

#include "ElideOnResize.h"
#include "PhysicalUnitsControl.h"
#include "theme/DockRowLayout.h"
#include "theme/DockWidgets.h"
#include "theme/SegmentedToggle.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;
using namespace visivo::dock;

namespace {

/// The dock column minus a classic 16 px vertical scrollbar, which a tall page
/// (a PLUTO output) has when macOS is set to always show scroll bars: the narrowest
/// the content is ever laid out in.
constexpr int kWithScrollBar = VisivoTheme::kLeftDockWidth - 16;

/// The left dock as WorkspaceChrome hosts it: a column of the theme's width.
struct LeftDock
{
    explicit LeftDock(int width)
    {
        container.setFixedWidth(width);
        auto *box = new QVBoxLayout(&container);
        box->setContentsMargins(0, 0, 0, 0);
        scroll = makeDockColumn(&container, &layout);
        box->addWidget(scroll);
        container.resize(width, 900);
    }

    /// A section the way the cube window adds one.
    QVBoxLayout *section(const QString &title)
    {
        auto *s = new CollapsibleSection(title, true, false, scroll->widget());
        layout->insertWidget(layout->count() - 1, s);
        return s->contentLayout();
    }

    void show()
    {
        container.show();
        QVERIFY(QTest::qWaitForWindowExposed(&container));
        QCoreApplication::processEvents();
    }

    QWidget container;
    QScrollArea *scroll{ nullptr };
    QVBoxLayout *layout{ nullptr };
};

QComboBox *colourMapCombo(QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    for (const QString &name : { u"Inferno"_s, u"Magma"_s, u"Plasma"_s, u"Viridis"_s,
                                 u"CoolWarm"_s, u"Gray"_s }) {
        QPixmap strip(48, 12);
        strip.fill(Qt::darkRed);
        combo->addItem(QIcon(strip), name);
    }
    combo->insertSeparator(combo->count());
    combo->addItem(u"More maps…"_s);
    styleColourMapCombo(combo);
    return combo;
}

SegmentedToggle *scaleToggle(QWidget *parent)
{
    auto *seg = new SegmentedToggle(parent);
    seg->addItem(u"Linear"_s);
    seg->addItem(u"Log"_s);
    seg->addItem(u"Sqrt"_s);
    seg->setMinimumWidth(0);
    return seg;
}

QToolButton *linkButton(const QString &text, QWidget *parent)
{
    auto *b = new QToolButton(parent);
    b->setText(text);
    styleLinkButton(b);
    return b;
}

/// The 2D slice's DISPLAY page, as buildPaneDisplayPage() assembles it.
void addSliceDisplay(LeftDock &dock)
{
    QVBoxLayout *lay = dock.section(u"DISPLAY, 2D SLICE"_s);
    QWidget *page = dock.scroll->widget();
    lay->addWidget(makeKeyValueRow(
            u"Color map"_s, makeValueWithAction(colourMapCombo(page), linkButton(u"Edit"_s, page), page),
            page));
    lay->addWidget(makeKeyValueRow(u"Scale"_s, scaleToggle(page), page));
    auto *lock = new QCheckBox(u"Same range, all channels"_s, page);
    lock->setStyleSheet(u"font-size:11px;"_s);
    lay->addWidget(makeCheckRow(lock, linkButton(u"Cube range"_s, page), page));
    lay->addWidget(new QLabel(u"Percentile clip"_s, page));
    auto *presets = new QWidget(page);
    auto *grid = new QGridLayout(presets);
    grid->setContentsMargins(0, 0, 0, 0);
    int col = 0, row = 0;
    for (const QString &t : { u"90"_s, u"95"_s, u"99"_s, u"99.5"_s, u"99.9"_s, u"99.95"_s,
                              u"99.99"_s, u"100"_s }) {
        auto *b = new QToolButton(presets);
        b->setText(t);
        b->setStyleSheet(u"QToolButton{font-size:10px;padding:3px 4px;}"_s);
        b->setMinimumWidth(0);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        grid->addWidget(b, row, col);
        grid->setColumnStretch(col, 1);
        if (++col == 4) {
            col = 0;
            ++row;
        }
    }
    lay->addWidget(presets);
    auto makeSpin = [&]() {
        auto *s = new QDoubleSpinBox(page);   // the cube's SigFigSpinBox has the same range
        s->setRange(-1e30, 1e30);
        s->setDecimals(6);
        s->setButtonSymbols(QAbstractSpinBox::NoButtons);
        return s;
    };
    lay->addWidget(makeKeyValueRow(u"Clip"_s, makeValuePair(makeSpin(), makeSpin(), page), page));
}

/// The 3D DISPLAY page: threshold, its share in voxels, colour map, surface colour.
void addVolumeDisplay(LeftDock &dock)
{
    QVBoxLayout *lay = dock.section(u"DISPLAY, 3D"_s);
    QWidget *page = dock.scroll->widget();
    auto *mode = new SegmentedToggle(page);
    mode->addItem(u"Isosurface"_s);
    mode->addItem(u"Volume"_s);
    mode->setMinimumWidth(0);
    lay->addWidget(mode);
    auto *blend = new SegmentedToggle(page);
    blend->addItem(u"Composite"_s);
    blend->addItem(u"MIP"_s);
    blend->addItem(u"MinIP"_s);
    blend->setMinimumWidth(0);
    lay->addWidget(makeKeyValueRow(u"Blend"_s, blend, page));
    auto *threshold = new QLineEdit(u"0.008354906"_s, page);
    threshold->setAlignment(Qt::AlignRight);
    lay->addWidget(makeKeyValueRow(u"Threshold"_s, threshold, page));
    lay->addWidget(new QSlider(Qt::Horizontal, page));
    auto *share = new QLabel(u"22 % of voxels above"_s, page);
    share->setAlignment(Qt::AlignRight);
    share->setWordWrap(true);
    share->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    lay->addWidget(share);
    lay->addWidget(makeKeyValueRow(
            u"Color map"_s, makeValueWithAction(colourMapCombo(page), linkButton(u"Edit"_s, page), page),
            page));
    auto *swatch = new QPushButton(page);
    swatch->setFixedSize(28, 28);   // as CubeUiAssembler makes btnCubeColor
    lay->addWidget(makeKeyValueRow(u"Surface color"_s, swatch, page));
}

/// LAYERS: the cutting-plane opacity is a row of the same grid.
void addLayers(LeftDock &dock)
{
    QVBoxLayout *lay = dock.section(u"LAYERS"_s);
    QWidget *page = dock.scroll->widget();
    lay->addWidget(new QCheckBox(u"3D rendering"_s, page));
    lay->addWidget(new QCheckBox(u"Cutting plane"_s, page));
    lay->addWidget(makeKeyValueRow(u"Opacity"_s, new QSlider(Qt::Horizontal, page), page));
}

/// UNITS of a cube: the brightness unit it is shown in.
void addCubeUnits(LeftDock &dock)
{
    QVBoxLayout *lay = dock.section(u"UNITS"_s);
    auto *combo = new QComboBox(dock.scroll->widget());
    combo->addItems({ u"Jy/beam"_s, u"mJy/beam"_s, u"µJy/beam"_s });
    lay->addWidget(makeKeyValueRow(u"Show as"_s, combo, dock.scroll->widget()));
}

/// A PLUTO output: the slice plane, the run's units, its time and its outputs.
void addPlutoSections(LeftDock &dock)
{
    QWidget *page = dock.scroll->widget();
    QVBoxLayout *slice = dock.section(u"SLICE"_s);
    auto *along = new QComboBox(page);
    along->addItems({ u"X"_s, u"Y"_s, u"Z"_s });
    slice->addWidget(makeKeyValueRow(u"Along"_s, along, page));
    auto *at = new QLineEdit(page);
    at->setPlaceholderText(u"z = -0.975"_s);
    slice->addWidget(makeKeyValueRow(u"At"_s, at, page));

    QVBoxLayout *units = dock.section(u"UNITS"_s);
    auto *control = new PhysicalUnitsControl();
    units->addWidget(makeKeyValueRow(u"Units"_s, control, page));
    auto *files = new QToolButton();
    files->setText(u"Files…"_s);
    units->addWidget(makeKeyValueRow(u"Run files"_s, files, page));
    units->addWidget(makeKeyValueRow(u"Time"_s, u"t = 0.1 (code units)"_s, page));

    QVBoxLayout *series = dock.section(u"TIME SERIES"_s);
    auto *what = new QLabel(u"Output 1 · 2 of 2 · t = 0.1 (code units)"_s, page);
    what->setWordWrap(true);
    series->addWidget(what);
    series->addWidget(new QSlider(Qt::Horizontal, page));
}

/// The PLUTO FIELDS section: the layout row, the overview, one field's settings.
void addFieldsSection(LeftDock &dock)
{
    QVBoxLayout *lay = dock.section(u"FIELDS"_s);
    QWidget *page = dock.scroll->widget();
    lay->addWidget(new QPushButton(u"Add Field…"_s, page));
    auto *layout = new QComboBox(page);
    layout->addItems({ u"Layered"_s, u"Additive"_s, u"Split"_s, u"Mirrored"_s });
    auto *seam = new QLineEdit(page);
    seam->setPlaceholderText(u"seam"_s);
    seam->setFixedWidth(62);
    lay->addWidget(makeKeyValueRow(u"Slice layout"_s, makeValueWithAction(layout, seam, page), page));
    // The overview: a check box, the name, a note.
    for (const QString &name : { u"rho"_s, u"prs"_s }) {
        auto *row = new QWidget(page);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(new QCheckBox(row));
        auto *pick = new QPushButton(name, row);
        pick->setFlat(true);
        h->addWidget(pick, 1);
        h->addWidget(new QLabel(name == u"rho"_s ? u"this window"_s : u"Viridis, Log"_s, row));
        row->setMinimumHeight(kRowHeight);
        lay->addWidget(row);
    }
    lay->addWidget(makeKeyValueRow(u"Opacity"_s, new QSlider(Qt::Horizontal, page), page));
    auto *scale = new QComboBox(page);
    scale->addItems({ u"Linear"_s, u"Log"_s, u"Sqrt"_s, u"Square"_s, u"Power"_s });
    auto *gamma = new QDoubleSpinBox(page);
    gamma->setPrefix(u"γ "_s);
    gamma->setMinimumWidth(gamma->fontMetrics().horizontalAdvance(u"γ 10.00"_s) + 36);
    lay->addWidget(makeKeyValueRow(u"Stretch"_s, makeValueWithAction(scale, gamma, page), page));
    lay->addWidget(makeKeyValueRow(
            u"By value"_s, makeValueWithAction(new QCheckBox(u"On"_s, page), new QCheckBox(u"Rev."_s, page), page),
            page));
    for (const QString &key : { u"Min"_s, u"Max"_s, u"Threshold"_s }) {
        auto *edit = new QLineEdit(page);
        edit->setPlaceholderText(u"auto"_s);
        lay->addWidget(makeKeyValueRow(key, edit, page));
    }
    lay->addWidget(makeKeyValueRow(u"Colour bar"_s, new QCheckBox(u"Show"_s, page), page));
}

/// The image window's left dock: layer settings and overlays.
void addImageLeftDock(LeftDock &dock)
{
    QWidget *page = dock.scroll->widget();
    QVBoxLayout *settings = dock.section(u"LAYER SETTINGS"_s);
    auto *layerName = new QLabel(u"vlkb-cutout_2023-07-1...wgls_m030039_PSW.fits"_s, page);
    layerName->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    ElideOnResize::apply(layerName, layerName->text());
    settings->addWidget(layerName);
    auto *edit = new QPushButton(u"Edit"_s, page);
    styleLinkButton(edit);
    settings->addWidget(makeKeyValueRow(
            u"Colour map"_s, makeValueWithAction(colourMapCombo(page), edit, page), page));
    settings->addWidget(makeKeyValueRow(u"Opacity"_s, new QSlider(Qt::Horizontal, page), page));
    QVBoxLayout *overlays = dock.section(u"OVERLAYS"_s);
    for (const QString &name : { u"Catalogue sources"_s, u"Source labels"_s,
                                 u"Polarisation vectors"_s, u"WCS axes"_s, u"Annotations"_s }) {
        auto *row = new QWidget(page);
        auto *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->addWidget(new QCheckBox(name, row), 1);
        h->addWidget(new QLabel(u"0"_s, row));
        overlays->addWidget(row);
    }
}

/// The image window's Inspector (Properties tab) at its width: the identity rows,
/// then the DATASET, LAYER and WCS sections, hosted as the Inspector hosts a page.
struct InspectorModel
{
    explicit InspectorModel(int width)
    {
        scroll.setFixedSize(width, 700);
        scroll.setWidgetResizable(true);
        scroll.setFrameShape(QFrame::NoFrame);
        page = new QWidget(&scroll);
        layout = new QVBoxLayout(page);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addStretch(1);
        fitPageToViewportWidth(&scroll, page);
        scroll.setWidget(page);
    }

    QVBoxLayout *identity()
    {
        auto *block = new QWidget(page);
        auto *l = new QVBoxLayout(block);
        l->setContentsMargins(10, 0, 10, 4);
        l->setSpacing(6);
        layout->insertWidget(layout->count() - 1, block);
        return l;
    }

    QVBoxLayout *section(const QString &title)
    {
        auto *s = new CollapsibleSection(title, true, false, page);
        layout->insertWidget(layout->count() - 1, s);
        return s->contentLayout();
    }

    void row(QVBoxLayout *into, const QString &key, const QString &value)
    {
        into->addWidget(makeKeyValueRow(key, value, page));
    }

    QScrollArea scroll;
    QWidget *page{ nullptr };
    QVBoxLayout *layout{ nullptr };
};

void fillImageInspector(InspectorModel &m)
{
    QVBoxLayout *id = m.identity();
    m.row(id, u"Dataset"_s, u"vlkb-cutout_2023-07-12_05-08-36_667625_continuum-higal.fits"_s);
    m.row(id, u"Type"_s, u"IMAGE"_s);
    QVBoxLayout *dataset = m.section(u"DATASET"_s);
    m.row(dataset, u"Path"_s, u"/Users/someone/Downloads/DemoData/vlkb-cutout_2023.fits"_s);
    m.row(dataset, u"Session"_s, u"13d48ea5-729...f6a7041d1b54"_s);
    m.row(dataset, u"Backend"_s, u"http://localhost:18900"_s);
    m.row(dataset, u"Unit"_s, u"MJy/sr"_s);
    auto *beam = new QWidget(m.page);
    auto *bh = new QHBoxLayout(beam);
    bh->setContentsMargins(0, 0, 0, 0);
    bh->addStretch(1);
    bh->addWidget(new QLabel(u"none in the header"_s, beam));
    bh->addWidget(new QToolButton(beam));
    beam->setProperty("inspectorFillRow", true);
    dataset->addWidget(makeKeyValueRow(u"Beam"_s, beam, m.page));
    QVBoxLayout *layer = m.section(u"LAYER"_s);
    m.row(layer, u"Active layer"_s, u"vlkb-cutout_2...0039_PSW.fits"_s);
    m.row(layer, u"Layers"_s, u"1"_s);
    m.row(layer, u"Directory"_s, u".../Downloads/DemoData"_s);
    QVBoxLayout *wcs = m.section(u"WCS"_s);
    m.row(wcs, u"Status"_s, u"ok"_s);
    m.row(wcs, u"Axis 1"_s, u"GLON-CAR  Δ -0.0016667"_s);
    m.row(wcs, u"Axis 2"_s, u"GLAT-CAR  Δ 0.0016667"_s);
}

}   // namespace

class TestDockFit : public QObject
{
    Q_OBJECT

private:
    /// The left dock in one state, measured at one width.
    static void checkLeft(void (*fill)(LeftDock &), int width)
    {
        LeftDock dock(width);
        fill(dock);
        dock.show();
        dockfit::checkFits(dock.scroll, dock.scroll->widget());
        dockfit::checkNothingElided(dock.scroll->widget());
        dockfit::checkOneValueColumn(dock.scroll->widget());
    }

    static void sliceState(LeftDock &d)
    {
        addSliceDisplay(d);
        addLayers(d);
        addCubeUnits(d);
    }

    static void volumeState(LeftDock &d)
    {
        addVolumeDisplay(d);
        addLayers(d);
        addCubeUnits(d);
    }

    static void plutoState(LeftDock &d)
    {
        addVolumeDisplay(d);
        addLayers(d);
        addPlutoSections(d);
        addFieldsSection(d);
    }

    static void imageState(LeftDock &d) { addImageLeftDock(d); }

    /// The image window's Inspector, measured at one width.
    static void checkInspector(int width)
    {
        InspectorModel m(width);
        fillImageInspector(m);
        m.scroll.show();
        QVERIFY(QTest::qWaitForWindowExposed(&m.scroll));
        QCoreApplication::processEvents();
        dockfit::checkFits(&m.scroll, m.page);
        dockfit::checkNothingElided(m.page);
        dockfit::checkOneValueColumn(m.page);
        // Sections, collapsible, like the cube window's docks.
        QVERIFY2(m.page->findChildren<CollapsibleSection *>().size() >= 3,
                 "the Inspector has no collapsible sections");
    }

    /// A dock too narrow for the widest value beside its label: the rows that need
    /// it (and only those) put their value under the label, and the page still fits.
    /// The widths come from what this platform's fonts measure, not from pixels.
    static void checkAValueTooWideGoesUnderItsLabel()
    {
        LeftDock dock(1000);
        volumeState(dock);
        dock.show();
        const int widest = dockfit::widestValueMin(dock.scroll->widget());
        QVERIFY2(widest > 0, "no value to measure");
        // 1000 px: everything is beside its label.
        for (QWidget *w : dock.scroll->widget()->findChildren<QWidget *>())
            QVERIFY2(!w->property("dockStacked").toBool(), "a row is stacked in a wide dock");

        // A few px short of what the widest value needs: it stacks, the page fits.
        dock.container.setFixedWidth(dockfit::dockWidthForValue(widest, -6));
        QTest::qWait(20);
        dockfit::checkFits(dock.scroll, dock.scroll->widget());
        dockfit::checkNothingElided(dock.scroll->widget());
        dockfit::checkOneValueColumn(dock.scroll->widget());   // stacked exactly when it does not fit
        int stacked = 0;
        for (QWidget *w : dock.scroll->widget()->findChildren<QWidget *>())
            stacked += w->property("dockStacked").toBool() ? 1 : 0;
        QVERIFY2(stacked >= 1, "the widest value did not go under its label");

        // Room for it plus a margin: every row is beside its label again.
        dock.container.setFixedWidth(dockfit::dockWidthForValue(widest, 20));
        QTest::qWait(20);
        dockfit::checkOneValueColumn(dock.scroll->widget());
        for (QWidget *w : dock.scroll->widget()->findChildren<QWidget *>())
            QVERIFY2(!w->property("dockStacked").toBool(),
                     "a row stayed stacked after widening past its value's minimum");
    }

    /// The pane's "More maps..." path: a map added to the colour-map combo after the
    /// row is shown. Its minimum grows with the name, and a row that can no longer
    /// give it that goes under the label instead of clipping the name. Sized from
    /// the colour-map row's own minimum, so it holds on any platform's fonts.
    static void checkANameAddedAfterShowingStillFits()
    {
        LeftDock dock(1000);
        QVBoxLayout *lay = dock.section(u"DISPLAY"_s);
        QWidget *page = dock.scroll->widget();
        QComboBox *combo = colourMapCombo(page);
        auto *row = makeKeyValueRow(
                u"Color map"_s, makeValueWithAction(combo, linkButton(u"Edit"_s, page), page), page);
        lay->addWidget(row);
        dock.show();
        auto *h = qobject_cast<QHBoxLayout *>(row->layout());
        QWidget *value = h->itemAt(1)->widget();
        const int before = valueMinWidth(value);
        // Room for the row as it is, with a margin: beside its label.
        dock.container.setFixedWidth(dockfit::dockWidthForValue(before, 20));
        QTest::qWait(20);
        QVERIFY2(!row->property("dockStacked").toBool(), "the row starts beside its label");

        const int comboBefore = combo->minimumWidth();
        // A name 40 px wider than any the combo has: past the margin, yet short
        // enough to fit the row once it is stacked.
        const QFontMetrics fm(combo->font());
        int widest = 0;
        for (int i = 0; i < combo->count(); ++i)
            widest = std::max(widest, fm.horizontalAdvance(combo->itemText(i)));
        QString name = u"Physics"_s;
        while (fm.horizontalAdvance(name) < widest + 40)
            name += u'm';
        combo->addItem(QIcon(), name);
        QTest::qWait(20);   // the refresh is made when control returns to the event loop
        QVERIFY2(combo->minimumWidth() > comboBefore, "the combo's minimum did not follow its items");
        const int after = valueMinWidth(value);
        QVERIFY2(after > before + 20, "the long name did not widen the value past the margin");
        QVERIFY2(row->property("dockStacked").toBool(),
                 "the row stayed beside its label with a name that no longer fits");
        combo->setCurrentIndex(combo->count() - 1);
        QCoreApplication::processEvents();
        dockfit::checkFits(dock.scroll, dock.scroll->widget());
        dockfit::checkNothingElided(dock.scroll->widget());
        dockfit::checkOneValueColumn(dock.scroll->widget());
        // Taking it out again brings the row back beside its label.
        combo->removeItem(combo->count() - 1);
        QTest::qWait(20);
        QVERIFY2(!row->property("dockStacked").toBool(), "the row stayed stacked after the removal");
    }

    /// Run a check under this platform's default font and under a wider one (a
    /// monospace stand-in for the Linux CI's DejaVu against macOS's system font).
    static void underBothFonts(void (*check)())
    {
        check();
        const QFont before = qApp->font();
        QFont wide(u"Menlo"_s);
        wide.setStyleHint(QFont::Monospace);
        wide.setPixelSize(before.pixelSize() > 0 ? before.pixelSize() : 13);
        qApp->setFont(wide);
        check();
        qApp->setFont(before);
    }

    /// A shown column too short for its content, scrolled to @p place.
    static QScrollBar *shortColumn(LeftDock &dock, int height, int place)
    {
        sliceState(dock);
        dock.container.resize(VisivoTheme::kLeftDockWidth, height);
        dock.show();
        QScrollBar *bar = dock.scroll->verticalScrollBar();
        [&] { QTRY_VERIFY(bar->maximum() > 40); }();
        bar->setValue(place);
        return bar;
    }

private slots:
    void initTestCase()
    {
        QVERIFY(VisivoTheme::loadBundledFonts());
        qApp->setStyleSheet(VisivoTheme::darkStyleSheet() + VisivoTheme::dockFieldStyleSheet());
    }

    /// A dock too narrow for the widest value beside its label, and the pane's
    /// "More maps..." path, each under this platform's font and a wider one.
    void aValueTooWideForItsRowGoesUnderItsLabel() { underBothFonts(checkAValueTooWideGoesUnderItsLabel); }
    void aNameAddedToTheColourMapAfterShowingStillFits()
    {
        underBothFonts(checkANameAddedAfterShowingStillFits);
    }

    /// A platform whose default font is wider than this machine's (the Linux CI's
    /// DejaVu against macOS's system font): the rows that no longer fit beside their
    /// label stack, and the dock still fits, elides nothing and keeps one column.
    void aWiderDefaultFontStillFits()
    {
        const QFont before = qApp->font();
        QFont wide(u"Menlo"_s);
        wide.setStyleHint(QFont::Monospace);
        wide.setPixelSize(before.pixelSize() > 0 ? before.pixelSize() : 13);
        qApp->setFont(wide);
        for (auto fill : { sliceState, volumeState, plutoState })
            checkLeft(fill, kWithScrollBar);
        qApp->setFont(before);
    }

    void leftDock_slice_default() { checkLeft(sliceState, VisivoTheme::kLeftDockWidth); }
    void leftDock_slice_narrow() { checkLeft(sliceState, kWithScrollBar); }
    void leftDock_volume_default() { checkLeft(volumeState, VisivoTheme::kLeftDockWidth); }
    void leftDock_pluto_default() { checkLeft(plutoState, VisivoTheme::kLeftDockWidth); }
    void leftDock_pluto_narrow() { checkLeft(plutoState, kWithScrollBar); }
    void leftDock_image_default() { checkLeft(imageState, VisivoTheme::kLeftDockWidth); }
    void leftDock_image_narrow() { checkLeft(imageState, kWithScrollBar); }
    void inspector_image_default() { checkInspector(VisivoTheme::kRightDockWidth); }
    void inspector_image_wide() { checkInspector(VisivoTheme::kRightDockWidth + 80); }

    void collapsingASectionHidesItsRows()
    {
        LeftDock dock(VisivoTheme::kLeftDockWidth);
        sliceState(dock);
        dock.show();
        auto sections = dock.scroll->widget()->findChildren<CollapsibleSection *>();
        QVERIFY(sections.size() >= 3);
        CollapsibleSection *first = sections.first();
        QVERIFY(first->content()->isVisible());
        first->setExpanded(false);
        QVERIFY(!first->content()->isVisible());
    }

    /// A series step's new window takes the sidebar's place (#1141): asked before it is shown,
    /// when its column has no scroll range yet; a shorter content ends at its end.
    void aReplacementColumnTakesThePlaceOfTheOneItReplaces()
    {
        LeftDock old(VisivoTheme::kLeftDockWidth), next(VisivoTheme::kLeftDockWidth);
        QScrollBar *from = shortColumn(old, 120, 40);
        sliceState(next);
        next.container.resize(VisivoTheme::kLeftDockWidth, 120);
        QScrollBar *to = next.scroll->verticalScrollBar();
        QCOMPARE(to->maximum(), 0);   // not laid out
        carryColumnScroll(old.scroll, next.scroll);
        next.show();
        QTRY_COMPARE(to->value(), from->value());

        // A content that ends before the place in the window before: its end.
        LeftDock taller(VisivoTheme::kLeftDockWidth);
        sliceState(taller);
        taller.container.resize(VisivoTheme::kLeftDockWidth, 200);
        taller.show();
        QScrollBar *shortOfIt = taller.scroll->verticalScrollBar();
        QTRY_VERIFY(shortOfIt->maximum() > 0);
        from->setValue(from->maximum());
        QVERIFY(shortOfIt->maximum() < from->value());
        carryColumnScroll(old.scroll, taller.scroll);
        QTRY_COMPARE(shortOfIt->value(), shortOfIt->maximum());
    }

    /// The place at the swap wins once over a scroll the new window made on its own, and a
    /// scroll after that stands.
    void theCarriedPlaceGoesInOnce()
    {
        LeftDock old(VisivoTheme::kLeftDockWidth), next(VisivoTheme::kLeftDockWidth);
        shortColumn(old, 120, 40);
        QScrollBar *to = shortColumn(next, 120, 0);
        carryColumnScroll(old.scroll, next.scroll);
        to->setValue(12);
        QTRY_COMPARE(to->value(), 40);
        to->setValue(7);
        next.container.resize(VisivoTheme::kLeftDockWidth, 100);
        QTest::qWait(50);
        QCOMPARE(to->value(), 7);
    }

    /// A sidebar left at the top is a place too.
    void aColumnLeftAtTheTopIsCarriedToo()
    {
        LeftDock old(VisivoTheme::kLeftDockWidth), next(VisivoTheme::kLeftDockWidth);
        shortColumn(old, 120, 0);
        QScrollBar *to = shortColumn(next, 120, 30);
        carryColumnScroll(old.scroll, next.scroll);
        QTRY_COMPARE(to->value(), 0);
    }
};

QTEST_MAIN(TestDockFit)
#include "test_dock_fit.moc"
