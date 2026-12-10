// test_pane_variables.cpp
// Unit tests for the variables of a simulation output as choices of the panes of one cube
// window (#798): PaneVariables.h, with the pane rules (PaneLayoutModel.h) it rides on.

#include "TestPaneVariables.h"

#include "PaneLayoutModel.h"
#include "PaneVariables.h"

#include <QTest>

using namespace Qt::StringLiterals;
namespace vp = visivo::panevars;
using visivo::panes::kSlots;

namespace {

const QString kOwn = u"/d/data.0000.dbl::rho"_s;
const vp::Siblings kRun{ { u"rho"_s, kOwn },
                         { u"prs"_s, u"/d/data.0000.dbl::prs"_s },
                         { u"vx1"_s, u"/d/data.0000.dbl::vx1"_s } };

vp::SlotNames names(const QStringList &perSlot)
{
    vp::SlotNames out;
    for (int i = 0; i < kSlots && i < perSlot.size(); ++i)
        out[i] = perSlot[i];
    return out;
}

}   // namespace

void TestPaneVariables::choices_aPlainCubeOffersNone()
{
    QVERIFY(vp::choices({}, u"/d/m33.fits"_s).isEmpty());
    // A run with one field has nothing to choose between.
    QVERIFY(vp::choices({ { u"rho"_s, kOwn } }, kOwn).isEmpty());
}

void TestPaneVariables::choices_theRunsVariablesBesideTheWindowsOwn()
{
    const vp::Siblings c = vp::choices(kRun, kOwn);
    // The window's own field is its 3-D view and 2-D slice, not a choice of its own.
    QCOMPARE(c.size(), 2);
    QCOMPARE(c[0].first, u"prs"_s);
    QCOMPARE(c[1].first, u"vx1"_s);
}

void TestPaneVariables::shown_eachVariableOnceInSlotOrder()
{
    const std::array<bool, kSlots> all{ true, true, true, true };
    const QStringList s = vp::shown(names({ u"prs"_s, QString(), u"vx1"_s, u"prs"_s }), all);
    QCOMPARE(s, (QStringList{ u"prs"_s, u"vx1"_s }));
}

void TestPaneVariables::shown_hiddenPanesShowNothing()
{
    // Four panes to one: the three that went hide what they showed.
    const auto visible = visivo::panes::visibleSlots(1, false);
    const QStringList s = vp::shown(names({ u"prs"_s, u"vx1"_s, u"prs"_s, u"vx1"_s }), visible);
    QCOMPARE(s, (QStringList{ u"prs"_s }));
}

void TestPaneVariables::shown_aPoppedOutPaneStillShows()
{
    // A pane in a window of its own is still a pane of the layout: its variable is read.
    visivo::panes::GridState grid;
    QVERIFY(grid.detach(1));
    const auto visible = visivo::panes::visibleSlots(2, false);
    QCOMPARE(vp::shown(names({ u"prs"_s, u"vx1"_s }), visible), (QStringList{ u"prs"_s, u"vx1"_s }));
    QVERIFY(grid.isDetached(1));
}

void TestPaneVariables::shown_dockingBackChangesNothing()
{
    visivo::panes::GridState grid;
    QVERIFY(grid.detach(1));
    const auto visible = visivo::panes::visibleSlots(2, false);
    const QStringList out = vp::shown(names({ u"prs"_s, u"vx1"_s }), visible);
    QVERIFY(grid.dock(1));
    QCOMPARE(vp::shown(names({ u"prs"_s, u"vx1"_s }), visible), out);
    // Docking a pane that is not out is harmless.
    QVERIFY(!grid.dock(1));
}

void TestPaneVariables::reconcile_aVariableShownIsReadOnce()
{
    vp::Plan p = vp::reconcile({ u"prs"_s }, {}, {});
    QCOMPARE(p.toRead, (QStringList{ u"prs"_s }));
    QVERIFY(p.toFree.isEmpty());
    // Read already: nothing to read again.
    p = vp::reconcile({ u"prs"_s }, { u"prs"_s }, {});
    QVERIFY(p.toRead.isEmpty());
    QVERIFY(p.toFree.isEmpty());
}

void TestPaneVariables::reconcile_aVariableNoPaneShowsIsLetGo()
{
    const vp::Plan p = vp::reconcile({ u"vx1"_s }, { u"prs"_s, u"vx1"_s }, {});
    QCOMPARE(p.toFree, (QStringList{ u"prs"_s }));
    QVERIFY(p.toRead.isEmpty());
}

void TestPaneVariables::reconcile_theCombinedViewKeepsItsVariables()
{
    // Add Field's variable is the combined view's: a pane showing it reads nothing, and a pane
    // leaving it frees nothing (it is not held for the panes).
    vp::Plan p = vp::reconcile({ u"prs"_s }, {}, { u"prs"_s });
    QVERIFY(p.toRead.isEmpty());
    p = vp::reconcile({}, {}, { u"prs"_s });
    QVERIFY(p.toFree.isEmpty());
}

void TestPaneVariables::reconcile_fourToOneFreesWhatTheHiddenPanesShowed()
{
    const QStringList held{ u"prs"_s, u"vx1"_s };
    const auto four = visivo::panes::visibleSlots(4, false);
    const auto one = visivo::panes::visibleSlots(1, false);
    const vp::SlotNames shownBy = names({ u"prs"_s, u"vx1"_s });
    QVERIFY(vp::reconcile(vp::shown(shownBy, four), held, {}).toFree.isEmpty());
    const vp::Plan p = vp::reconcile(vp::shown(shownBy, one), held, {});
    QCOMPARE(p.toFree, (QStringList{ u"vx1"_s }));
    QVERIFY(p.toRead.isEmpty());
}

void TestPaneVariables::reconcile_twoPanesOnOneVariableKeepItUntilBothLeave()
{
    const auto two = visivo::panes::visibleSlots(2, false);
    const QStringList held{ u"prs"_s };
    // One pane switches to another variable; the other still shows prs.
    vp::Plan p = vp::reconcile(vp::shown(names({ u"prs"_s, u"vx1"_s }), two), held, {});
    QVERIFY(p.toFree.isEmpty());
    QCOMPARE(p.toRead, (QStringList{ u"vx1"_s }));
    // The second leaves too.
    p = vp::reconcile(vp::shown(names({ u"vx1"_s, u"vx1"_s }), two), held, {});
    QCOMPARE(p.toFree, (QStringList{ u"prs"_s }));
}

void TestPaneVariables::looks_followTheVariableByName()
{
    vp::Looks looks;
    QVERIFY(!looks.lookOf(u"prs"_s).has_value());
    vp::Look look;
    look.colourMap = u"Inferno"_s;
    look.scale = 2;
    look.invert = true;
    look.hasRange = true;
    look.lo = 1.0;
    look.hi = 9.0;
    looks.remember(u"prs"_s, look);
    // Another pane, the next output: the same name finds it.
    const auto got = looks.lookOf(u"prs"_s);
    QVERIFY(got.has_value());
    QCOMPARE(got->colourMap, u"Inferno"_s);
    QCOMPARE(got->scale, 2);
    QVERIFY(got->invert);
    QVERIFY(got->hasRange);
    // Another variable has its own.
    QVERIFY(!looks.lookOf(u"vx1"_s).has_value());
    // A nameless variable keeps nothing.
    looks.remember(QString(), look);
    QCOMPARE(looks.size(), 1);
}

void TestPaneVariables::looks_forgetWhenTheVariableIsRemoved()
{
    vp::Looks looks;
    vp::Look look;
    look.colourMap = u"Viridis"_s;
    looks.remember(u"prs"_s, look);
    looks.forget(u"prs"_s);
    QVERIFY(!looks.lookOf(u"prs"_s).has_value());
    QCOMPARE(looks.size(), 0);
}

void TestPaneVariables::looks_aTypedRangeKeepsItsPhysicalValueWhenTheUnitsChange()
{
    vp::Looks looks;
    vp::Look look;
    look.hasRange = true;
    look.lo = 2.0;
    look.hi = 8.0;
    looks.remember(u"prs"_s, look);
    // Code units to physical: every number is 10 times larger.
    looks.rescaleRange(u"prs"_s, 10.0);
    QCOMPARE(looks.lookOf(u"prs"_s)->lo, 20.0);
    QCOMPARE(looks.lookOf(u"prs"_s)->hi, 80.0);
    // A look with no typed range has none to convert.
    looks.remember(u"vx1"_s, vp::Look{});
    looks.rescaleRange(u"vx1"_s, 10.0);
    QVERIFY(!looks.lookOf(u"vx1"_s)->hasRange);
}

void TestPaneVariables::looks_aRangeThatCannotBeConvertedIsDropped()
{
    vp::Looks looks;
    vp::Look look;
    look.hasRange = true;
    look.lo = 1.0;
    look.hi = 2.0;
    looks.remember(u"prs"_s, look);
    looks.rescaleRange(u"prs"_s, 0.0);   // no usable ratio
    QVERIFY(!looks.lookOf(u"prs"_s)->hasRange);
    look.hasRange = true;
    looks.remember(u"prs"_s, look);
    looks.dropRange(u"prs"_s);           // the variable was not read: its units are unknown
    QVERIFY(!looks.lookOf(u"prs"_s)->hasRange);
    // The look's other parts stay.
    look.colourMap = u"Magma"_s;
    looks.remember(u"prs"_s, look);
    looks.dropRange(u"prs"_s);
    QCOMPARE(looks.lookOf(u"prs"_s)->colourMap, u"Magma"_s);
}

void TestPaneVariables::tokens_savedByNameNotByRow()
{
    const QHash<QString, QString> rowToName{ { u"field-2"_s, u"prs"_s }, { u"field-3"_s, u"vx1"_s } };
    // Slot 0 the 3-D view, slot 1 a variable, slot 2 a moment map, slot 3 a variable.
    const QStringList tokens = vp::layoutTokens(
            { QString(), u"field-2"_s, u"moment0"_s, u"field-3"_s }, rowToName);
    QCOMPARE(tokens, (QStringList{ QString(), u"prs"_s, QString(), u"vx1"_s }));
}

void TestPaneVariables::tokens_anotherOutputHasOtherRows()
{
    // The next output of a series, or a restart: other row ids, the same variable names.
    const QHash<QString, QString> nameToRow{ { u"prs"_s, u"field-7"_s }, { u"vx1"_s, u"field-8"_s } };
    QCOMPARE(vp::rowForToken(u"prs"_s, nameToRow), u"field-7"_s);
    // A variable this output does not have: the pane falls back to the fill order.
    QVERIFY(vp::rowForToken(u"T"_s, nameToRow).isEmpty());
    QVERIFY(vp::rowForToken(QString(), nameToRow).isEmpty());
}

void TestPaneVariables::tokens_aPaneStillWaitingForTheListKeepsItsVariable()
{
    // The layout is restored before the run's list is known: the pane waits, and a save in
    // that moment (a layout pass) must write its variable, not "none".
    const QHash<QString, QString> noRows;
    const QStringList tokens = vp::layoutTokens({ QString(), QString() }, noRows,
                                                names({ QString(), u"prs"_s }));
    QCOMPARE(tokens, (QStringList{ QString(), u"prs"_s }));
    // A pane that already shows a variable keeps that one over the pending name.
    const QHash<QString, QString> rows{ { u"field-2"_s, u"vx1"_s } };
    QCOMPARE(vp::layoutTokens({ u"field-2"_s }, rows, names({ u"prs"_s })), (QStringList{ u"vx1"_s }));
}

void TestPaneVariables::tokens_aSlotWithNoProductNamesNoVariable()
{
    // A variable whose Session Data row was removed has no row; the slots that show no product
    // (the 3-D box, the slice, an empty pane) must not be saved as that variable.
    const QHash<QString, QString> rowToName{ { QString(), u"vx2"_s }, { u"field-3"_s, u"vx1"_s } };
    const QStringList tokens = vp::layoutTokens({ QString(), QString(), u"field-3"_s, QString() },
                                                rowToName);
    QCOMPARE(tokens, (QStringList{ QString(), QString(), u"vx1"_s, QString() }));
}

void TestPaneVariables::reconcile_aVariableRemovedWhileOpeningIsReadAgain()
{
    // Add Field's variable taken out while it was still opening: nothing holds it, a pane shows
    // it, so the plan reads it again instead of leaving the pane on "Reading".
    const vp::Plan p = vp::reconcile({ u"prs"_s }, {}, {});
    QCOMPARE(p.toRead, (QStringList{ u"prs"_s }));
    QVERIFY(p.toFree.isEmpty());
}

void TestPaneVariables::tokens_aSavedPlutoLayoutFindsItsVariablesInTheNextOutput()
{
    // The strings of a real saved layout: four panes, the last two on prs and vx2, in a run
    // whose window is on rho. A relaunch restores the names before the run's list is known.
    const QString base = u"/d/test_sims_visivo/data.0064.dbl::pluto-var="_s;
    const vp::Siblings run{ { u"rho"_s, base + u"rho"_s }, { u"prs"_s, base + u"prs"_s },
                            { u"vx1"_s, base + u"vx1"_s }, { u"vx2"_s, base + u"vx2"_s } };
    const QStringList saved{ QString(), QString(), u"prs"_s, u"vx2"_s };
    // The rows of this window, by variable name (a window of another output has other ids).
    QHash<QString, QString> nameToRow;
    int n = 1;
    for (const auto &s : vp::choices(run, base + u"rho"_s))
        nameToRow.insert(s.first, u"field-%1@%2#win1"_s.arg(++n).arg(s.second));
    QCOMPARE(vp::choices(run, base + u"rho"_s).size(), 3);
    for (int i = 0; i < 4; ++i) {
        const QString row = vp::rowForToken(saved[i], nameToRow);
        QCOMPARE(row.isEmpty(), saved[i].isEmpty());
    }
    // Waiting for the list, then saved again: the names are kept.
    QCOMPARE(vp::layoutTokens({ QString(), QString(), QString(), QString() }, {}, names(saved)), saved);
}

void TestPaneVariables::tokens_aSaveBeforeTheRowsExistKeepsTheNames()
{
    // The order that wiped a restored layout: the run's list is known, the Field rows are not
    // made yet, the layout is saved (the slots hold other views by then), and the rows arrive.
    const QStringList waiting{ QString(), QString(), u"prs"_s, u"vx2"_s };
    const vp::SlotNames pending = names(waiting);
    const QHash<QString, QString> noRows;
    // Slots that show the 3-D view, the slice, and whatever the fill order gave the others.
    const QStringList saved = vp::layoutTokens({ QString(), QString(), QString(), QString() }, noRows, pending);
    QCOMPARE(saved, waiting);
    // The rows arrive: every waiting name finds its row.
    const QHash<QString, QString> nameToRow{ { u"prs"_s, u"field-3"_s }, { u"vx2"_s, u"field-5"_s } };
    for (int i = 0; i < 4; ++i)
        QCOMPARE(vp::rowForToken(saved[i], nameToRow).isEmpty(), saved[i].isEmpty());
    // Once resolved (the slot shows the row) the name comes from the row, not from the wait.
    const QHash<QString, QString> rowToName{ { u"field-3"_s, u"prs"_s } };
    QCOMPARE(vp::layoutTokens({ QString(), QString(), u"field-3"_s, QString() }, rowToName, vp::SlotNames{})[2],
             u"prs"_s);
}
