// test_pane_fields.cpp
// Unit tests for Add Field on a pane that shows another variable of a simulation output (#825):
// PaneFields.h, with the variable rules (PaneVariables.h) and the pane rules (PaneLayoutModel.h)
// it rides on.

#include "TestPaneFields.h"

#include "PaneFields.h"
#include "PaneLayoutModel.h"
#include "PaneVariables.h"

#include <QTest>

#include <memory>
#include <vector>

using namespace Qt::StringLiterals;
namespace pf = visivo::panefields;
namespace vp = visivo::panevars;
using visivo::panes::kSlots;

namespace {

const QString kOwn = u"/d/data.0000.dbl::rho"_s;
const vp::Siblings kRun{ { u"rho"_s, kOwn },
                         { u"prs"_s, u"/d/data.0000.dbl::prs"_s },
                         { u"vx1"_s, u"/d/data.0000.dbl::vx1"_s },
                         { u"vx2"_s, u"/d/data.0000.dbl::vx2"_s } };

vp::SlotNames names(const QStringList &perSlot)
{
    vp::SlotNames out;
    for (int i = 0; i < kSlots && i < perSlot.size(); ++i)
        out[std::size_t(i)] = perSlot[i];
    return out;
}

pf::Lists lists(const QList<QStringList> &perSlot)
{
    pf::Lists out;
    for (int i = 0; i < kSlots && i < perSlot.size(); ++i)
        out[std::size_t(i)] = perSlot[i];
    return out;
}

const std::array<bool, kSlots> kAll{ true, true, true, true };

}   // namespace

void TestPaneFields::target_theActivePaneWhenItShowsAVariable()
{
    // Pane 2 shows prs and is the active one: Add Field goes to it.
    QCOMPARE(pf::targetSlot(1, names({ u""_s, u"prs"_s, u"vx1"_s, u""_s })), 1);
    QCOMPARE(pf::targetSlot(2, names({ u""_s, u"prs"_s, u"vx1"_s, u""_s })), 2);
}

void TestPaneFields::target_theWindowsOwnViewOtherwise()
{
    // The active pane shows the slice or the 3-D view (no variable of the run): the window's own
    // view, as Add Field always did.
    QCOMPARE(pf::targetSlot(0, names({ u""_s, u"prs"_s })), -1);
    QCOMPARE(pf::targetSlot(3, names({ u"vx1"_s, u"prs"_s })), -1);
}

void TestPaneFields::target_noPaneAtAll()
{
    QCOMPARE(pf::targetSlot(-1, names({ u"prs"_s })), -1);
    QCOMPARE(pf::targetSlot(kSlots, names({ u"prs"_s })), -1);
}

void TestPaneFields::normalised_neverThePanesOwnVariableNorTwice()
{
    const QStringList n = pf::normalised({ u"vx1"_s, u"prs"_s, u"vx1"_s, u""_s, u"vx2"_s }, u"prs"_s);
    QCOMPARE(n, (QStringList{ u"vx1"_s, u"vx2"_s }));
}

void TestPaneFields::limit_thePanesVariableCountsTowardsIt()
{
    // At most kMaxFields (3) in one view, the pane's own variable included: two can be added.
    QVERIFY(pf::mayAdd(0));
    QVERIFY(pf::mayAdd(1));
    QVERIFY(!pf::mayAdd(2));
}

void TestPaneFields::offered_notTheOwnFieldNorWhatIsThereAlready()
{
    // Pane on prs with vx1 added: vx2 is left. The window's own field (rho) is its slice and 3-D
    // box, and is not offered to a pane.
    const vp::Siblings o = pf::offered(kRun, kOwn, u"prs"_s, { u"vx1"_s });
    QCOMPARE(o.size(), 1);
    QCOMPARE(o[0].first, u"vx2"_s);
    QCOMPARE(o[0].second, u"/d/data.0000.dbl::vx2"_s);
    // Nothing added yet: the two others.
    QCOMPARE(pf::offered(kRun, kOwn, u"prs"_s, {}).size(), 2);
}

void TestPaneFields::offered_aPlainCubeOffersNone()
{
    QVERIFY(pf::offered({}, u"/d/m33.fits"_s, u"prs"_s, {}).isEmpty());
    QVERIFY(pf::offered({ { u"rho"_s, kOwn } }, kOwn, u"prs"_s, {}).isEmpty());
}

void TestPaneFields::whyNone_saysTheLimitOrTheEmptyList()
{
    QVERIFY(pf::whyNone(0, 2).isEmpty());
    QVERIFY(pf::whyNone(2, 1).contains(u"At most 3"_s));
    QVERIFY(pf::whyNone(1, 0).contains(u"already"_s));
}

void TestPaneFields::needed_onlyVisiblePanesThatShowAVariable()
{
    // Pane 1 shows the slice (no variable): its list draws nothing, and is not read. Pane 4 is
    // not in the layout.
    const pf::Lists l = lists({ { u"vx1"_s }, { u"vx2"_s }, {}, { u"vx1"_s } });
    const auto n = pf::needed(l, names({ u""_s, u"prs"_s, u"prs"_s, u"prs"_s }),
                              { true, true, true, false });
    QCOMPARE(n, (QStringList{ u"vx2"_s }));
}

void TestPaneFields::needed_twoPanesOnOneVariableAreOneRead()
{
    const pf::Lists l = lists({ { u"vx1"_s }, { u"vx1"_s, u"vx2"_s } });
    const auto n = pf::needed(l, names({ u"prs"_s, u"rho2"_s }), kAll);
    QCOMPARE(n, (QStringList{ u"vx1"_s, u"vx2"_s }));
}

void TestPaneFields::needed_fourToOneFreesWhatTheHiddenPanesDrew()
{
    const pf::Lists l = lists({ { u"vx1"_s }, { u"vx2"_s } });
    const auto n = pf::needed(l, names({ u"prs"_s, u"prs"_s }), { true, false, false, false });
    QCOMPARE(n, (QStringList{ u"vx1"_s }));
}

void TestPaneFields::reconcile_aFieldOnlyAPaneDrawsIsReadOnceAndLetGo()
{
    // The panes' variables and the lists' are read together (the window adds them before
    // reconciling): vx1 is drawn in pane 2 only.
    QStringList shown{ u"prs"_s };
    shown << pf::needed(lists({ {}, { u"vx1"_s } }), names({ u""_s, u"prs"_s }), kAll);
    vp::Plan plan = vp::reconcile(shown, {}, {});
    QCOMPARE(plan.toRead, (QStringList{ u"prs"_s, u"vx1"_s }));
    QVERIFY(plan.toFree.isEmpty());
    // Held now; the card is removed: nothing needs vx1 and it is let go.
    shown = { u"prs"_s };
    plan = vp::reconcile(shown, { u"prs"_s, u"vx1"_s }, {});
    QCOMPARE(plan.toFree, (QStringList{ u"vx1"_s }));
    QVERIFY(plan.toRead.isEmpty());
}

void TestPaneFields::reconcile_theCombinedViewKeepsItsOwn()
{
    // vx1 is added to the window's own view too: removing it from the pane frees nothing.
    const vp::Plan plan = vp::reconcile({ u"prs"_s }, { u"prs"_s }, { u"vx1"_s });
    QVERIFY(plan.toFree.isEmpty());
    QVERIFY(plan.toRead.isEmpty());
}

void TestPaneFields::tokens_roundTrip()
{
    const pf::Lists l = lists({ {}, { u"vx1"_s, u"vx2"_s }, { u"prs"_s }, {} });
    const QStringList tokens = pf::layoutTokens(l);
    QCOMPARE(tokens.size(), kSlots);
    QCOMPARE(tokens[0], QString());
    QCOMPARE(pf::decode(tokens[1]), (QStringList{ u"vx1"_s, u"vx2"_s }));
    QCOMPARE(pf::decode(tokens[2]), (QStringList{ u"prs"_s }));
    QVERIFY(pf::decode(tokens[3]).isEmpty());
}

void TestPaneFields::tokens_anAwkwardNameCannotSplitTheToken()
{
    const QStringList awkward{ u"a,b"_s, u"50%"_s, u"%2C"_s };
    QCOMPARE(pf::decode(pf::encode(awkward)), awkward);
}

void TestPaneFields::tokens_aSaveBeforeTheListIsKnownKeepsTheNames()
{
    // A layout restored before the run's list was known still names its fields; a save in that
    // moment must not wipe them.
    const pf::Lists pending = lists({ { u"vx1"_s }, {}, { u"vx2"_s } });
    const QStringList tokens = pf::layoutTokens(lists({ {}, {}, {}, {} }), pending);
    QCOMPARE(pf::decode(tokens[0]), (QStringList{ u"vx1"_s }));
    QCOMPARE(pf::decode(tokens[2]), (QStringList{ u"vx2"_s }));
    // Once the lists exist they are what is saved.
    const QStringList now = pf::layoutTokens(lists({ { u"vx2"_s }, {}, {}, {} }), pending);
    QCOMPARE(pf::decode(now[0]), (QStringList{ u"vx2"_s }));
}

void TestPaneFields::tokens_anotherRunsNamesAreLeftOut()
{
    // "temperature" is not a variable of this run; the window's own field is not offered to a
    // pane either.
    const QStringList r = pf::resolve(pf::encode({ u"vx1"_s, u"temperature"_s, u"rho"_s, u"vx2"_s }),
                                      kRun, kOwn, u"prs"_s);
    QCOMPARE(r, (QStringList{ u"vx1"_s, u"vx2"_s }));
}

void TestPaneFields::tokens_theNextOutputGetsTheSameLists()
{
    // The next output of a series is another file of the same run: the same names, other paths.
    const vp::Siblings next{ { u"rho"_s, u"/d/data.0001.dbl::rho"_s },
                             { u"prs"_s, u"/d/data.0001.dbl::prs"_s },
                             { u"vx1"_s, u"/d/data.0001.dbl::vx1"_s },
                             { u"vx2"_s, u"/d/data.0001.dbl::vx2"_s } };
    const QString token = pf::encode({ u"vx1"_s, u"vx2"_s });
    QCOMPARE(pf::resolve(token, next, u"/d/data.0001.dbl::rho"_s, u"prs"_s),
             (QStringList{ u"vx1"_s, u"vx2"_s }));
}

void TestPaneFields::layout_anotherLayoutReplacesTheListsNotAddsToThem()
{
    // A pane holds vx1 and vx2; the layout applied names vx2 only: vx1 goes. An older layout
    // with no fields (empty list) takes both away.
    const QStringList have{ u"vx1"_s, u"vx2"_s };
    QCOMPARE(pf::unlisted(have, { u"vx2"_s }), (QStringList{ u"vx1"_s }));
    QCOMPARE(pf::unlisted(have, {}), have);
    QVERIFY(pf::unlisted(have, have).isEmpty());
    QVERIFY(pf::unlisted({}, have).isEmpty());
}

void TestPaneFields::layout_keptAndRestoredFieldsTakeTheLayoutsOrder()
{
    // The pane keeps vx1; the layout is [vx2, vx1]: vx2 is made and the pair reads vx2 then vx1
    // (Layered draws in that order, Split shows the first extra).
    QCOMPARE(pf::orderLike({ u"vx1"_s, u"vx2"_s }, { u"vx2"_s, u"vx1"_s }),
             (QStringList{ u"vx2"_s, u"vx1"_s }));
    // A name the layout does not give follows; a name it gives that is not there is skipped.
    QCOMPARE(pf::orderLike({ u"a"_s, u"vx1"_s }, { u"vx2"_s, u"vx1"_s }),
             (QStringList{ u"vx1"_s, u"a"_s }));
    QCOMPARE(pf::orderLike({ u"vx1"_s }, {}), (QStringList{ u"vx1"_s }));
}

void TestPaneFields::tokens_aVariablePickedAsTheBaseLeavesTheList()
{
    // The user picked vx1 from the pane's dropdown while it was in the pane's list: it is the
    // pane's own card now, not a second one. At most two are added.
    const QStringList r = pf::resolve(pf::encode({ u"vx1"_s, u"vx2"_s, u"prs"_s }), kRun, kOwn, u"vx1"_s);
    QCOMPARE(r, (QStringList{ u"vx2"_s, u"prs"_s }));
}

// ── The looks kept in a saved layout (#832) ─────────────────────────────────

namespace {
pf::NamedLook look(const QString &name, const QString &map, int scale, double gamma = 2.0,
                   std::optional<double> opacity = std::nullopt)
{
    pf::NamedLook l;
    l.name = name;
    l.colourMap = map;
    l.scale = scale;
    l.gamma = gamma;
    l.opacity = opacity;
    return l;
}
}   // namespace

void TestPaneFields::looks_roundTripKeepsMapScaleGammaAndOpacity()
{
    // The pane's own variable (tr1, no opacity of its own) and two added fields.
    const QList<pf::NamedLook> looks{ look(u"tr1"_s, u"Inferno"_s, 0),
                                      look(u"prs"_s, u"PureMagenta"_s, 1, 2.0, 0.6),
                                      look(u"vx2"_s, u"PureCyan"_s, 4, 3.5, 1.0) };
    const QList<pf::NamedLook> back = pf::decodeLooks(pf::encodeLooks(looks));
    QCOMPARE(back.size(), 3);
    for (int i = 0; i < 3; ++i) {
        QCOMPARE(back[i].name, looks[i].name);
        QCOMPARE(back[i].colourMap, looks[i].colourMap);
        QCOMPARE(back[i].scale, looks[i].scale);
        QCOMPARE(back[i].gamma, looks[i].gamma);
        QCOMPARE(back[i].opacity.has_value(), looks[i].opacity.has_value());
        if (looks[i].opacity)
            QCOMPARE(*back[i].opacity, *looks[i].opacity);
    }
    QVERIFY(pf::encodeLooks({}).isEmpty());
    QVERIFY(pf::decodeLooks({}).isEmpty());
}

void TestPaneFields::looks_anAwkwardNameOrMapCannotSplitTheToken()
{
    const QList<pf::NamedLook> looks{ look(u"a,b;c%d"_s, u"My;map,2"_s, 2),
                                      look(u"vx2"_s, u"Viridis"_s, 0) };
    const QList<pf::NamedLook> back = pf::decodeLooks(pf::encodeLooks(looks));
    QCOMPARE(back.size(), 2);
    QCOMPARE(back[0].name, looks[0].name);
    QCOMPARE(back[0].colourMap, looks[0].colourMap);
    QCOMPARE(back[1].name, u"vx2"_s);
}

void TestPaneFields::looks_anOlderLayoutHasNoLooksAndStillReads()
{
    // A layout saved before #832 has the field tokens only: the looks token is empty, and the
    // lists decode as they did.
    const QString fieldsToken = u"prs,vx2"_s;
    QCOMPARE(pf::decode(fieldsToken), (QStringList{ u"prs"_s, u"vx2"_s }));
    QVERIFY(pf::decodeLooks(QString()).isEmpty());
    // So no field has a look: the caller keeps the default of its position.
    QVERIFY(!pf::lookFor(pf::decodeLooks(QString()), u"prs"_s));
}

void TestPaneFields::looks_aDamagedTokenKeepsWhatReads()
{
    // Entries with too few parts or no name are left out; an unknown stretch is Linear; a gamma
    // or opacity out of range is clamped; the entry after the bad one is kept.
    const QList<pf::NamedLook> back = pf::decodeLooks(
            u"junk,;Viridis;log;2;,prs;Magma;cubic;99;7,vx1;Gray;sqrt;nan;x"_s);
    QCOMPARE(back.size(), 2);
    QCOMPARE(back[0].name, u"prs"_s);
    QCOMPARE(back[0].scale, 0);
    QCOMPARE(back[0].gamma, 10.0);
    QCOMPARE(*back[0].opacity, 1.0);
    QCOMPARE(back[1].name, u"vx1"_s);
    QCOMPARE(back[1].scale, 2);
    QCOMPARE(back[1].gamma, 2.0);
    QVERIFY(!back[1].opacity);
}

void TestPaneFields::looks_aReorderKeepsEachFieldsOwnMap()
{
    // prs is magenta and vx2 cyan; the user drags vx2 above prs. The looks are by name, so the
    // saved token and the order of the list can disagree on position and still agree on colour.
    const QList<pf::NamedLook> looks{ look(u"prs"_s, u"PureMagenta"_s, 0),
                                      look(u"vx2"_s, u"PureCyan"_s, 1) };
    const QString token = pf::encodeLooks(looks);
    const QStringList order = pf::orderLike({ u"prs"_s, u"vx2"_s }, { u"vx2"_s, u"prs"_s });
    QCOMPARE(order, (QStringList{ u"vx2"_s, u"prs"_s }));
    const QList<pf::NamedLook> back = pf::decodeLooks(token);
    QCOMPARE(pf::lookFor(back, order[0])->colourMap, u"PureCyan"_s);
    QCOMPARE(pf::lookFor(back, order[0])->scale, 1);
    QCOMPARE(pf::lookFor(back, order[1])->colourMap, u"PureMagenta"_s);
    // The token written after the reorder, in the new order, reads back the same by name.
    const QList<pf::NamedLook> reordered{ looks[1], looks[0] };
    const QList<pf::NamedLook> again = pf::decodeLooks(pf::encodeLooks(reordered));
    QCOMPARE(pf::lookFor(again, u"prs"_s)->colourMap, u"PureMagenta"_s);
    QCOMPARE(pf::lookFor(again, u"vx2"_s)->colourMap, u"PureCyan"_s);
    QVERIFY(!pf::lookFor(again, u"vx1"_s));
}

void TestPaneFields::looks_anUnknownMapFallsBackToTheDefault()
{
    const QStringList available{ u"Viridis"_s, u"PureCyan"_s };
    QCOMPARE(pf::knownColourMap(u"Viridis"_s, available, u"PureCyan"_s), u"Viridis"_s);
    QCOMPARE(pf::knownColourMap(u"NoSuchMap"_s, available, u"PureCyan"_s), u"PureCyan"_s);
    QCOMPARE(pf::knownColourMap(QString(), available, u"PureCyan"_s), u"PureCyan"_s);
    // The pane's own variable has no default map here: it keeps the one it has (none), and its
    // stretch comes back from the same entry.
    QVERIFY(pf::knownColourMap(u"NoSuchMap"_s, available, QString()).isEmpty());
    const auto back = pf::decodeLooks(pf::encodeLooks({ look(u"prs"_s, u"NoSuchMap"_s, 4, 3.5) }));
    QCOMPARE(back.value(0).scale, 4);
    QCOMPARE(back.value(0).gamma, 3.5);
}

void TestPaneFields::looks_scaleNamesCoverEveryStretch()
{
    for (int mode = 0; mode < 5; ++mode)
        QCOMPARE(pf::scaleFromName(pf::scaleName(mode)), mode);
    QCOMPARE(pf::scaleFromName(u"LOG"_s), 1);   // read without regard to case
    QCOMPARE(pf::scaleFromName(u"asinh"_s), 0);
}

// ── The window's own view in a saved layout (#837) ──────────────────────────

namespace {
struct Item
{
    QString name;
    QString map;
};

std::vector<std::unique_ptr<Item>> items(const QList<QPair<QString, QString>> &list)
{
    std::vector<std::unique_ptr<Item>> out;
    for (const auto &p : list)
        out.push_back(std::make_unique<Item>(Item{ p.first, p.second }));
    return out;
}

QStringList namesOf(const std::vector<std::unique_ptr<Item>> &v)
{
    QStringList out;
    for (const auto &i : v)
        out << i->name;
    return out;
}
}   // namespace

void TestPaneFields::mainView_looksRoundTripSliceAndFieldsInOrder()
{
    // The slice (its own entry, no opacity of its own) and two added fields, in the order saved.
    const QString token = pf::encodeMainLooks(look(u"ignored"_s, u"Inferno"_s, 1, 2.0, 0.4),
                                              { look(u"vx1"_s, u"PureCyan"_s, 4, 3.5, 0.7),
                                                look(u"prs"_s, u"PureMagenta"_s, 2, 2.0, 1.0) });
    const pf::MainLooks back = pf::decodeMainLooks(token);
    QVERIFY(back.slice);
    QCOMPARE(back.slice->colourMap, u"Inferno"_s);
    QCOMPARE(back.slice->scale, 1);
    QVERIFY(!back.slice->opacity);   // the weight of the window's own variable is not a look
    QCOMPARE(back.fields.size(), 2);
    QCOMPARE(back.fields[0].name, u"vx1"_s);
    QCOMPARE(back.fields[0].scale, 4);
    QCOMPARE(back.fields[0].gamma, 3.5);
    QCOMPARE(*back.fields[0].opacity, 0.7);
    QCOMPARE(back.fields[1].colourMap, u"PureMagenta"_s);
    // The names token carries the order; the same names are the ones the run resolves.
    const QString names = pf::encode({ u"vx1"_s, u"prs"_s });
    QCOMPARE(pf::resolve(names, kRun, kOwn, u"rho"_s), (QStringList{ u"vx1"_s, u"prs"_s }));
}

void TestPaneFields::mainView_aSliceLookAloneSavesNoFields()
{
    // A plain cube, or a run with nothing added: only the slice's colour map and stretch.
    const pf::MainLooks back = pf::decodeMainLooks(
            pf::encodeMainLooks(look({}, u"Magma"_s, 4, 3.0), {}));
    QVERIFY(back.slice);
    QCOMPARE(back.slice->colourMap, u"Magma"_s);
    QCOMPARE(back.slice->scale, 4);
    QCOMPARE(back.slice->gamma, 3.0);
    QVERIFY(back.fields.isEmpty());
}

void TestPaneFields::mainView_anOlderLayoutRestoresWithDefaults()
{
    // A layout saved before #837 has neither key: no slice look, no field, nothing to wait for.
    const pf::MainLooks back = pf::decodeMainLooks(QString());
    QVERIFY(!back.slice);
    QVERIFY(back.fields.isEmpty());
    QVERIFY(pf::decode(QString()).isEmpty());
    // A pane-style token (no slice entry) gives fields and no slice look.
    const pf::MainLooks panes = pf::decodeMainLooks(pf::encodeLooks({ look(u"prs"_s, u"Gray"_s, 0) }));
    QVERIFY(!panes.slice);
    QCOMPARE(panes.fields.size(), 1);
}

void TestPaneFields::mainView_aFieldCannotTakeTheSlicesEntry()
{
    // No field is called like the slice's entry: one that is does not displace the slice's look.
    const pf::MainLooks back = pf::decodeMainLooks(pf::encodeMainLooks(
            look({}, u"Viridis"_s, 0), { look(pf::mainLookName(), u"PureCyan"_s, 1) }));
    QCOMPARE(back.slice->colourMap, u"Viridis"_s);
    QVERIFY(back.fields.isEmpty());
}

void TestPaneFields::mainView_reorderKeepsEachFieldsLook()
{
    auto v = items({ { u"vx1"_s, u"cyan"_s }, { u"prs"_s, u"magenta"_s }, { u"vx2"_s, u"gold"_s } });
    // The card list gives the whole order, the window's own variable (rho) first: it is not an
    // added field, so it is left out.
    const QStringList dragged{ u"rho"_s, u"vx2"_s, u"vx1"_s, u"prs"_s };
    QVERIFY(pf::reorderNamed(v, pf::orderLike(namesOf(v), dragged)));
    QCOMPARE(namesOf(v), (QStringList{ u"vx2"_s, u"vx1"_s, u"prs"_s }));
    // Each kept its own map: the items moved whole.
    QCOMPARE(v[0]->map, u"gold"_s);
    QCOMPARE(v[1]->map, u"cyan"_s);
    QCOMPARE(v[2]->map, u"magenta"_s);
    // The same order again changes nothing (no redraw, no save).
    QVERIFY(!pf::reorderNamed(v, pf::orderLike(namesOf(v), dragged)));
    // The looks token written after the reorder reads back by name, in the new order.
    QList<pf::NamedLook> looks;
    for (const auto &i : v)
        looks << look(i->name, i->map, 0);
    const pf::MainLooks back = pf::decodeMainLooks(pf::encodeMainLooks(look({}, u"Viridis"_s, 0), looks));
    QCOMPARE(back.fields[0].name, u"vx2"_s);
    QCOMPARE(pf::lookFor(back.fields, u"vx1"_s)->colourMap, u"cyan"_s);
}

void TestPaneFields::mainView_aNameTheRunLacksIsLeftOutAndTheLimitHolds()
{
    // Another run's layout: the name the run does not have is left out; the window's own variable
    // is never added to itself; at most kMaxFields - 1 are kept.
    const QString token = pf::encode({ u"gone"_s, u"rho"_s, u"prs"_s, u"vx1"_s, u"vx2"_s });
    const QStringList r = pf::resolve(token, kRun, kOwn, u"rho"_s);
    QVERIFY(!r.contains(u"gone"_s));
    QVERIFY(!r.contains(u"rho"_s));
    QVERIFY(r.size() <= visivo::fields::kMaxFields - 1);
    QCOMPARE(r.first(), u"prs"_s);
}

void TestPaneFields::mainView_aSaveBeforeTheListIsKnownKeepsWhatWasRestored()
{
    // The same rule as the panes': nothing made yet, the pending names are what is saved.
    const pf::Lists none;
    pf::Lists pending;
    pending[0] = { u"vx1"_s, u"prs"_s };
    QCOMPARE(pf::layoutTokens(none, pending)[0], pf::encode({ u"vx1"_s, u"prs"_s }));
}
