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
#include "IsoLevelsPanel.h"
#include "LinewidthBlock.h"
#include "LteParamBlock.h"
#include "MomentToolBlock.h"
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
#include <QStringListModel>
#include <QTableWidget>
#include <QtTest/QtTest>

#include <array>
#include <cmath>
#include <functional>

using InspectorFit::InspectorHost;

namespace {

// One block, shown in the Inspector's scroll area at @p width, laid out; what is
// clipped, as a readable string (empty when nothing is).
QString clippedAt(const std::function<QWidget *()> &make, int width,
                  const std::function<void(QWidget *)> &afterShown = {})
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
    return InspectorFit::clippedControls(block).join(QStringLiteral("\n"));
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
        RgbToolBlock block(&layers, wavelengthOf, { 2 });
        std::vector<int> chosen, left;
        block.rows(&chosen, &left);
        // Only row 2 was ticked on the layer cards: it alone is in.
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
        RgbToolBlock block(&layers, {}, { 0, 2 });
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
        // A reset that changed the rows starts the list over, all ticked.
        layers.setStringList(QStringList{ QStringLiteral("x"), QStringLiteral("y") });
        chosen.clear();
        left.clear();
        block.rows(&chosen, &left);
        QCOMPARE(chosen, (std::vector<int>{ 0, 1 }));
    }

    void rgbApplyNeedsTwoImages()
    {
        QStringListModel layers(QStringList{ QStringLiteral("a"), QStringLiteral("b") });
        RgbToolBlock block(&layers, {}, { 0 });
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
