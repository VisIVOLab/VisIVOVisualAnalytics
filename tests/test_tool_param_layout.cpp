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

#include "IsoLevelsPanel.h"
#include "MomentToolBlock.h"
#include "ToolParamBlock.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QTableWidget>
#include <QtTest/QtTest>

#include <functional>

using InspectorFit::InspectorHost;

namespace {

// One block, shown in the Inspector's scroll area at @p width, laid out; what is
// clipped, as a readable string (empty when nothing is).
QString clippedAt(const std::function<QWidget *()> &make, int width)
{
    QWidget *block = make();
    InspectorHost host(block, width);
    host.show();
    (void)QTest::qWaitForWindowExposed(&host);
    QApplication::processEvents();
    QApplication::processEvents();   // fitControls() ran in showEvent; the layout follows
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

}   // namespace

class TestToolParamLayout : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase() { VisivoTheme::applyTo(qApp); }

    void momentBlockFits_data()
    {
        QTest::addColumn<int>("width");
        QTest::newRow("default") << InspectorFit::kBlockWidth;
        QTest::newRow("widest") << 640 - 56;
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
