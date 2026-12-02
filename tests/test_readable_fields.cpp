// test_readable_fields.cpp
// No clipped labels in the narrow docks and panes (issue #584 fix round):
//  - FlowLayout wraps a strip of controls onto a second line, never past the edge;
//  - the Contours block at the Inspector's default width: its numbers show from
//    their start, nothing needs more width than the dock has, and the full text of
//    a long "Contours of" choice is in its tooltip.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "ColorMaps.h"
#include "ContourSettingsPanel.h"
#include "ContourToolBlock.h"
#include "FlowLayout.h"
#include "theme/VisivoTheme.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QComboBox>
#include <QHelpEvent>
#include <QLineEdit>
#include <QPushButton>
#include <QtTest/QtTest>

using namespace Qt::StringLiterals;

// The colour map names come from VTK in the app; the panel only lists them.
const std::string ColorMaps::DefaultColorMap = "Viridis";
std::vector<std::string> ColorMaps::GetColorMapNames()
{
    return { "Viridis", "Inferno" };
}

namespace {
// The Inspector opens 320 px wide (WorkspaceChrome); its page and the card have margins.
constexpr int kDockWidth = 300;
}

class TestReadableFields : public QObject
{
    Q_OBJECT

private slots:
    void aFlowOfButtonsWrapsInsteadOfOverflowing()
    {
        QWidget host;
        auto *flow = new FlowLayout(&host, 8, 6);
        QList<QPushButton *> buttons;
        for (const QString &text : { u"Whole band"_s, u"Path from region"_s, u"Path as region…"_s,
                                     u"Save as FITS…"_s })
            buttons << new QPushButton(text, &host);
        for (QPushButton *b : std::as_const(buttons))
            flow->addWidget(b);

        const int oneLine = flow->heightForWidth(2000);
        const int narrow = 200;
        QVERIFY2(flow->heightForWidth(narrow) > oneLine, "a narrow strip takes more lines");
        // Never wider than its widest button.
        int widest = 0;
        for (QPushButton *b : std::as_const(buttons))
            widest = std::max(widest, b->sizeHint().width());
        QVERIFY(flow->minimumSize().width() <= widest);

        host.resize(narrow, flow->heightForWidth(narrow));
        host.show();
        QApplication::processEvents();
        for (QPushButton *b : std::as_const(buttons))
            QVERIFY2(b->geometry().right() < narrow, qPrintable(b->text()));
    }

    void theContoursBlockFitsTheDock()
    {
        ContourToolBlock block(u"export"_s);
        // A value with all its digits, as the Estimate button writes it.
        visivo::contours::Settings s;
        s.levelMode = visivo::contours::LevelMode::Sigma;
        s.sigma = 5.32509984e-05;
        block.showSettings(s, QString(), true);
        // The map's name carries the tag that used to be cut off.
        visivo::contours::Target t;
        t.kind = visivo::contours::Target::Kind::AddedMap;
        t.id = u"addmap_hcg44"_s;
        t.label = u"addmap_hcg44_with_a_long_file_name (not on screen)"_s;
        visivo::contours::Target other;
        other.kind = visivo::contours::Target::Kind::Slice;
        other.label = u"2D Slice"_s;
        block.setTargets({ other, t }, 1);

        block.resize(kDockWidth, 700);
        block.show();
        QApplication::processEvents();

        // Nothing asks for more width than the dock gives.
        QVERIFY2(block.minimumSizeHint().width() <= kDockWidth,
                 qPrintable(QString::number(block.minimumSizeHint().width())));

        // Every number shows in full: its text is as wide as the field's room,
        // and reads from the start (not scrolled to the end).
        const auto edits = block.panel()->findChildren<QLineEdit *>();
        QVERIFY(!edits.isEmpty());
        for (QLineEdit *edit : edits) {
            // A spin box's own editor is not one of the panel's fields.
            if (!edit->isVisible() || edit->text().isEmpty()
                || qobject_cast<QAbstractSpinBox *>(edit->parentWidget()))
                continue;
            QCOMPARE(edit->cursorPosition(), 0);
            // A list of levels may be longer than its field by nature; a number
            // is one value and has to fit.
            if (edit->validator()) {
                const int need = edit->fontMetrics().horizontalAdvance(edit->text()) + 8;
                QVERIFY2(need <= edit->contentsRect().width(),
                         qPrintable(u"%1 needs %2 of %3"_s.arg(edit->text())
                                            .arg(need)
                                            .arg(edit->contentsRect().width())));
            }
        }

        // The long choice is in the tooltip of the box and of its line.
        auto *combo = block.findChild<QComboBox *>();
        QVERIFY(combo);
        QCOMPARE(combo->itemData(1, Qt::ToolTipRole).toString().replace(u'\n', QString()),
                 t.label);
        QTest::mouseMove(combo, QPoint(5, 5));
        QHelpEvent tip(QEvent::ToolTip, QPoint(5, 5), combo->mapToGlobal(QPoint(5, 5)));
        QApplication::sendEvent(combo, &tip);
        QCOMPARE(combo->toolTip().replace(u'\n', QString()), t.label);
    }
};

QTEST_MAIN(TestReadableFields)
#include "test_readable_fields.moc"
