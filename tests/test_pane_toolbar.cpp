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
#include "theme/VisivoTheme.h"

#include <QAbstractButton>
#include <QAction>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QMenu>
#include <QHBoxLayout>
#include <QLabel>
#include <QSignalSpy>
#include <QTest>
#include <QToolButton>

#include <memory>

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

/// Whether the strip's item @p i is @p w, or the slot that folds it.
bool holds(const QHBoxLayout *lay, int i, const QWidget *w)
{
    QWidget *item = lay->itemAt(i)->widget();
    return item && (item == w || item->isAncestorOf(w));
}

/// Pairs of controls drawn over each other.
QStringList overlaps(const QWidget &root)
{
    QList<QWidget *> shown;
    for (QWidget *w : root.findChildren<QWidget *>())
        if (w->isVisible() && (qobject_cast<QAbstractButton *>(w) || qobject_cast<QLabel *>(w)))
            shown << w;
    QStringList out;
    for (int i = 0; i < shown.size(); ++i) {
        const QRect a(shown[i]->mapTo(&root, QPoint()), shown[i]->size());
        for (int j = i + 1; j < shown.size(); ++j) {
            const QRect b(shown[j]->mapTo(&root, QPoint()), shown[j]->size());
            if (a.intersects(b))
                out << u"%1 / %2 at %3 px"_s.arg(shown[i]->property("text").toString(),
                                                shown[j]->property("text").toString())
                               .arg(root.width());
        }
        if (!root.rect().contains(a))
            out << u"%1 cut off at %2 px"_s.arg(shown[i]->property("text").toString())
                           .arg(root.width());
    }
    return out;
}

/// The image window's Mode controls, added to @p bar as vtkWindowImage adds them.
struct ModeControls
{
    QLabel *label;
    SegmentedToggle *modes;
    SegmentedToggle *shapes;
    ElidedLabel *hint;
};
ModeControls addModeControls(PaneToolbar &bar)
{
    ModeControls c{ new QLabel(u"Mode"_s), new SegmentedToggle(), new SegmentedToggle(),
                    new ElidedLabel() };
    for (const char *name : { "Pan", "Probe", "Region", "Ruler", "Annotate" })
        c.modes->addItem(QString::fromLatin1(name));
    for (const char *name : { "Box", "Circle", "Poly", "Annulus", "Point", "Line", "Path" })
        c.shapes->addItem(QString::fromLatin1(name));
    c.hint->setWholeOrNothing(true);
    c.hint->setText(u"drag: colour range · middle-drag: pan · wheel: zoom"_s);
    for (QWidget *w : { static_cast<QWidget *>(c.label), static_cast<QWidget *>(c.modes),
                        static_cast<QWidget *>(c.shapes), static_cast<QWidget *>(c.hint) })
        bar.addWindowWidget(w);
    return c;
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
        QVERIFY(holds(lay, 1, pick));
        QVERIFY(holds(lay, 2, bar.linkedButton()));
        for (int i = 0; i < chips.size(); ++i) {
            QVERIFY(holds(lay, 3 + 2 * i, chips[i]));
            QVERIFY(lay->itemAt(4 + 2 * i)->spacerItem());          // the 4 px gap
            QCOMPARE(lay->itemAt(4 + 2 * i)->sizeHint().width(), 4);
        }
        QVERIFY(lay->itemAt(13)->spacerItem());                       // the stretch
        QVERIFY(holds(lay, 14, readout));
        QVERIFY(bar.isAncestorOf(readout));
    }

    void aWindowWithoutItsOwnWidgetKeepsTheSameOrder()
    {
        PaneToolbar bar;
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        auto *chip = bar.addChip({ u"render"_s, u"tip"_s, true, {} });
        QCOMPARE(lay->itemAt(0)->widget(), bar.paneCountToggle());
        QVERIFY(holds(lay, 1, bar.linkedButton()));
        QVERIFY(holds(lay, 2, chip));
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
        QVERIFY(holds(lay, 1, bar.linkedButton()));
        QVERIFY(holds(lay, 2, chip));
        QVERIFY(lay->itemAt(3)->spacerItem());
        QVERIFY(holds(lay, 4, action));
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

    void imageWindowModeControls_shareTheToolbarRowAndFoldWithoutOverlap()
    {
        PaneToolbar bar;
        const ModeControls c = addModeControls(bar);
        auto *lay = qobject_cast<QHBoxLayout *>(bar.layout());
        // One row: the mode controls follow 1 / 2 / 4.
        QVERIFY(holds(lay, 1, c.label));
        QVERIFY(holds(lay, 2, c.modes));
        bar.linkedButton()->show();
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));

        // Region armed, the widest the row gets (#1061): from a wide strip down to the
        // least it asks for, nothing is drawn over anything else.
        c.modes->setCurrentIndex(2);
        for (int width = 1280; width >= bar.minimumSizeHint().width(); width -= 7) {
            bar.resize(width, 30);
            QTest::qWait(0);
            QCOMPARE(overlaps(bar), QStringList{});
        }
        QVERIFY(bar.minimumSizeHint().width() < 420);

        // The central area of a 1280 px window with both docks: the shapes become a
        // drop-down reading the armed one, the modes stay.
        bar.resize(680, 30);
        QTRY_VERIFY(!c.shapes->isVisible());
        QVERIFY(c.modes->isVisible());
        auto *shapeDrop = c.shapes->parentWidget()->parentWidget()->findChild<QToolButton *>(
                QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(shapeDrop && shapeDrop->isVisible());
        QVERIFY(shapeDrop->text().startsWith(u"Box"_s));
        c.shapes->setCurrentIndex(3);   // chosen from a menu elsewhere: the drop-down follows
        QVERIFY(shapeDrop->text().startsWith(u"Annulus"_s));
        QSignalSpy picked(c.shapes, &SegmentedToggle::currentIndexChanged);
        emit shapeDrop->menu()->aboutToShow();
        shapeDrop->menu()->actions().at(1)->trigger();
        QCOMPARE(picked.size(), 1);
        QCOMPARE(c.shapes->currentIndex(), 1);

        // Disarming Region while folded hides it, and widening brings nothing back.
        c.shapes->setVisible(false);
        QTRY_VERIFY(!shapeDrop->isVisible());
        bar.resize(1280, 30);
        QTest::qWait(20);
        QVERIFY(!c.shapes->isVisible());
        QVERIFY(c.modes->isVisible());
        c.shapes->setVisible(true);
        QTRY_VERIFY(c.shapes->isVisible());
        QCOMPARE(overlaps(bar), QStringList{});
    }

    void chipsFoldIntoTheMoreMenuAndComeBack()
    {
        PaneToolbar bar;
        QList<bool> seen;
        const QList<QToolButton *> chips = addCubeChips(bar);
        auto *last = bar.addChip({ u"extra"_s, u"tip"_s, true, [&seen](bool on) { seen << on; } });
        auto *readout = new QLabel(u"l 104.89  b +68.53  ·  1.37e-02 Jy/beam  ·  ch 1"_s);
        readout->setMinimumWidth(readout->sizeHint().width());
        bar.setReadoutWidget(readout);
        bar.setLinkAvailable(true, true);
        bar.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar));
        for (int width = 1280; width >= bar.minimumSizeHint().width(); width -= 7) {
            bar.resize(width, 30);
            QTest::qWait(0);
            QCOMPARE(overlaps(bar), QStringList{});
        }

        bar.resize(bar.minimumSizeHint().width(), 30);
        QTRY_VERIFY(!last->isVisible());
        QToolButton *more = nullptr;
        for (QToolButton *b : bar.findChildren<QToolButton *>(QString(), Qt::FindDirectChildrenOnly))
            if (b->text() == QString(QChar(0x22EF)))
                more = b;
        QVERIFY(more && more->isVisible());
        emit more->menu()->aboutToShow();
        QStringList entries;
        for (const QAction *a : more->menu()->actions())
            entries << a->text();
        QCOMPARE(entries, (QStringList{ u"Linked"_s, u"camera"_s, u"channel"_s, u"LUT"_s,
                                        u"render"_s, u"blend"_s, u"extra"_s }));
        more->menu()->actions().last()->trigger();
        QCOMPARE(seen, (QList<bool>{ false }));
        QVERIFY(!last->isChecked());

        bar.resize(1280, 30);
        QTRY_VERIFY(last->isVisible());
        QVERIFY(!more->isVisible());
        for (const QToolButton *chip : chips)
            QVERIFY(chip->isVisible());
        QVERIFY(readout->isVisible());
    }

    void commandBar_fitsAMinimumWidthWindowWithoutOverlap()
    {
        // The bar above the image and cube windows (their minimum width is 1280 px).
        VisivoTheme::ViewerToolbarSpec spec;
        spec.filePath = u"/Users/someone/data/a/rather/long/path/to/the/observations/of/2026/"
                        u"WALLABY_J103702-273359_high_resolution_contsub_cube.fits"_s;
        spec.primaryTag = u"CUBE · 1024×1024×1125"_s;
        spec.secondaryTag = u"remote · full-res"_s;
        spec.colourMapToggle = true;
        std::unique_ptr<QWidget> bar(VisivoTheme::makeViewerToolbar(spec));
        QVERIFY2(bar->minimumSizeHint().width() < 900,
                 qPrintable(QString::number(bar->minimumSizeHint().width())));
        bar->show();
        QVERIFY(QTest::qWaitForWindowExposed(bar.get()));
        // Elided labels keep the path within reach.
        auto *pill = bar->findChild<QWidget *>(u"viewerPathPill"_s);
        QVERIFY(pill && pill->actions().size() == 1);
        pill->actions().first()->trigger();
        QCOMPARE(QGuiApplication::clipboard()->text(), spec.filePath);
        for (int width : { 1920, 1260, 900, bar->minimumSizeHint().width() }) {
            bar->resize(width, bar->sizeHint().height());
            QTest::qWait(0);
            QCOMPARE(overlaps(*bar), QStringList{});
        }
    }
};

QTEST_MAIN(TestPaneToolbar)
#include "test_pane_toolbar.moc"
