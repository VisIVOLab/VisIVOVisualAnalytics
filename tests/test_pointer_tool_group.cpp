// test_pointer_tool_group.cpp
// The QActionGroup behaviour the image and cube windows rely on for their pointer tools
// (#947): arming one unchecks the one before, the armed one toggles off, and
// ToolRowText::releasePanelTool switches off a panel tool only. The windows' own wiring is not
// built here (it needs VTK and a backend); that is checked in the real app. These need real
// QActions, so they run with a GUI application, not in VisIVOTests (QCoreApplication only).

#include "ElidedLabel.h"
#include "ToolRowText.h"
#include "ViewerModeState.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QImage>
#include <QStringList>
#include <QTest>

using namespace Qt::StringLiterals;

class TestPointerToolGroup : public QObject
{
    Q_OBJECT
private slots:
    void armingOnePointerToolReleasesTheOneBefore()
    {
        // Probe, a region shape, the VLKB pick and the rest are one group: arming B leaves
        // only B on, and A's toggled(false) runs first, so its teardown precedes B's setup.
        QObject owner;
        QAction probe(&owner), box(&owner), vlkb(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &probe, &box });
        visivo::addToPointerGroup(group, &vlkb);
        QVERIFY(probe.isCheckable() && box.isCheckable() && vlkb.isCheckable());

        QStringList order;
        QObject::connect(&probe, &QAction::toggled, &owner,
                         [&order](bool on) { order << (on ? u"probe on"_s : u"probe off"_s); });
        QObject::connect(&vlkb, &QAction::toggled, &owner,
                         [&order](bool on) { order << (on ? u"vlkb on"_s : u"vlkb off"_s); });

        probe.setChecked(true);
        vlkb.setChecked(true);
        QVERIFY(!probe.isChecked());
        QVERIFY(vlkb.isChecked());
        QCOMPARE(order, (QStringList{ u"probe on"_s, u"probe off"_s, u"vlkb on"_s }));

        box.setChecked(true);
        QVERIFY(!vlkb.isChecked());
        QVERIFY(box.isChecked());
        QCOMPARE(group->checkedAction(), &box);
    }

    void clickingTheArmedPointerToolLeavesNoneArmed()
    {
        QObject owner;
        QAction ruler(&owner), angle(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &ruler, &angle });
        ruler.trigger();
        QVERIFY(ruler.isChecked());
        ruler.trigger();   // the same button again turns the tool off
        QVERIFY(!ruler.isChecked());
        QVERIFY(!group->checkedAction());
    }

    void theCubeWindowsToolsAreOneGroup()
    {
        // The cube's group (#968): the region shapes, the probe, the PV path, the lasso and the
        // 3-D pick. Whichever is armed, arming any other leaves exactly that one on.
        QObject owner;
        QAction box(&owner), circle(&owner), polygon(&owner), annulus(&owner), polyline(&owner);
        QAction probe(&owner), pv(&owner), lasso(&owner), pick3d(&owner);
        QActionGroup *group = visivo::makePointerGroup(
                &owner, { &box, &circle, &polygon, &annulus, &polyline, &probe, &pv, &lasso,
                          &pick3d });
        QCOMPARE(group->actions().size(), 9);
        const QList<QAction *> all = group->actions();
        for (QAction *first : all)
            for (QAction *second : all) {
                first->setChecked(true);
                second->setChecked(true);
                int on = 0;
                for (const QAction *a : all)
                    on += a->isChecked() ? 1 : 0;
                QCOMPARE(on, 1);
                QVERIFY(second->isChecked());
                second->setChecked(false);
                QVERIFY(!group->checkedAction());
            }
    }

    void aToolSwitchedOffByAnotherSeesItsSuccessor()
    {
        // The lasso suspends (keeps its selection) when a tool took the pointer, and closes
        // when the user switched it off: it tells them apart from its own toggled(false).
        QObject owner;
        QAction lasso(&owner), probe(&owner), pick3d(&owner);
        QActionGroup *group = visivo::makePointerGroup(&owner, { &lasso, &probe, &pick3d });
        QList<bool> displaced;
        QObject::connect(&lasso, &QAction::toggled, &owner, [&](bool on) {
            if (!on)
                displaced << visivo::pointerToolDisplacedBy(group, &lasso);
        });

        lasso.setChecked(true);
        probe.setChecked(true);   // another tool arms: the lasso is displaced
        lasso.setChecked(true);
        lasso.setChecked(false);  // the user turns it off, nothing else is on
        lasso.setChecked(true);
        pick3d.setChecked(true);
        QCOMPARE(displaced, (QList<bool>{ true, false, true }));
        QVERIFY(!visivo::pointerToolDisplacedBy(nullptr, &lasso));
    }

    void aPanelToolIsReleasedOnceItHasRun()
    {
        // A one-shot tool is lit only while its block is open: after the run it goes off.
        QAction power(u"Angular Power Spectrum"_s);
        power.setCheckable(true);
        ToolRowText::markPanelTool(&power);
        power.setChecked(true);
        QVERIFY(ToolRowText::releasePanelTool(&power));
        QVERIFY(!power.isChecked());
        QVERIFY(!ToolRowText::releasePanelTool(&power));   // already off: nothing to do
        QVERIFY(!ToolRowText::releasePanelTool(nullptr));

        // A real setting or mode (no panel-tool mark) is never switched off by this.
        QAction live(u"Live Region Spectrum"_s);
        live.setCheckable(true);
        live.setChecked(true);
        QVERIFY(!ToolRowText::releasePanelTool(&live));
        QVERIFY(live.isChecked());
    }

    void aToolThatHasRunHandsItsBlockBackAndLeavesTheOthersLit()
    {
        // Several tools can be on at once (a contour layer and a moment, say), each with its
        // block on the Inspector's stack. A moment that has run goes off through its own
        // toggled(false), which releases ITS claim and nobody else's (#969).
        QAction moment(u"Compute Moment"_s), contours(u"Show Contours"_s);
        QStringList claims;
        for (QAction *a : { &moment, &contours }) {
            a->setCheckable(true);
            ToolRowText::markPanelTool(a);
        }
        QObject::connect(&moment, &QAction::toggled, [&](bool on) {
            if (on)
                claims << u"Moment Maps"_s;
            else
                claims.removeAll(u"Moment Maps"_s);
        });
        QObject::connect(&contours, &QAction::toggled, [&](bool on) {
            if (on)
                claims << u"Contours"_s;
            else
                claims.removeAll(u"Contours"_s);
        });
        contours.setChecked(true);
        moment.setChecked(true);
        QCOMPARE(claims, (QStringList{ u"Contours"_s, u"Moment Maps"_s }));

        QVERIFY(ToolRowText::releasePanelTool(&moment));   // it has run
        QCOMPARE(claims, (QStringList{ u"Contours"_s }));
        QVERIFY(contours.isChecked());
        QVERIFY(!ToolRowText::releasePanelTool(&moment));   // a second completion is harmless

        // Switched on again, it is lit again until its next run.
        moment.setChecked(true);
        QVERIFY(moment.isChecked());
        QVERIFY(ToolRowText::releasePanelTool(&moment));
    }

    void aHintThatDoesNotFitIsNotPaintedAtAll()
    {
        // The mode strip drops its hint whole rather than cut to "c…" (#947).
        auto paintedPixels = [](int width) {
            ElidedLabel label;
            label.setWholeOrNothing(true);
            label.setText(u"Point: click to place"_s);
            label.setStyleSheet(u"color:black; background:white;"_s);
            label.resize(width, 20);
            const QImage img = label.grab().toImage().convertToFormat(QImage::Format_RGB32);
            int dark = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    if (qGray(img.pixel(x, y)) < 128)
                        ++dark;
            return dark;
        };
        QCOMPARE(paintedPixels(15), 0);
        QVERIFY(paintedPixels(400) > 0);
    }
};

QTEST_MAIN(TestPointerToolGroup)
#include "test_pointer_tool_group.moc"
