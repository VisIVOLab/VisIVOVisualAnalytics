// test_tool_param_layout.cpp
// The analysis tools' parameter blocks in the right Inspector (issue #685), laid
// out at the width the Inspector gives them, lose nothing to clipping: no label,
// combo, field, table column or button is cut (tests/InspectorFitCheck.h says
// what is measured). Each block is checked in the states that make its text
// longest, at its default width (the Inspector is never narrower: its dock's
// minimum is its opening width) and at the widest the dock can be dragged to.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "InspectorFitCheck.h"

#include "BaselineBlock.h"
#include "FilterEditorBlocks.h"
#include "IsoLevelsPanel.h"
#include "KinematicModelBlock.h"
#include "LinewidthBlock.h"
#include "LteParamBlock.h"
#include "MomentToolBlock.h"
#include "ParticleSmoothBlock.h"
#include "RegionModel.h"
#include "RegionPropertiesBlock.h"
#include "RgbToolBlock.h"
#include "StackBlock.h"
#include "ToolParamBlock.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QHeaderView>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QStringListModel>
#include <QTableWidget>
#include <QtTest/QtTest>

#include <array>
#include <cmath>
#include <functional>
#include <memory>

using InspectorFit::InspectorHost;

namespace {

// One block, shown in the Inspector's scroll area at @p width, laid out; what is
// clipped, as a readable string (empty when nothing is).
QString clippedAt(const std::function<QWidget *()> &make, int width,
                  const std::function<void(QWidget *)> &afterShown = {}, bool insideCard = false)
{
    QWidget *block = make();
    InspectorHost host(block, width);
    host.show();
    (void)QTest::qWaitForWindowExposed(&host);
    QApplication::processEvents();
    QApplication::processEvents();   // fitControls() ran in showEvent; the layout follows
    if (afterShown) {
        // What a block is given once it is on screen (a list the backend answers).
        afterShown(block);
        QApplication::processEvents();
        QApplication::processEvents();
    }
    return InspectorFit::clippedControls(block, insideCard).join(QStringLiteral("\n"));
}

visivo::isolevels::Range isoRange()
{
    visivo::isolevels::Range r;
    r.min = 0.00835491;
    r.max = 0.0622619;
    return r;
}

IsoLevelsPanel::Setup isoSetup(const QString &unit)
{
    IsoLevelsPanel::Setup s;
    s.range = isoRange();
    s.unit = unit;
    s.colourAt = [](double) { return QColor(200, 80, 60); };
    return s;
}

// A layer list that can be reset, as the image window's is when its master layer
// is replaced by the full-resolution image.
class ResettableList : public QStringListModel
{
public:
    using QStringListModel::QStringListModel;
    void reset()
    {
        beginResetModel();
        endResetModel();
    }
};

}   // namespace

class TestToolParamLayout : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { VisivoTheme::applyTo(qApp); }

    void momentBlockFits_data()
    {
        // Every width the Inspector can be dragged to, not two: where a form row
        // wraps depends on the width, and a combo was elided over a stretch of
        // widths (288 to 294 px) that the default and the widest both missed.
        QTest::addColumn<int>("width");
        for (int width = InspectorFit::kBlockWidth; width <= 640 - 56; width += 3)
            QTest::newRow(qPrintable(QString::number(width))) << width;
    }
    void momentBlockFits()
    {
        QFETCH(int, width);
        // The longest text it can show: a restored-session note and a noise
        // estimate offered as the threshold, on the cube of most channels.
        const auto make = []() -> QWidget * {
            auto *block = new MomentToolBlock(1024, QStringLiteral("on the backend, locally"));
            block->setRestored(true);
            block->setNoiseEstimate(0.000362145, QStringLiteral("the whole cube"));
            return block;
        };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void isoLevelsFits_data() { momentBlockFits_data(); }
    void isoLevelsFits()
    {
        QFETCH(int, width);
        for (const QString &unit : { QStringLiteral("Jy/beam"), QString() }) {
            const auto make = [unit]() -> QWidget * { return new IsoLevelsPanel(isoSetup(unit)); };
            const QString clipped = clippedAt(make, width);
            QVERIFY2(clipped.isEmpty(), qPrintable(unit + QStringLiteral(":\n") + clipped));
        }
    }

    void linewidthFits_data() { momentBlockFits_data(); }
    void linewidthFits()
    {
        QFETCH(int, width);
        // A velocity axis (no rest frequency row) and a frequency one (with it,
        // and a noise estimate offered as the threshold).
        const struct { const char *type; const char *unit; } axes[] = { { "VRAD", "m/s" },
                                                                         { "FREQ", "Hz" } };
        for (const auto &axis : axes) {
            const QString type = QString::fromLatin1(axis.type);
            const QString unit = QString::fromLatin1(axis.unit);
            const auto make = [type, unit]() -> QWidget * {
                auto *block = new LinewidthBlock(512, 0.00212, type, unit);
                block->setNoiseEstimate(0.000362145, QStringLiteral("the whole cube"));
                return block;
            };
            const QString clipped = clippedAt(make, width);
            QVERIFY2(clipped.isEmpty(), qPrintable(type + QStringLiteral(":\n") + clipped));
        }
    }

    void baselineFits_data() { momentBlockFits_data(); }
    void baselineFits()
    {
        QFETCH(int, width);
        const auto make = []() -> QWidget * {
            auto *block = new BaselineBlock(512);
            block->setStatus(QStringLiteral("Line-free channels are required: enter at least "
                                            "one range with no signal, such as 1-50, 200-300."),
                             /*error=*/true);
            return block;
        };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void kinematicModelFits_data() { momentBlockFits_data(); }
    void kinematicModelFits()
    {
        QFETCH(int, width);
        // Restored from a session, with the per-ring table on and a fit's summary under the
        // button: the tallest and widest the block gets.
        const auto make = []() -> QWidget * {
            auto *block = new KinematicModelBlock(512, 480, QStringLiteral("/data/NGC3137.fits"));
            block->restore({ { QStringLiteral("x0"), 250.5 }, { QStringLiteral("vsys"), 1087.123 } });
            KinematicModelBlock::Model fit;
            fit.x0 = 250.5; fit.y0 = 240.5; fit.pa = 12.0; fit.incl = 60.0; fit.rmax = 80.0;
            fit.vsys = 1087.123; fit.vrot = 135.4; fit.sigma = 11.0;
            fit.rings = { { 20, 10, 55, 90 }, { 40, 12, 58, 120 }, { 80, 14, 60, 135 } };
            block->setModel(fit);
            block->fitInfo()->setText(QStringLiteral(
                    "Fit: PA 12.0 deg, i 60.0 deg, V_rot 135.4 km/s over three rings, median "
                    "residual 4.2 km/s."));
            return block;
        };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void kinematicModelReadsBackWhatIsTyped()
    {
        KinematicModelBlock block(100, 100, QString());
        KinematicModelBlock::Model m;
        QString problem;
        QVERIFY(block.model(&m, &problem));
        QVERIFY(m.rings.isEmpty());   // per-ring is off: a flat disc
        KinematicModelBlock::Model fit;
        fit.x0 = 40; fit.y0 = 41; fit.pa = 10; fit.incl = 50; fit.rmax = 30; fit.vsys = 5;
        fit.vrot = 100; fit.sigma = 8;
        fit.rings = { { 10, 5, 40, 60 }, { 20, 6, 45, 80 }, { 30, 7, 50, 100 } };
        block.setModel(fit);   // three rings: per-ring comes on
        QVERIFY(block.model(&m, &problem));
        QCOMPARE(m.rings.size(), 3);
        QCOMPARE(m.x0, 40.0);
        QCOMPARE(m.rings[2][3], 100.0);
        // The saved set is what a new session starts from.
        const QVariantMap saved = block.savedParameters();
        QCOMPARE(saved.value(QStringLiteral("incl")).toDouble(), 50.0);
        // The table, its switch and the summaries come back from what was saved, so closing the
        // tool after a build loses none of it.
        block.setFitSummary(QStringLiteral("fit: PA 10"));
        block.setOverlaySummary(QStringLiteral("median 3"));
        KinematicModelBlock again(100, 100, QString());
        again.restore(block.savedParameters());
        QVERIFY(again.model(&m, &problem));
        QCOMPARE(m.rings.size(), 3);
        QCOMPARE(again.fitSummary(), QStringLiteral("fit: PA 10"));
        QCOMPARE(again.overlaySummary(), QStringLiteral("median 3"));
        // A new fit drops the line about the model before it.
        again.setFitSummary(QStringLiteral("second fit"));
        QVERIFY(again.overlaySummary().isEmpty());
        // A ring that does not read is refused with the reason, not run as a zero.
        auto *table = block.findChild<QTableWidget *>();
        QVERIFY(table);
        table->item(1, 2)->setText(QStringLiteral("abc"));
        QVERIFY(!block.model(&m, &problem));
        QVERIFY(problem.contains(QStringLiteral("Ring 2")));
    }

    void kinematicModelOpensOnTheBandsVelocities()
    {
        const auto start = visivo::kinematic::startVelocities(1000.0, 1400.0, 4.0);
        KinematicModelBlock block(100, 100, QString(), start);
        KinematicModelBlock::Model m;
        QString problem;
        QVERIFY(block.model(&m, &problem));
        QCOMPARE(m.vsys, 1200.0);
        QCOMPARE(m.vrot, 100.0);
        QCOMPARE(m.sigma, 10.0);
        // The values kept from the last session on the cube win.
        block.restore({ { QStringLiteral("vsys"), 1087.5 } });
        QVERIFY(block.model(&m, &problem));
        QCOMPARE(m.vsys, 1087.5);
        // An axis in GHz: three decimals would round these away.
        KinematicModelBlock fine(100, 100, QString(),
                                 visivo::kinematic::startVelocities(1.4200, 1.4210, 1.0e-5));
        QVERIFY(fine.model(&m, &problem));
        QCOMPARE(m.vsys, 1.4205);
        QCOMPARE(m.vrot, 0.00025);
        QCOMPARE(m.sigma, 0.000025);
    }

    void stackFits_data() { momentBlockFits_data(); }
    void stackFits()
    {
        QFETCH(int, width);
        const auto make = []() -> QWidget * { return new StackBlock(QStringLiteral("d1")); };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void lteFits_data() { momentBlockFits_data(); }
    void lteFits()
    {
        QFETCH(int, width);
        // The session's datasets as the backend lists them, one with a file name
        // far longer than the column; the host's own window range and regions.
        QVector<LteParamBlock::DatasetChoice> datasets;
        datasets.append({ QStringLiteral("d1"), QStringLiteral("cube"),
                          QStringLiteral("/data/WALLABY.fits"),
                          QStringLiteral("WALLABY.fits  (cube, 196\u00d7280\u00d7109)") });
        datasets.append({ QStringLiteral("d2"), QStringLiteral("image"),
                          QStringLiteral("/data/G034.4+0.2_C18O_integrated_intensity_map.fits"),
                          QStringLiteral("G034.4+0.2_C18O_integrated_intensity_map.fits  (2-D map, "
                                         "512\u00d7512)") });
        const auto make = []() -> QWidget * {
            LteParamBlock::Context ctx;
            ctx.backendUrl = QStringLiteral("http://127.0.0.1:9");   // refuses at once
            ctx.sessionId = QStringLiteral("s1");
            ctx.hostDatasetId = QStringLiteral("d1");
            ctx.hostRestFreqHz = 330.587965e9;
            ctx.vMinKms = -1234.5678;
            ctx.vMaxKms = 1234.5678;
            ctx.windowSource = QStringLiteral("the spectral range shown in this window");
            return new LteParamBlock(ctx);
        };
        // The datasets arrive after the block is shown: its combos are measured
        // again when they are filled.
        const auto fill = [sets = datasets](QWidget *block) {
            auto *lte = static_cast<LteParamBlock *>(block);
            lte->fillDatasetCombos(sets);
            lte->setEnabled(true);
        };
        const QString clipped = clippedAt(make, width, fill);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void rgbFits_data() { momentBlockFits_data(); }
    void rgbFits()
    {
        QFETCH(int, width);
        // Layers named by what a survey's files are called.
        QStringListModel layers(QStringList{
                QStringLiteral("HGL_spire500_Dec0.06_1Jy_long_survey_name.fits"),
                QStringLiteral("G034.4+0.2_C18O_integrated_intensity_map.fits"),
                QStringLiteral("PACS70.fits") });
        const auto make = [&layers]() -> QWidget * {
            return new RgbToolBlock(&layers, {}, {});
        };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void rgbListFollowsTheLayers()
    {
        QStringListModel layers(QStringList{ QStringLiteral("a"), QStringLiteral("b"),
                                             QStringLiteral("c") });
        // The headers give 70, 500 and 160 micron: the 500 starts on top (red).
        const std::vector<double> lambda = { 70e-6, 500e-6, 160e-6 };
        const auto wavelengthOf = [&lambda](int row) {
            return size_t(row) < lambda.size() ? lambda[size_t(row)] : std::nan("");
        };
        // Only row 2 overlaps the base (and a layer added later is not known not to).
        RgbToolBlock block(&layers, wavelengthOf, [](int row) { return row == 2 || row >= 3; });
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        // Only row 2 starts ticked: it alone is in.
        QCOMPARE(chosen, (std::vector<int>{ 2 }));
        QCOMPARE(left, (std::vector<int>{ 1, 0 }));

        // A layer added while the tool is open joins ticked, at the end.
        QVERIFY(layers.insertRows(3, 1));
        QVERIFY(layers.setData(layers.index(3), QStringLiteral("new")));
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 2, 3 }));

        // One removed leaves; the rows after it move up with their layers.
        QVERIFY(layers.removeRows(0, 1));
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 1, 2 }));
        QCOMPARE(left, (std::vector<int>{ 0 }));
        auto *list = block.findChild<QListWidget *>();
        QVERIFY(list);
        QCOMPARE(list->count(), 3);
        // A layer renamed on its card is renamed here.
        QVERIFY(layers.setData(layers.index(1), QStringLiteral("renamed")));
        QCOMPARE(list->item(1)->text(), QStringLiteral("renamed"));
    }

    void rgbAddedLayerFollowsTheWavelengthOrder()
    {
        QStringListModel layers(QStringList{ QStringLiteral("p70"), QStringLiteral("p500") });
        std::vector<double> lambda = { 70e-6, 500e-6 };
        RgbToolBlock block(&layers, [&lambda](int row) { return lambda[size_t(row)]; }, {});
        auto *list = block.findChild<QListWidget *>();
        QVERIFY(list);
        const auto names = [list]() {
            QStringList n;
            for (int i = 0; i < list->count(); ++i)
                n << list->item(i)->text();
            return n;
        };
        QCOMPARE(names(), (QStringList{ QStringLiteral("p500"), QStringLiteral("p70") }));

        // A 160 micron layer added later goes between them, ticked, not at the end.
        list->item(1)->setCheckState(Qt::Unchecked);   // the ticks travel with the items
        lambda.push_back(160e-6);
        QVERIFY(layers.insertRows(2, 1));
        QVERIFY(layers.setData(layers.index(2), QStringLiteral("p160")));
        // setData after the insert: the list was built with the placeholder name.
        QCOMPARE(list->count(), 3);
        // Not inside the model's signal (the window is still adding the layer, and
        // the lookup may wait on a file header): the list is sorted a turn later.
        QCOMPARE(list->item(2)->text(), QStringLiteral("p160"));
        QApplication::processEvents();
        QCOMPARE(list->item(1)->text(), QStringLiteral("p160"));
        QCOMPARE(list->item(1)->checkState(), Qt::Checked);
        QCOMPARE(list->item(2)->checkState(), Qt::Unchecked);
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 1, 2 }));   // layer rows: p500, then the new one
        QCOMPARE(left, (std::vector<int>{ 0 }));

        // The user drags a row: the order is theirs from then on, and the next
        // layer joins at the end whatever its wavelength.
        QVERIFY(list->model()->moveRow(QModelIndex(), 2, QModelIndex(), 0));
        lambda.push_back(1000e-6);   // the longest: automatic order would put it on top
        QVERIFY(layers.insertRows(3, 1));
        QApplication::processEvents();
        QCOMPARE(list->count(), 4);
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen.back(), 3);
        QCOMPARE(left.size(), size_t(1));
    }

    void rgbListSurvivesAModelReset()
    {
        ResettableList layers(QStringList{ QStringLiteral("a"), QStringLiteral("b"),
                                           QStringLiteral("c") });
        RgbToolBlock block(&layers, {}, [](int row) { return row == 0 || row == 2; });
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0, 2 }));
        // The master is replaced: the list keeps its order and ticks.
        layers.reset();
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0, 2 }));
        QCOMPARE(left, (std::vector<int>{ 1 }));
        // A reset that changed the rows starts the list over, ticked as at the start.
        layers.setStringList(QStringList{ QStringLiteral("x"), QStringLiteral("y") });
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0 }));
    }

    void rgbListStartsWithEveryLayerTickedWithoutAPredicate()
    {
        QStringListModel layers(QStringList{ QStringLiteral("a"), QStringLiteral("b") });
        RgbToolBlock block(&layers, {}, {});
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0, 1 }));
        // There is no "Add image file…" in the block: images join through "+ Add layer…".
        for (QPushButton *b : block.findChildren<QPushButton *>())
            QVERIFY(!b->text().contains(QStringLiteral("Add image")));
    }

    void rgbListRechecksALayerAddedBeforeItWasPlaced()
    {
        QStringListModel layers(QStringList{ QStringLiteral("a"), QStringLiteral("b") });
        // Row 2 cannot be told at insertion (not placed yet), then turns out not to overlap.
        bool placed = false;
        RgbToolBlock block(&layers, {}, [&placed](int row) { return row < 2 || !placed; });
        QVERIFY(layers.insertRows(2, 1));
        QVERIFY(layers.setData(layers.index(2), QStringLiteral("other field")));
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        QCOMPARE(chosen.size(), size_t(3));   // ticked for now
        placed = true;
        QTest::qWait(20);   // the event loop comes back: the tick is asked again
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0, 1 }));
        QCOMPARE(left, (std::vector<int>{ 2 }));
    }

    void rgbApplyNeedsTwoImages()
    {
        QStringListModel layers(QStringList{ QStringLiteral("a"), QStringLiteral("b") });
        RgbToolBlock block(&layers, {}, [](int row) { return row == 0; });
        int applied = 0;
        QObject::connect(&block, &RgbToolBlock::applyRequested, &block,
                         [&applied](const std::vector<int> &chosen, const std::vector<int> &) {
                             applied = int(chosen.size());
                         });
        QPushButton *apply = nullptr;
        for (QPushButton *b : block.findChildren<QPushButton *>())
            if (b->text() == QStringLiteral("Apply"))
                apply = b;
        QVERIFY(apply);
        apply->click();
        QCOMPARE(applied, 0);   // one ticked: nothing is applied
        // Tick the second: both go, in list order.
        block.findChild<QListWidget *>()->item(1)->setCheckState(Qt::Checked);
        apply->click();
        QCOMPARE(applied, 2);
    }

    void regionPropertiesFits_data() { momentBlockFits_data(); }
    void regionPropertiesFits()
    {
        QFETCH(int, width);
        // A polygon (the table of vertices, the longest block) and a circle, no
        // dataset on the backend: the pixel frame, with the note saying so.
        for (const bool polygon : { true, false }) {
            const auto make = [polygon]() -> QWidget * {
                visivo::regions::Region r;
                r.id = 1;
                r.name = QStringLiteral("NGC 3190 core");
                if (polygon) {
                    r.shape = visivo::regions::Shape::Polygon;
                    r.points = { { 10.5, 20.5 }, { 30.5, 20.5 }, { 20.5, 40.5 } };
                } else {
                    r.shape = visivo::regions::Shape::Circle;
                    r.center = { 123.456, 234.567 };
                    r.radius = 12.5;
                }
                auto *block = new RegionPropertiesBlock({});
                block->showRegion(r);
                return block;
            };
            const QString clipped = clippedAt(make, width);
            QVERIFY2(clipped.isEmpty(),
                     qPrintable((polygon ? QStringLiteral("polygon:\n") : QStringLiteral("circle:\n"))
                                + clipped));
        }
    }

    void regionPropertiesVertexTableFitsSkyText_data() { momentBlockFits_data(); }
    void regionPropertiesVertexTableFitsSkyText()
    {
        QFETCH(int, width);
        // The widest text a sky frame gives a vertex: sexagesimal to 0.1 ms of
        // time and 1 mas of arc (formatPosition), and degrees to 8 decimals.
        const std::vector<std::array<QString, 2>> frames[] = {
            { { QStringLiteral("10:21:57.1234"), QStringLiteral("-12:34:56.789") },
              { QStringLiteral("23:59:59.9999"), QStringLiteral("-89:59:59.999") },
              { QStringLiteral("00:00:00.0000"), QStringLiteral("+00:00:00.000") } },
            { { QStringLiteral("155.48808333"), QStringLiteral("-12.58244722") },
              { QStringLiteral("359.99999999"), QStringLiteral("-89.99999999") },
              { QStringLiteral("0.00000000"), QStringLiteral("0.00000000") } } };
        for (const auto &vertices : frames) {
            const auto make = []() -> QWidget * {
                visivo::regions::Region r;
                r.id = 1;
                r.name = QStringLiteral("Polygon 1");
                r.shape = visivo::regions::Shape::Polygon;
                r.points = { { 10.5, 20.5 }, { 30.5, 20.5 }, { 20.5, 40.5 } };
                auto *block = new RegionPropertiesBlock({});
                block->showRegion(r);
                return block;
            };
            // Typed in as the converted text would be: the table is what is measured.
            const auto fill = [&vertices](QWidget *block) {
                auto *table = block->findChild<QTableWidget *>();
                QVERIFY(table);
                // More rows than the table shows at once, so its scroll bar takes room too.
                constexpr int kRows = 12;
                table->setRowCount(kRows);
                for (int i = 0; i < kRows; ++i)
                    for (int c = 0; c < 2; ++c)
                        table->setItem(i, c, new QTableWidgetItem(
                                vertices[std::size_t(i) % vertices.size()][std::size_t(c)]));
            };
            const QString clipped = clippedAt(make, width, fill);
            QVERIFY2(clipped.isEmpty(), qPrintable(vertices[0][0] + QStringLiteral(":\n") + clipped));
        }
    }

    void regionPropertiesEnterApplies()
    {
        // Enter in the name, a size, the angle or a vertex cell is an Apply, as
        // the dialog's default button was; typed numbers are read, not lost.
        visivo::regions::Region r;
        r.id = 1;
        r.name = QStringLiteral("Box");
        r.shape = visivo::regions::Shape::Box;
        r.center = { 50, 60 };
        r.size = { 10, 20 };
        RegionPropertiesBlock block({});
        block.show();
        block.showRegion(r);
        QApplication::processEvents();
        visivo::regions::Region edited;
        int applied = 0;
        QObject::connect(&block, &RegionPropertiesBlock::regionEdited, &block,
                         [&](const visivo::regions::Region &e) {
                             edited = e;
                             ++applied;
                         });
        // The first size field: the number boxes of the region's own style are
        // another widget's children.
        QDoubleSpinBox *width = nullptr;
        for (QDoubleSpinBox *spin : block.findChildren<QDoubleSpinBox *>()) {
            const bool inStyle = spin->parentWidget()
                    && QByteArray(spin->parentWidget()->metaObject()->className())
                            == "RegionStyleEditor";
            if (!inStyle && !width)
                width = spin;
        }
        QVERIFY(width);
        width->findChild<QLineEdit *>()->selectAll();
        QTest::keyClicks(width->findChild<QLineEdit *>(), QStringLiteral("33"));
        QTest::keyClick(width->findChild<QLineEdit *>(), Qt::Key_Return);
        QTRY_COMPARE(applied, 1);
        QCOMPARE(edited.size[0], 33.0);

        // Enter in the style's line width applies it too, and the width is kept.
        QDoubleSpinBox *lineWidth = nullptr;
        for (QDoubleSpinBox *spin : block.findChildren<QDoubleSpinBox *>())
            if (spin->parentWidget()
                && QByteArray(spin->parentWidget()->metaObject()->className()) == "RegionStyleEditor"
                && spin->isVisible() && !lineWidth)
                lineWidth = spin;
        QVERIFY(lineWidth);
        lineWidth->findChild<QLineEdit *>()->selectAll();
        QTest::keyClicks(lineWidth->findChild<QLineEdit *>(), QStringLiteral("4"));
        QTest::keyClick(lineWidth->findChild<QLineEdit *>(), Qt::Key_Return);
        QTRY_COMPARE(applied, 2);
        QCOMPARE(edited.lineWidth, 4.0);
    }

    void regionPropertiesDoesNotConvertWhileHidden()
    {
        // A block behind another tool's does not follow region moves; it catches
        // up when it is shown again.
        visivo::regions::Region r;
        r.id = 1;
        r.shape = visivo::regions::Shape::Circle;
        r.center = { 10, 10 };
        r.radius = 5;
        RegionPropertiesBlock block({});
        block.showRegion(r);   // hidden: nothing is filled yet
        const auto x = block.findChildren<QLineEdit *>();
        QString before;
        for (QLineEdit *e : x)
            before += e->text();
        r.center = { 77, 88 };
        block.setRegion(r);
        QTest::qWait(150);
        QString hiddenText;
        for (QLineEdit *e : block.findChildren<QLineEdit *>())
            hiddenText += e->text();
        QCOMPARE(hiddenText, before);
        block.show();
        QTRY_VERIFY(block.findChildren<QLineEdit *>().size() > 0);
        // The pixel frame counts from 1: 77 is read as 78.
        bool shown = false;
        for (QLineEdit *e : block.findChildren<QLineEdit *>())
            shown = shown || e->text().startsWith(QStringLiteral("78"));
        QVERIFY(shown);
    }

    void regionPropertiesFollowsTheSelection()
    {
        visivo::regions::RegionList list;
        visivo::regions::Region a;
        a.shape = visivo::regions::Shape::Circle;
        a.center = { 10, 10 };
        a.radius = 5;
        const int idA = list.add(a);
        a.center = { 50, 50 };
        const int idB = list.add(a);

        RegionPropertiesBlock block({});
        block.showRegion(*list.find(idA));
        QCOMPARE(block.regionId(), idA);
        list.select(idB);
        QVERIFY(block.follow(list));   // retargeted to the selection
        QCOMPARE(block.regionId(), idB);
        list.select(-1);
        QVERIFY(block.follow(list));   // nothing selected: keeps the one shown
        QCOMPARE(block.regionId(), idB);
        list.remove(idB);
        QVERIFY(!block.follow(list));  // its region is gone: the window releases it
    }

    void aSmallThresholdSurvivesSaveAndReopen()
    {
        // 0.1 in a unit a million times smaller, shown in the file's: 1e-7. Saved
        // and reopened in a fresh block it is still 1e-7, not rounded to zero.
        visivo::moment::Config c;
        c.channelEnd = 20;
        c.maskEnabled = true;
        c.thresholdAuto = false;
        c.thresholdValue = 0.1;
        MomentToolBlock first(32, QString());
        first.setConfig(c);
        first.rescaleThreshold(1e-6);
        first.config(&c, nullptr);
        QVERIFY(qAbs(c.thresholdValue - 1e-7) < 1e-12);
        MomentToolBlock second(32, QString());
        second.setConfig(c);
        visivo::moment::Config back;
        second.config(&back, nullptr);
        QVERIFY2(qAbs(back.thresholdValue - 1e-7) < 1e-12,
                 qPrintable(QString::number(back.thresholdValue, 'g', 10)));
    }

    // ── The particle window's smoothing tool and filter editors (issue #818) ──
    void fieldFilterEditorFits_data() { momentBlockFits_data(); }
    void fieldFilterEditorFits()
    {
        QFETCH(int, width);
        const auto make = []() -> QWidget * {
            auto *editor = new FieldFilterEditor;
            editor->begin({ QStringLiteral("star_formation_rate"),
                            QStringLiteral("smoothing_length") });
            editor->setStatus(QStringLiteral("Give a field and a value."), true);
            return editor;
        };
        const QString clipped = clippedAt(make, width);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void regionEditorFits_data() { momentBlockFits_data(); }
    void regionEditorFits()
    {
        QFETCH(int, width);
        // Both shapes, with coordinates as large as a snapshot's kpc/h and a status line.
        for (const QString &shape : { QStringLiteral("box"), QStringLiteral("sphere") }) {
            const auto make = [&shape]() -> QWidget * {
                auto *editor = new RegionFilterEditor;
                BackendTabularFilter existing;
                existing.shape = shape;
                existing.name = QStringLiteral("Northern outflow");
                existing.fields = { QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") };
                existing.minimum = { -123456.78901234, -123456.78901234, -123456.78901234 };
                existing.maximum = { 123456.78901234, 123456.78901234, 123456.78901234 };
                existing.centre = { 12345.678901234, -12345.678901234, 12345.678901234 };
                existing.radius = 54321.0987654;
                RegionFilterEditor::Centres centres;
                centres.particle = []() { return std::nullopt; };
                centres.objectWhy = []() { return QStringLiteral("Select an object first."); };
                editor->begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                              { 0, 1, 0, 1, 0, 1 }, {}, &existing, centres);
                editor->setStatus(QStringLiteral("Another 3-D region is already called "
                                                 "“Northern outflow”. Choose another name."),
                                  true);
                return editor;
            };
            const QString clipped = clippedAt(make, width);
            QVERIFY2(clipped.isEmpty(), qPrintable(shape + ": " + clipped));
        }
    }

    void aFieldFilterNeedsAValue()
    {
        FieldFilterEditor editor;
        editor.begin({ QStringLiteral("mass"), QStringLiteral("temperature") });
        QSignalSpy applied(&editor, &FieldFilterEditor::applied);
        const auto buttons = editor.findChildren<QPushButton *>();
        QPushButton *add = nullptr;
        for (QPushButton *b : buttons)
            if (b->text() == QStringLiteral("Add"))
                add = b;
        QVERIFY(add);
        add->click();
        QCOMPARE(applied.count(), 0);   // no value: kept open, with a reason
        editor.findChild<QLineEdit *>()->setText(QStringLiteral(" 1e10 "));
        add->click();
        QCOMPARE(applied.count(), 1);
        const auto filter = applied.first().first().value<BackendTabularFilter>();
        QCOMPARE(filter.field, QStringLiteral("mass"));
        QCOMPARE(filter.value, QStringLiteral("1e10"));
    }

    void aRegionNameInUseKeepsTheEditorOpen()
    {
        RegionFilterEditor editor;
        editor.begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                     { 0, 1, 0, 1, 0, 1 }, []() { return QStringList{ QStringLiteral("Region 1") }; },
                     nullptr, {});
        // The name offered is the first free one; typing a taken one is refused.
        auto *name = editor.findChildren<QLineEdit *>().first();
        QCOMPARE(name->text(), QStringLiteral("Region 2"));
        name->setText(QStringLiteral(" region 1 "));
        QSignalSpy applied(&editor, &RegionFilterEditor::applied);
        QPushButton *add = nullptr;
        for (QPushButton *b : editor.findChildren<QPushButton *>())
            if (b->text() == QStringLiteral("Add region"))
                add = b;
        QVERIFY(add);
        add->click();
        QCOMPARE(applied.count(), 0);
        name->setText(QStringLiteral("Halo A"));
        add->click();
        QCOMPARE(applied.count(), 1);
        const auto region = applied.first().first().value<BackendTabularFilter>();
        QCOMPARE(region.shape, QStringLiteral("box"));
        QCOMPARE(region.name, QStringLiteral("Halo A"));
        QCOMPARE(region.minimum[0], 0.0);
        QCOMPARE(region.maximum[2], 1.0);
    }

    void aNameFreedWhileTheEditorIsOpenIsAccepted()
    {
        // A region removed from the list while the Add block stays open frees its name:
        // the block asks the list again when Add is pressed.
        QStringList taken{ QStringLiteral("Halo A") };
        RegionFilterEditor editor;
        editor.begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                     { 0, 1, 0, 1, 0, 1 }, [&taken]() { return taken; }, nullptr, {});
        auto *name = editor.findChildren<QLineEdit *>().first();
        name->setText(QStringLiteral("Halo A"));
        QSignalSpy applied(&editor, &RegionFilterEditor::applied);
        QPushButton *add = nullptr;
        for (QPushButton *b : editor.findChildren<QPushButton *>())
            if (b->text() == QStringLiteral("Add region"))
                add = b;
        QVERIFY(add);
        add->click();
        QCOMPARE(applied.count(), 0);
        taken.clear();   // Halo A was removed
        add->click();
        QCOMPARE(applied.count(), 1);
    }

    void enterInTheNameAddsTheRegion()
    {
        RegionFilterEditor editor;
        editor.begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                     { 0, 1, 0, 1, 0, 1 }, {}, nullptr, {});
        QSignalSpy applied(&editor, &RegionFilterEditor::applied);
        auto *name = editor.findChildren<QLineEdit *>().first();
        QTest::keyClick(name, Qt::Key_Return);
        QCOMPARE(applied.count(), 1);
    }

    void enterInANumberAddsTheRegionOnce()
    {
        RegionFilterEditor editor;
        editor.begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                     { 0, 1, 0, 1, 0, 1 }, {}, nullptr, {});
        editor.show();
        QApplication::processEvents();
        QSignalSpy applied(&editor, &RegionFilterEditor::applied);
        auto *spin = editor.findChildren<QDoubleSpinBox *>().first();
        QTest::keyClick(spin->findChild<QLineEdit *>(), Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(applied.count(), 1);
    }

    void anEditorOpeningLowInAPageIsScrolledIntoView()
    {
        // A long page (a list and its buttons) with the editor under it: the Inspector's
        // scroll area is brought to the editor, whole.
        auto *page = new QWidget;
        auto *layout = new QVBoxLayout(page);
        auto *filler = new QWidget;
        filler->setMinimumHeight(900);
        layout->addWidget(filler);
        auto *editor = new FieldFilterEditor;
        editor->begin({ QStringLiteral("mass"), QStringLiteral("temperature") });
        layout->addWidget(editor);
        QScrollArea area;
        area.setWidgetResizable(true);
        area.setWidget(page);
        area.resize(300, 500);
        area.show();
        QVERIFY(QTest::qWaitForWindowExposed(&area));
        editor->revealInScrollArea();
        QTest::qWait(150);
        const int top = editor->mapTo(page, QPoint(0, 0)).y();
        const int value = area.verticalScrollBar()->value();
        QVERIFY2(value <= top && top + editor->height() <= value + area.viewport()->height(),
                 qPrintable(QStringLiteral("value %1, editor %2..%3, view %4")
                                    .arg(value).arg(top).arg(top + editor->height())
                                    .arg(area.viewport()->height())));
    }

    void aBoxWithoutVolumeIsRefused()
    {
        RegionFilterEditor editor;
        editor.begin({ QStringLiteral("x"), QStringLiteral("y"), QStringLiteral("z") },
                     { 0, 1, 2, 2, 0, 1 }, {}, nullptr, {});   // y has no extent
        QSignalSpy applied(&editor, &RegionFilterEditor::applied);
        for (QPushButton *b : editor.findChildren<QPushButton *>())
            if (b->text() == QStringLiteral("Add region"))
                b->click();
        QCOMPARE(applied.count(), 0);
    }

    void aToolBlockShowsAndHidesRowsByTheirField()
    {
        ToolParamBlock block;
        auto *a = new QDoubleSpinBox;
        auto *b = new QDoubleSpinBox;
        block.addSection(QStringLiteral("One"));
        block.addRow(QStringLiteral("A"), a);
        block.addSection(QStringLiteral("Two"));
        block.addRow(QStringLiteral("B"), b);
        block.show();
        QVERIFY(a->isVisible() && b->isVisible());
        block.setRowVisible(b, false);   // a row of the second section
        QVERIFY(a->isVisible());
        QVERIFY(!b->isVisible());
        block.setRowVisible(b, true);
        QVERIFY(b->isVisible());
    }

    static ParticleSmoothBlock::Source smoothSource(bool velocity)
    {
        ParticleSmoothBlock::Source source;
        // Nothing answers here: the grid check fails at once, as it does with the backend away.
        source.backendUrl = QStringLiteral("http://127.0.0.1:1");
        source.fields = { QStringLiteral("star_formation_rate"),
                          QStringLiteral("density"), QStringLiteral("mass"),
                          QStringLiteral("vx"), QStringLiteral("vy"), QStringLiteral("vz") };
        source.lengthUnit = QStringLiteral("ckpc/h");
        source.startWithVelocity = velocity;
        source.sceneBounds = []() -> std::optional<visivo::smooth::Bounds> {
            return visivo::smooth::Bounds{ -123456.123456, -123456.123456, -123456.123456,
                                           123456.123456, 123456.123456, 123456.123456 };
        };
        source.camera = [](std::function<void(const QJsonObject &, const QString &)> done) {
            done({}, QStringLiteral("no view"));
        };
        return source;
    }

    void smoothBlockFits_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("product");   // 0 slice, 1 cube, 2 velocity field
        for (int product = 0; product < 3; ++product)
            for (int width = InspectorFit::kBlockWidth; width <= 640 - 56; width += 17)
                QTest::newRow(qPrintable(QStringLiteral("%1 px, product %2").arg(width).arg(product)))
                        << width << product;
    }
    void smoothBlockFits()
    {
        QFETCH(int, width);
        QFETCH(int, product);
        const auto make = [product]() -> QWidget * {
            auto *block = new ParticleSmoothBlock(smoothSource(product == 2));
            if (product == 1) {
                // The product combo is the second combo: choose the cube.
                const auto combos = block->findChildren<QComboBox *>();
                if (combos.size() > 1)
                    combos[1]->setCurrentIndex(1);
            }
            return block;
        };
        const QString clipped = clippedAt(make, width, {}, /*insideCard=*/true);
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }

    void eachSmoothProductKeepsItsWeighting()
    {
        // The velocity field's mass weighting must not stay on the next slice (#821).
        ParticleSmoothBlock block(smoothSource(false));
        block.show();
        QApplication::processEvents();
        QComboBox *product = nullptr, *weighting = nullptr;
        for (QComboBox *c : block.findChildren<QComboBox *>()) {
            if (c->findText(QStringLiteral("Velocity field (vectors)")) >= 0)
                product = c;
            if (c->findText(QStringLiteral("Mass-weighted")) >= 0)
                weighting = c;
        }
        QVERIFY(product && weighting);
        QCheckBox *normalise = nullptr;
        for (QCheckBox *c : block.findChildren<QCheckBox *>())
            if (c->text().startsWith(QStringLiteral("Divide by the kernel sum")))
                normalise = c;
        QVERIFY(normalise);
        const auto choose = [](QComboBox *c, visivo::smooth::Kind k) {
            c->setCurrentIndex(c->findData(int(k)));
        };
        const auto weightingIs = [weighting](visivo::smooth::Weighting w) {
            return weighting->currentData().toInt() == int(w);
        };

        QVERIFY(weightingIs(visivo::smooth::Weighting::Volume));
        choose(product, visivo::smooth::Kind::Velocity);
        QVERIFY(weightingIs(visivo::smooth::Weighting::Mass));
        choose(product, visivo::smooth::Kind::Slice);   // the user report
        QVERIFY(weightingIs(visivo::smooth::Weighting::Volume));
        QVERIFY(normalise->isChecked() && normalise->isEnabled());
        choose(product, visivo::smooth::Kind::Velocity);   // not yet changed there: mass again
        QVERIFY(weightingIs(visivo::smooth::Weighting::Mass));
        choose(product, visivo::smooth::Kind::Slice);
        normalise->setChecked(false);   // the slice's own choice
        choose(product, visivo::smooth::Kind::Velocity);
        QVERIFY(weightingIs(visivo::smooth::Weighting::Mass));   // a mean velocity
        QVERIFY(normalise->isChecked() && !normalise->isEnabled());
        weighting->setCurrentIndex(weighting->findData(int(visivo::smooth::Weighting::Volume)));
        choose(product, visivo::smooth::Kind::Slice);
        QVERIFY(weightingIs(visivo::smooth::Weighting::Volume));
        QVERIFY(normalise->isEnabled() && !normalise->isChecked());
        choose(product, visivo::smooth::Kind::Velocity);   // what was last used there
        QVERIFY(weightingIs(visivo::smooth::Weighting::Volume));
        choose(product, visivo::smooth::Kind::Cube);   // a cube shares the slice's
        QVERIFY(weightingIs(visivo::smooth::Weighting::Volume));
        QVERIFY(!normalise->isChecked());

        // A mass-weighted slice comes back mass-weighted, normalised.
        weighting->setCurrentIndex(weighting->findData(int(visivo::smooth::Weighting::Mass)));
        choose(product, visivo::smooth::Kind::Velocity);
        choose(product, visivo::smooth::Kind::Slice);
        QVERIFY(weightingIs(visivo::smooth::Weighting::Mass));
        QVERIFY(normalise->isChecked() && !normalise->isEnabled());
    }

    void smoothBlockSurvivesBeingDeleted()
    {
        // The tool switched off, or the window closed, with the grid check still out.
        auto *block = new ParticleSmoothBlock(smoothSource(false));
        block->show();
        QApplication::processEvents();
        delete block;
        QTest::qWait(300);   // the check's answer arrives at nothing
        QApplication::processEvents();
    }

    void smoothBlockFollowsTheWindowsColumns()
    {
        // The scene's axes are remapped or a quantity is added while the tool is on: the next
        // grid check asks the window again, keeps the quantity chosen and re-labels the units.
        auto columns = std::make_shared<ParticleSmoothBlock::Source::Columns>();
        columns->fields = { QStringLiteral("density"), QStringLiteral("mass") };
        columns->lengthUnit = QStringLiteral("kpc/h");
        auto source = smoothSource(false);
        source.fields = columns->fields;
        source.columns = [columns]() { return std::optional(*columns); };
        ParticleSmoothBlock block(source);
        block.show();
        QApplication::processEvents();
        QComboBox *quantity = nullptr;
        for (QComboBox *c : block.findChildren<QComboBox *>())
            if (c->findText(QStringLiteral("mass")) >= 0)
                quantity = c;
        QVERIFY(quantity);
        quantity->setCurrentText(QStringLiteral("mass"));
        columns->fields = { QStringLiteral("temperature"), QStringLiteral("mass"),
                            QStringLiteral("density") };
        columns->lengthUnit = QStringLiteral("Mpc");
        block.hide();
        block.show();   // the window asks again when the block is shown
        QApplication::processEvents();
        QCOMPARE(quantity->count(), 3);
        QCOMPARE(quantity->currentText(), QStringLiteral("mass"));
        bool relabelled = false;
        for (QLabel *label : block.findChildren<QLabel *>())
            relabelled = relabelled || label->text().contains(QStringLiteral("Mpc"));
        QVERIFY(relabelled);   // the unit line under Where
    }

    void smoothBlockShutsDownWithoutSpeakingAgain()
    {
        // Tool switched off from inside one of its own signals: the block is still there when
        // control comes back, deletes itself later and tells nobody.
        QPointer<ParticleSmoothBlock> block(new ParticleSmoothBlock(smoothSource(false)));
        QSignalSpy product(block.data(), &ParticleSmoothBlock::productReady);
        block->show();
        block->shutDown();
        QVERIFY(block);   // not yet deleted
        QVERIFY(!block->isVisible());
        QTest::qWait(50);
        QVERIFY(!block);
        QCOMPARE(product.count(), 0);
    }

    void aMakeQueuedByEnterDoesNotOutliveTheTool()
    {
        // Enter queues the Make click; the tool is switched off before it is delivered.
        QPointer<ParticleSmoothBlock> block(new ParticleSmoothBlock(smoothSource(false)));
        block->show();
        QApplication::processEvents();
        QTest::keyClick(block->findChildren<QDoubleSpinBox *>().first()->findChild<QLineEdit *>(),
                        Qt::Key_Return);
        block->shutDown();
        QTest::qWait(50);   // the click is delivered, then the block is deleted
        QVERIFY(!block);
        // Nothing to assert on a task that must not exist beyond the block being gone without
        // a crash or a progress sheet left behind.
        for (QWidget *w : QApplication::topLevelWidgets())
            QVERIFY(!w->inherits("QProgressDialog") || !w->isVisible());
    }

    void smoothBlockMakesOnEnter()
    {
        // Enter in a number presses Make (the grid check is out, so the click waits for it).
        ParticleSmoothBlock block(smoothSource(false));
        block.show();
        QApplication::processEvents();
        QPushButton *make = nullptr;
        for (QPushButton *b : block.findChildren<QPushButton *>())
            if (b->text().startsWith(QStringLiteral("Make")))
                make = b;
        QVERIFY(make);
        QSignalSpy clicked(make, &QPushButton::clicked);
        QDoubleSpinBox *spin = block.findChildren<QDoubleSpinBox *>().first();
        QTest::keyClick(spin->findChild<QLineEdit *>(), Qt::Key_Return);
        QApplication::processEvents();
        QCOMPARE(clicked.count(), 1);
    }

    void smoothBlockHidesTheRowsOfOtherProducts()
    {
        ParticleSmoothBlock block(smoothSource(false));
        block.show();
        QApplication::processEvents();
        const auto spins = block.findChildren<QDoubleSpinBox *>();
        const auto combos = block.findChildren<QComboBox *>();
        // A slice has a window size; the cube's box corners are not shown.
        int visibleLengths = 0;
        for (QDoubleSpinBox *spin : spins)
            if (spin->isVisible() && spin->decimals() == 6)   // the length boxes
                ++visibleLengths;
        QCOMPARE(visibleLengths, 5);   // centre x, y, z and the window's width and height
        // Switch to the cube: the box corners (six) replace them.
        for (QComboBox *combo : combos)
            if (combo->count() >= 3 && combo->itemText(1).startsWith(QStringLiteral("Cube")))
                combo->setCurrentIndex(1);
        QApplication::processEvents();
        visibleLengths = 0;
        for (QDoubleSpinBox *spin : spins)
            if (spin->isVisible() && spin->decimals() == 6)   // the length boxes
                ++visibleLengths;
        QCOMPARE(visibleLengths, 6);
    }

    void theCheckSeesAClippedBlock()
    {
        // The measure itself: a block with a field that cannot fit is reported, so
        // a pass above means something.
        const auto make = []() -> QWidget * {
            auto *block = new ToolParamBlock;
            block->addNote(QStringLiteral("A note wraps."));
            auto *check = new QCheckBox(QStringLiteral(
                    "A check box text far too long to fit in a column that is two hundred px"));
            block->addRow({}, check);
            return block;
        };
        QVERIFY(!clippedAt(make, InspectorFit::kBlockWidth).isEmpty());
    }

    void theCheckSeesACellWidgetWiderThanItsCell()
    {
        // The table clips a cell's widget to its viewport: the Opacity spin box
        // with a minimum width of its own lost its arrows there while the block
        // as a whole looked fine.
        const auto make = []() -> QWidget * {
            auto *block = new ToolParamBlock;
            auto *table = new QTableWidget(1, 1);
            table->horizontalHeader()->setStretchLastSection(true);
            auto *spin = new QDoubleSpinBox;
            spin->setMinimumWidth(400);
            table->setCellWidget(0, 0, spin);
            block->addWidget(table);
            return block;
        };
        QVERIFY(clippedAt(make, InspectorFit::kBlockWidth).contains(QStringLiteral("cell widget")));
    }
};

QTEST_MAIN(TestToolParamLayout)
#include "test_tool_param_layout.moc"
