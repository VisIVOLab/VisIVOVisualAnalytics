// test_pane_toolbar.cpp
// The strip above the pane grid (PaneToolbar), which the cube window and the particle
// window both build from: what it holds and in which order, its size, margins and spacing,
// the pane glyphs, what a click reports, and when the Linked button and the facet chips can
// be used. Both windows get the same widget, so what is checked here is true of both.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "ElidedLabel.h"
#include "PaneToolbar.h"

#include "theme/SegmentedToggle.h"

#include <QAbstractButton>
#include <QAction>
#include <QImage>
#include <QMenu>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

using namespace Qt::StringLiterals;

namespace {

/// The cube's chips, as the cube window adds them.
QList<QToolButton *> addCubeChips(PaneToolbar &bar)
{
    QList<QToolButton *> chips;
    for (const QString &name : { u"camera"_s, u"channel"_s, u"LUT"_s, u"render"_s, u"blend"_s })
        chips << bar.addChip({ name, u"tip"_s, true, {} });
    return chips;
}

QList<QAbstractButton *> segments(const PaneToolbar &bar)
{
    return bar.paneCountToggle()->findChildren<QAbstractButton *>();
}

} // namespace

class TestPaneToolbar : public QObject
{
    Q_OBJECT

private slots:
    void sizeMarginsAndSpacing_areTheCubesStrip()
    {
        PaneToolbar bar;
        QCOMPARE(bar.objectName(), u"paneToolbar"_s);
        QCOMPARE(bar.height(), 30);
        QCOMPARE(bar.minimumHeight(), 30);
        QCOMPARE(bar.maximumHeight(), 30);
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        QVERIFY(lay);
        QCOMPARE(lay->contentsMargins(), QMargins(8, 0, 8, 0));
        QCOMPARE(lay->spacing(), 8);
        QCOMPARE(bar.paneCountToggle()->maximumWidth(), 108);
    }

    void items_toggleWindowWidgetLinkedChipsStretchReadout()
    {
        PaneToolbar bar;
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        // Alone (the particle window with only the render chip adds one chip, no widget):
        // 1/2/4, Linked, stretch.
        QCOMPARE(bar.itemCount(), 3);

        auto *pick = new SegmentedToggle();
        bar.addWindowWidget(pick);
        const QList<QToolButton *> chips = addCubeChips(bar);
        auto *readout = new QLabel(u"x"_s);
        bar.setReadoutWidget(readout);
        // toggle, 3D/2D, Linked, five chips each followed by a 4 px gap, stretch, readout.
        QCOMPARE(bar.itemCount(), 1 + 1 + 1 + 5 * 2 + 1 + 1);

        QCOMPARE(lay->itemAt(0)->widget(), bar.paneCountToggle());
        QCOMPARE(lay->itemAt(1)->widget(), pick);
        QCOMPARE(lay->itemAt(2)->widget(), bar.linkedButton());
        for (int i = 0; i < chips.size(); ++i) {
            QCOMPARE(lay->itemAt(3 + 2 * i)->widget(), chips[i]);
            QVERIFY(lay->itemAt(4 + 2 * i)->spacerItem());          // the 4 px gap
            QCOMPARE(lay->itemAt(4 + 2 * i)->sizeHint().width(), 4);
        }
        QVERIFY(lay->itemAt(13)->spacerItem());                       // the stretch
        QCOMPARE(lay->itemAt(14)->widget(), readout);
        QCOMPARE(readout->parentWidget(), &bar);
    }

    void aWindowWithoutItsOwnWidgetKeepsTheSameOrder()
    {
        PaneToolbar bar;
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        auto *chip = bar.addChip({ u"render"_s, u"tip"_s, true, {} });
        QCOMPARE(lay->itemAt(0)->widget(), bar.paneCountToggle());
        QCOMPARE(lay->itemAt(1)->widget(), bar.linkedButton());
        QCOMPARE(lay->itemAt(2)->widget(), chip);
        QVERIFY(lay->itemAt(3)->spacerItem());
        QVERIFY(lay->itemAt(4)->spacerItem());   // the stretch
        QCOMPARE(bar.itemCount(), 5);
    }

    void anActionButton_followsTheChipsAndIsNotAToggle()
    {
        PaneToolbar bar;
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        int clicks = 0;
        auto *action = bar.addActionButton(u"Compare quantities"_s, u"tip"_s, [&clicks]() { ++clicks; });
        auto *chip = bar.addChip({ u"render"_s, u"tip"_s, true, {} });   // added after: still first
        QCOMPARE(lay->itemAt(1)->widget(), bar.linkedButton());
        QCOMPARE(lay->itemAt(2)->widget(), chip);
        QVERIFY(lay->itemAt(3)->spacerItem());
        QCOMPARE(lay->itemAt(4)->widget(), action);
        QVERIFY(lay->itemAt(5)->spacerItem());
        QVERIFY(lay->itemAt(6)->spacerItem());   // the stretch
        QVERIFY(!action->isCheckable());
        action->click();
        QCOMPARE(clicks, 1);
        // The link rule greys the chips, never the action.
        bar.setLinkAvailable(false, false);
        QVERIFY(!chip->isEnabled());
        QVERIFY(action->isEnabled());
    }

    void paneToggle_hasThreeGlyphSegmentsAndLinkedAnIcon()
    {
        PaneToolbar bar;
        QCOMPARE(bar.paneCountToggle()->count(), 3);
        const QList<QAbstractButton *> seg = segments(bar);
        QCOMPARE(seg.size(), 3);
        for (const QAbstractButton *b : seg) {
            QVERIFY(!b->icon().isNull());
            QVERIFY(b->text().isEmpty());       // glyphs only
            QVERIFY(!b->toolTip().isEmpty());   // a bare glyph says which layout it is
        }
        QCOMPARE(seg[0]->toolTip(), u"One pane"_s);
        QCOMPARE(seg[1]->toolTip(), u"Two panes, side by side: click again to stack them"_s);
        QCOMPARE(seg[2]->toolTip(), u"Four panes"_s);
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 0);   // opens on one pane
        QVERIFY(!bar.linkedButton()->icon().isNull());
        QCOMPARE(bar.linkedButton()->text(), u" Linked"_s);
        QVERIFY(bar.linkedButton()->isCheckable());
    }

    void chips_haveTheirTextTooltipAndInitialState()
    {
        PaneToolbar bar;
        auto *on = bar.addChip({ u"camera"_s, u"Linked: camera"_s, true, {} });
        auto *off = bar.addChip({ u"LUT"_s, u"Linked: LUT"_s, false, {} });
        QCOMPARE(on->text(), u"camera"_s);
        QCOMPARE(on->toolTip(), u"Linked: camera"_s);
        QVERIFY(on->isCheckable());
        QVERIFY(on->isChecked());
        QVERIFY(!off->isChecked());
    }

    void chipEnableRule_needsTargetsAndTheMaster()
    {
        PaneToolbar bar;
        const QList<QToolButton *> chips = addCubeChips(bar);
        chips[1]->setChecked(false);

        bar.setLinkAvailable(false, true);   // nothing to link: even a master left on does not help
        QVERIFY(!bar.linkedButton()->isEnabled());
        for (const QToolButton *c : chips)
            QVERIFY(!c->isEnabled());

        bar.setLinkAvailable(true, false);   // targets, master off: the button works, chips grey
        QVERIFY(bar.linkedButton()->isEnabled());
        for (const QToolButton *c : chips)
            QVERIFY(!c->isEnabled());

        bar.setLinkAvailable(true, true);
        QVERIFY(bar.linkedButton()->isEnabled());
        for (const QToolButton *c : chips)
            QVERIFY(c->isEnabled());
        QVERIFY(!chips[1]->isChecked());   // disabled chips keep their choice
    }

    void chipCallback_runsOnAUserClickNotOnASilentSet()
    {
        PaneToolbar bar;
        QList<bool> seen;
        auto *chip = bar.addChip({ u"render"_s, {}, true, [&seen](bool on) { seen << on; } });
        bar.setLinkAvailable(true, true);
        PaneToolbar::setChipChecked(chip, false);
        QVERIFY(seen.isEmpty());
        QVERIFY(!chip->isChecked());
        chip->click();
        QCOMPARE(seen, (QList<bool>{ true }));
    }

    void toggle_reportsTheChosenCount()
    {
        PaneToolbar bar;
        QSignalSpy spy(&bar, &PaneToolbar::paneCountRequested);
        segments(bar)[2]->click();
        segments(bar)[1]->click();
        segments(bar)[0]->click();
        QCOMPARE(spy.size(), 3);
        QCOMPARE(spy[0][0].toInt(), 4);
        QCOMPARE(spy[1][0].toInt(), 2);
        QCOMPARE(spy[2][0].toInt(), 1);
    }

    void setLayoutState_showsTheLayoutWithoutReportingIt()
    {
        PaneToolbar bar;
        QSignalSpy count(&bar, &PaneToolbar::paneCountRequested);
        bar.setLayoutState(4, false);
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 2);
        bar.setLayoutState(2, true);
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 1);
        QVERIFY(!segments(bar)[1]->icon().isNull());   // the rows glyph
        bar.setLayoutState(3, false);                  // anything but 1 / 2 / 4 reads as 1
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 0);
        QVERIFY(count.isEmpty());
    }

    void twoGlyph_showsTheDirectionAndTheTooltipSaysWhatAClickDoes()
    {
        PaneToolbar bar;
        const auto glyph = [&bar]() { return segments(bar)[1]->icon().pixmap(14, 14).toImage(); };
        bar.setLayoutState(2, false);
        const QImage columns = glyph();
        QCOMPARE(segments(bar)[1]->toolTip(),
                 u"Two panes, side by side: click again to stack them"_s);
        bar.setLayoutState(2, true);
        const QImage rows = glyph();
        QVERIFY(rows != columns);   // two rows, not two columns
        QCOMPARE(segments(bar)[1]->toolTip(),
                 u"Two panes, stacked: click again to put them side by side"_s);
        bar.setLayoutState(2, false);
        QVERIFY(glyph() == columns);
        QVERIFY(!bar.stacked());
    }

    void twoGlyph_followsTheWidthRuleWhileOneOrFourPanesAreShown()
    {
        // #991: a window opened small and then maximised kept the "two rows" glyph,
        // while a click opened two columns.
        PaneToolbar bar;
        bool wide = false;   // the window's rule: narrow -> stacked
        bar.setStackedSource([&wide]() { return !wide; });
        bar.show();   // a hidden widget gets no resize events
        bar.setLayoutState(1, true);
        QVERIFY(bar.stacked());

        wide = true;
        bar.resize(1200, 30);
        QTRY_VERIFY(!bar.stacked());   // re-read after the resize
        QCOMPARE(segments(bar)[1]->toolTip(),
                 u"Two panes, side by side: click again to stack them"_s);
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 0);   // still one pane

        bar.setLayoutState(4, false);
        wide = false;
        bar.resize(600, 30);
        QTRY_VERIFY(bar.stacked());   // the same at four panes

        // At two panes the glyph is the layout on screen, not a guess.
        bar.setLayoutState(2, false);
        wide = false;
        bar.resize(500, 30);
        QTest::qWait(20);
        QVERIFY(!bar.stacked());
    }

    void viewMenuAction_followsTheToolbarAndFlipsLikeTheSecondClick()
    {
        PaneToolbar bar;
        QAction *act = bar.stackPanesAction();
        QVERIFY(act && act->isCheckable());
        QMenu menu;   // a window adds the action to its View menu
        menu.addAction(act);
        QSignalSpy flip(&bar, &PaneToolbar::splitFlipRequested);

        bar.setLayoutState(1, false);
        QVERIFY(!act->isEnabled());   // the switch is about the two-pane split
        bar.setLayoutState(2, false);
        QVERIFY(act->isEnabled());
        QVERIFY(!act->isChecked());
        bar.setLayoutState(2, true);
        QVERIFY(act->isChecked());
        QVERIFY(flip.isEmpty());   // a state set from the window is not a request

        act->trigger();   // the user picks it in the menu: the same request as the click
        QCOMPARE(flip.size(), 1);
        bar.setLayoutState(2, false);   // the window flipped; the action shows it
        QVERIFY(!act->isChecked());
        segments(bar)[1]->click();      // and the toolbar's click reaches the same signal
        QCOMPARE(flip.size(), 2);
    }

    void rememberedDirection_isShownAtOneAndFourPanesToo()
    {
        PaneToolbar bar;
        QAction *act = bar.stackPanesAction();
        bar.setLayoutState(2, true);
        const QImage rows = segments(bar)[1]->icon().pixmap(14, 14).toImage();
        bar.setLayoutState(4, true);   // the window passes its remembered direction
        QVERIFY(segments(bar)[1]->icon().pixmap(14, 14).toImage() == rows);
        QVERIFY(act->isChecked());
        QVERIFY(!act->isEnabled());
        QVERIFY(segments(bar)[1]->toolTip().startsWith(u"Two panes, stacked"_s));
        bar.setLayoutState(1, true);
        QVERIFY(bar.stacked());
        bar.setLayoutState(2, true);   // back to two: still stacked, switch enabled again
        QVERIFY(act->isChecked() && act->isEnabled());
    }

    void aMaximisedPane_readsOneAndTheOneClickKeepsIt()
    {
        PaneToolbar bar;
        QSignalSpy count(&bar, &PaneToolbar::paneCountRequested);
        QSignalSpy flip(&bar, &PaneToolbar::splitFlipRequested);
        bar.setLayoutState(2, true);
        bar.setMaximised(true);
        // One pane is on screen: the toggle reads 1, the remembered direction is kept, and the
        // View-menu switch has nothing to flip (#993).
        QVERIFY(bar.maximised());
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 0);
        QVERIFY(bar.stacked());
        QVERIFY(!bar.stackPanesAction()->isEnabled());
        QVERIFY(count.isEmpty());
        // Clicking the "1" shown asks for a single pane (the window keeps the maximised one).
        segments(bar)[0]->click();
        QCOMPARE(count.size(), 1);
        QCOMPARE(count[0][0].toInt(), 1);
        // 2 or 4 are layouts like any other.
        segments(bar)[1]->click();
        QCOMPARE(count.last()[0].toInt(), 2);
        QVERIFY(flip.isEmpty());
        // The window leaving maximise (it sets its layout) puts the count back.
        bar.setLayoutState(2, true);
        QVERIFY(!bar.maximised());
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 1);
        // A "1" click with nothing maximised reports nothing new.
        bar.setLayoutState(1, false);
        const int before = count.size();
        segments(bar)[0]->click();
        QCOMPARE(count.size(), before);
    }

    void aMaximisedPaneKeepsItsOneWhenTheStripIsResized()
    {
        PaneToolbar bar;
        bool stacked = true;
        bar.setStackedSource([&stacked]() { return stacked; });
        bar.show();
        bar.setLayoutState(2, false);
        bar.setMaximised(false);
        stacked = false;
        bar.resize(900, 30);
        stacked = true;
        bar.resize(700, 30);
        // The width rule may move the remembered direction; the toggle still reads 1.
        QTRY_VERIFY(bar.stacked());
        QVERIFY(bar.maximised());
        QCOMPARE(bar.paneCountToggle()->currentIndex(), 0);
    }

    void secondClickOnTwo_flipsTheSplitOnlyAtTwoPanes()
    {
        PaneToolbar bar;
        QSignalSpy flip(&bar, &PaneToolbar::splitFlipRequested);
        bar.setLayoutState(1, false);
        segments(bar)[1]->click();   // choosing 2: a layout change, not a flip
        QVERIFY(flip.isEmpty());
        bar.setLayoutState(2, false);
        segments(bar)[1]->click();   // clicking the selected "2" again
        QCOMPARE(flip.size(), 1);
        bar.setLayoutState(4, false);
        segments(bar)[1]->click();
        QCOMPARE(flip.size(), 1);
    }

    void imageWindowModeRow_sharesTheToolbarRowAndTheHintGivesWay()
    {
        // The image window's Mode strip and its hint, as vtkWindowImage builds them.
        PaneToolbar bar;
        auto *row = new ShrinkableRow;
        auto *lay = new QHBoxLayout(row);
        lay->setContentsMargins(0, 0, 0, 0);
        auto *label = new QLabel(u"Mode"_s, row);
        auto *modes = new SegmentedToggle(row);
        for (const char *name : { "Pan", "Probe", "Region", "Ruler", "Annotate" })
            modes->addItem(QString::fromLatin1(name));
        auto *shapes = new SegmentedToggle(row);   // shown while Region is armed
        for (const char *name : { "Box", "Circle", "Poly", "Annulus", "Point", "Line", "Path" })
            shapes->addItem(QString::fromLatin1(name));
        auto *hint = new ElidedLabel(row);
        hint->setText(u"drag: colour range · middle-drag: pan · wheel: zoom"_s);
        lay->addWidget(label);
        lay->addWidget(modes);
        lay->addWidget(shapes);
        lay->addWidget(hint, 1);
        bar.addWindowWidget(row);
        bar.linkedButton()->hide();

        // One row: the mode strip is a direct child of the toolbar, right of 1 / 2 / 4.
        QCOMPARE(row->parentWidget(), &bar);
        auto *barLayout = qobject_cast<QHBoxLayout *>(bar.layout());
        QVERIFY(barLayout);
        QCOMPARE(barLayout->indexOf(row), barLayout->indexOf(bar.paneCountToggle()) + 1);

        // The hint wants its whole text but does not hold the row open for it.
        QVERIFY(hint->sizeHint().width() > 100);
        QCOMPARE(hint->minimumSizeHint().width(), 0);
        // Nor do the strips: the toolbar's minimum is the 1 / 2 / 4 toggle and little more.
        QVERIFY(row->sizeHint().width() > 500);
        QVERIFY(bar.minimumSizeHint().width() < 250);
        bar.resize(bar.minimumSizeHint().width(), 30);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        QVERIFY(hint->width() < hint->sizeHint().width());
        QVERIFY(bar.width() >= bar.minimumSizeHint().width());
    }
};

QTEST_MAIN(TestPaneToolbar)
#include "test_pane_toolbar.moc"
