// test_particle_layers.cpp
// See TestParticleLayers.h.

#include "TestParticleLayers.h"

#include "app/ParticleLayers.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

using namespace Qt::Literals::StringLiterals;
namespace pl = visivo::particlelayers;

namespace {

const QString kGas = u"/d/snap_148.0.hdf5::gadget-type=0"_s;
const QString kDm = u"/d/snap_148.0.hdf5::gadget-type=1"_s;
const QString kStars = u"/d/snap_148.0.hdf5::gadget-type=4"_s;
const QString kBh = u"/d/snap_148.0.hdf5::gadget-type=5"_s;

pl::LayerSet threeComponents()
{
    pl::LayerSet set;
    set.add(pl::makeLayer(u"Gas"_s, kGas));
    set.add(pl::makeLayer(u"Dark matter"_s, kDm));
    set.add(pl::makeLayer(u"Stars"_s, kStars));
    return set;
}

QJsonArray windowsFor(std::initializer_list<std::pair<double, double>> ranges)
{
    QJsonArray out;
    for (const auto &r : ranges)
        out.append(QJsonObject{ { u"range"_s, QJsonArray{ r.first, r.second } },
                                { u"quantity_range"_s, QJsonValue::Null } });
    return out;
}

QJsonObject layerOf(const pl::LayerSet &set, bool full, int index)
{
    return set.request(u"d"_s, full).value(u"layers"_s).toArray()[index].toObject();
}

} // namespace

void TestParticleLayers::aReferenceNamesItsParticles()
{
    QCOMPARE(pl::sourceOfReference(kGas).gadgetType, 0);
    QCOMPARE(pl::sourceOfReference(kStars).gadgetType, 4);
    QCOMPARE(pl::sourceOfReference(u"/o::ramses-family=dm"_s).family, u"dm"_s);
    QCOMPARE(pl::sourceOfReference(u"/o.000128::tipsy-family=gas"_s).family, u"gas"_s);
    QCOMPARE(pl::sourceOfReference(u"/s.hecuba::hecuba-family=dark"_s).family, u"dark"_s);
    // No such particle type, no reference, a plain file: not a component.
    QVERIFY(!pl::sourceOfReference(u"/d/x.hdf5::gadget-type=9"_s).valid());
    QVERIFY(!pl::sourceOfReference(u"/d/x.hdf5::gadget-type=a"_s).valid());
    QVERIFY(!pl::sourceOfReference(u"/d/cat.csv"_s).valid());
}

void TestParticleLayers::blackHolesStartAsMarkers()
{
    const pl::Layer bh = pl::makeLayer(u"Black holes"_s, kBh);
    QVERIFY(bh.isMarkers());
    QVERIFY(pl::makeLayer(u"Sinks"_s, u"/o::ramses-family=sinks"_s).isMarkers());
    const pl::Layer gas = pl::makeLayer(u"Gas"_s, kGas);
    QVERIFY(!gas.isMarkers());
    // Each particle type starts with a look of its own, so the picture is not one colour.
    const pl::Layer dm = pl::makeLayer(u"DM"_s, kDm);
    const pl::Layer stars = pl::makeLayer(u"Stars"_s, kStars);
    QVERIFY(gas.colormap != dm.colormap);
    QVERIFY(dm.colormap != stars.colormap);
    // The fallback look is a look the backend takes.
    QVERIFY(gas.colormap.isString() && !gas.colormap.toString().isEmpty());
}

void TestParticleLayers::presetsAreParsedAndAppliedAsALook()
{
    const QJsonObject answer{
        { u"presets"_s,
          QJsonArray{
                  QJsonObject{ { u"name"_s, u"gas-temperature"_s },
                               { u"label"_s, u"Gas, coloured by temperature"_s },
                               { u"gadget_type"_s, 0 },
                               { u"layer"_s,
                                 QJsonObject{ { u"colormap"_s, u"RdYlBu_r"_s },
                                              { u"quantity_field"_s, u"temperature"_s },
                                              { u"quantity_log"_s, true },
                                              { u"hue_foot"_s, 0.0 } } } },
                  QJsonObject{ { u"name"_s, u"gas-dust"_s },
                               { u"gadget_type"_s, 0 },
                               { u"layer"_s,
                                 QJsonObject{ { u"composite"_s, u"absorption"_s },
                                              { u"opacity"_s, 1.5 },
                                              { u"filters"_s,
                                                QJsonArray{ QJsonObject{
                                                        { u"field"_s, u"temperature"_s } } } } } } },
                  QJsonObject{ { u"label"_s, u"no name: dropped"_s } } } }
    };
    const QList<pl::Preset> presets = pl::parsePresets(answer);
    QCOMPARE(presets.size(), 2);
    QCOMPARE(presets[0].label, u"Gas, coloured by temperature"_s);
    QCOMPARE(presets[1].label, u"gas-dust"_s);   // no label: its name
    QCOMPARE(pl::presetFor(presets, pl::sourceOfReference(kGas)), 0);
    QCOMPARE(pl::presetFor(presets, pl::sourceOfReference(kDm)), -1);

    pl::Layer gas = pl::makeLayer(u"Gas"_s, kGas, presets[0].layer);
    QCOMPARE(gas.quantityField, u"temperature"_s);
    QVERIFY(gas.quantityLog);
    QCOMPARE(gas.extra.value(u"hue_foot"_s).toDouble(-1.0), 0.0);

    // Another look replaces this one: no quantity, no leftover hue foot, the
    // filters of the dust preset travel as the layer's own.
    gas.applyStyle(presets[1].layer);
    QVERIFY(gas.quantityField.isEmpty());
    QVERIFY(!gas.extra.contains(u"hue_foot"_s));
    QCOMPARE(gas.composite, u"absorption"_s);
    QCOMPARE(gas.opacity, 1.5);
    QVERIFY(gas.toRequest(true).contains(u"filters"_s));
    // A look says which particles only through the layer, never through itself.
    QCOMPARE(gas.source.gadgetType, 0);
    gas.applyStyle(QJsonObject{ { u"gadget_type"_s, 4 }, { u"name"_s, u"x"_s } });
    QCOMPARE(gas.source.gadgetType, 0);
    QCOMPARE(gas.name, u"Gas"_s);
}

void TestParticleLayers::theListAddsRemovesAndMoves()
{
    pl::LayerSet set = threeComponents();
    QCOMPARE(set.layers.size(), 3);
    const quint64 before = set.revision;

    QString why;
    QVERIFY(!set.add(pl::makeLayer(u"Gas again"_s, kGas), &why));
    QVERIFY(why.contains(u"already"_s));
    QCOMPARE(set.revision, before);   // a refusal changes nothing

    QVERIFY(set.move(2, 0));   // the stars behind everything
    QCOMPARE(set.layers[0].name, u"Stars"_s);
    QCOMPARE(set.layers[2].name, u"Dark matter"_s);
    QVERIFY(!set.move(0, 0));
    QVERIFY(!set.move(-1, 1));
    QVERIFY(!set.move(0, 3));
    QVERIFY(set.revision > before);

    QVERIFY(set.remove(1));   // the gas
    QCOMPARE(set.layers.size(), 2);
    QCOMPARE(set.indexOfReference(kGas), -1);
    QCOMPARE(set.indexOfReference(kDm), 1);
    QVERIFY(!set.remove(5));

    // The backend takes sixteen.
    pl::LayerSet full;
    for (int i = 0; i < pl::kMaxLayers; ++i)
        QVERIFY(full.add(pl::makeLayer(u"c"_s, u"/d/x::gadget-type=1#%1"_s.arg(i))));
    QVERIFY(!full.add(pl::makeLayer(u"one more"_s, u"/d/y::gadget-type=1"_s), &why));
    QVERIFY(why.contains(u"at most"_s));
}

void TestParticleLayers::theRequestFollowsTheListOrderAndTheSample()
{
    pl::LayerSet set = threeComponents();
    set.add(pl::makeLayer(u"Black holes"_s, kBh));
    set.layers[1].visible = false;
    set.gamma = 1.2;

    const QJsonObject draft = set.request(u"ds1"_s, false);
    QCOMPARE(draft.value(u"dataset_id"_s).toString(), u"ds1"_s);
    QCOMPARE(draft.value(u"gamma"_s).toDouble(), 1.2);
    QVERIFY(draft.contains(u"max_particles"_s));
    const QJsonArray layers = draft.value(u"layers"_s).toArray();
    QCOMPARE(layers.size(), 4);
    QCOMPARE(layers[0].toObject().value(u"name"_s).toString(), u"Gas"_s);
    QCOMPARE(layers[0].toObject().value(u"gadget_type"_s).toInt(), 0);
    QCOMPARE(layers[2].toObject().value(u"gadget_type"_s).toInt(), 4);
    // A hidden layer is sent, as hidden: the backend keeps its place in the order.
    QVERIFY(!layers[1].toObject().value(u"visible"_s).toBool(true));
    QCOMPARE(layers[3].toObject().value(u"kind"_s).toString(), u"markers"_s);
    // The editor's own fields never reach the request.
    QVERIFY(!layers[0].toObject().contains(u"reference"_s));

    // The whole picture is not sampled.
    QVERIFY(!set.request(u"ds1"_s, true).contains(u"max_particles"_s));

    // A family of a RAMSES output goes as a family.
    pl::LayerSet ramses;
    ramses.add(pl::makeLayer(u"Dark matter"_s, u"/o::ramses-family=dm"_s));
    const QJsonObject l = layerOf(ramses, true, 0);
    QCOMPARE(l.value(u"family"_s).toString(), u"dm"_s);
    QVERIFY(!l.contains(u"gadget_type"_s));
}

void TestParticleLayers::aSampleBudgetIsSharedAndBounded()
{
    pl::LayerSet set;
    QCOMPARE(set.draftBudget(), pl::kDraftMax);   // nothing visible: the ceiling
    set.add(pl::makeLayer(u"Gas"_s, kGas));
    QCOMPARE(set.draftBudget(), pl::kDraftMax);
    set.add(pl::makeLayer(u"DM"_s, kDm));
    QCOMPARE(set.draftBudget(), pl::kDraftTotal / 2);
    set.add(pl::makeLayer(u"Stars"_s, kStars));
    QCOMPARE(set.draftBudget(), pl::kDraftTotal / 3);
    // Markers are few and never sampled: they take no share. A hidden layer none.
    set.add(pl::makeLayer(u"BH"_s, kBh));
    QCOMPARE(set.draftBudget(), pl::kDraftTotal / 3);
    set.layers[0].visible = false;
    QCOMPARE(set.draftBudget(), pl::kDraftTotal / 2);
    // Sixteen visible components still draw something.
    pl::LayerSet many;
    for (int i = 0; i < pl::kMaxLayers; ++i)
        many.add(pl::makeLayer(u"c"_s, u"/d/x::gadget-type=1#%1"_s.arg(i)));
    QVERIFY(many.draftBudget() >= pl::kDraftMin);
    QVERIFY(many.draftBudget() >= 1000);   // the backend's own floor
}

void TestParticleLayers::windowsMeasuredOnASampleAreMeasuredAgainOnTheFullPicture()
{
    pl::LayerSet set = threeComponents();
    const quint64 rev = set.revision;

    // The first frame, a sample, sends no window and takes what it measured.
    QVERIFY(!layerOf(set, false, 0).contains(u"range"_s));
    QVERIFY(set.takeWindows(windowsFor({ { 1.0, 100.0 }, { 2.0, 50.0 }, { 3.0, 30.0 } }), true, rev));
    QVERIFY(set.layers[0].range && set.layers[0].rangeDraft);

    // The next sample frames send it back, so the brightness holds as the view turns...
    QCOMPARE(layerOf(set, false, 0).value(u"range"_s).toArray()[1].toDouble(), 100.0);
    // ...and a sample that measures again does not move it.
    QVERIFY(!set.takeWindows(windowsFor({ { 1.1, 130.0 }, { 2.1, 60.0 }, { 3.1, 40.0 } }), true, rev));
    QCOMPARE(set.layers[0].range->top, 100.0);

    // The whole picture leaves a sample's window out, so the backend measures it...
    QVERIFY(!layerOf(set, true, 0).contains(u"range"_s));
    // A still keeps the windows on screen, so it is as bright as the view it comes from.
    const QJsonObject still = set.stillRequest(u"d"_s).value(u"layers"_s).toArray()[0].toObject();
    QCOMPARE(still.value(u"range"_s).toArray()[1].toDouble(), 100.0);
    QVERIFY(!set.stillRequest(u"d"_s).contains(u"max_particles"_s));
    // ...and its answer replaces the sample's, for good.
    QVERIFY(set.takeWindows(windowsFor({ { 1.0, 90.0 }, { 2.0, 45.0 }, { 3.0, 27.0 } }), false, rev));
    QCOMPARE(set.layers[0].range->top, 90.0);
    QVERIFY(!set.layers[0].rangeDraft);
    QCOMPARE(layerOf(set, true, 0).value(u"range"_s).toArray()[1].toDouble(), 90.0);
    QVERIFY(!set.takeWindows(windowsFor({ { 1.0, 95.0 }, { 2.0, 45.0 }, { 3.0, 27.0 } }), false, rev));

    // Measure again on request.
    set.remeasure();
    QVERIFY(!set.layers[0].range);
    QVERIFY(!layerOf(set, false, 0).contains(u"range"_s));
}

void TestParticleLayers::aStaleFrameDoesNotSetWindows()
{
    pl::LayerSet set = threeComponents();
    const quint64 asked = set.revision;
    set.layers[0].setScale(u"asinh"_s);
    set.touch();   // the request in flight was for another scale
    QVERIFY(!set.takeWindows(windowsFor({ { 1.0, 100.0 }, { 2.0, 50.0 }, { 3.0, 30.0 } }), false, asked));
    QVERIFY(!set.layers[0].range);
    // One entry too few: not this list's answer.
    QVERIFY(!set.takeWindows(windowsFor({ { 1.0, 100.0 } }), false, set.revision));
    // A bad window (top not above bottom, not numbers) is not taken.
    const QJsonArray bad{ QJsonObject{ { u"range"_s, QJsonArray{ 5.0, 5.0 } } },
                          QJsonObject{ { u"range"_s, u"x"_s } }, QJsonObject{} };
    QVERIFY(!set.takeWindows(bad, false, set.revision));
}

void TestParticleLayers::aNewScaleOrQuantityForgetsItsWindow()
{
    pl::LayerSet set = threeComponents();
    set.takeWindows(windowsFor({ { 1.0, 100.0 }, { 2.0, 50.0 }, { 3.0, 30.0 } }), false, set.revision);
    pl::Layer &gas = set.layers[0];
    gas.setScale(u"log"_s);   // unchanged: kept
    QVERIFY(gas.range);
    gas.setScale(u"linear"_s);
    QVERIFY(!gas.range);

    gas.setQuantity(u"temperature"_s, true);
    gas.quantityRange = pl::Window{ 1e4, 1e8 };
    gas.setQuantity(u"temperature"_s, true);   // unchanged
    QVERIFY(gas.quantityRange);
    gas.setQuantity(u"temperature"_s, false);
    QVERIFY(!gas.quantityRange);
    // A window of a quantity that is not drawn is not sent.
    gas.setQuantity(QString(), false);
    gas.quantityRange = pl::Window{ 1.0, 2.0 };
    QVERIFY(!gas.toRequest(true).contains(u"quantity_range"_s));
}

void TestParticleLayers::theSessionKeepsTheLayers()
{
    pl::LayerSet set = threeComponents();
    set.add(pl::makeLayer(u"Black holes"_s, kBh));
    set.gamma = 1.3;
    pl::Layer &gas = set.layers[0];
    gas.applyStyle(QJsonObject{
            { u"colormap"_s,
              QJsonArray{ QJsonArray{ 0.0, 0.0, 0.0, 0.0 }, QJsonArray{ 1.0, 1.0, 0.5, 0.0 } } },
            { u"composite"_s, u"absorption"_s },
            { u"opacity"_s, 2.0 },
            { u"intensity"_s, 0.4 },
            { u"quantity_field"_s, u"temperature"_s },
            { u"quantity_log"_s, true },
            { u"filters"_s,
              QJsonArray{ QJsonObject{ { u"field"_s, u"temperature"_s },
                                       { u"op"_s, u"<"_s },
                                       { u"value"_s, 1.0e5 } } } } });
    gas.range = pl::Window{ 1e-3, 1e3 };
    gas.rangeDraft = false;
    gas.quantityRange = pl::Window{ 1e4, 1e8 };
    gas.quantityDraft = true;   // a sample's window is not a look
    set.layers[1].visible = false;
    set.layers[2].intensity = 3.0;

    // Through the JSON text a settings file holds.
    const QByteArray text = QJsonDocument(set.toSession()).toJson(QJsonDocument::Compact);
    const pl::LayerSet back = pl::LayerSet::fromSession(QJsonDocument::fromJson(text).object());
    QCOMPARE(back.layers.size(), 4);
    QCOMPARE(back.gamma, 1.3);
    for (int i = 0; i < 4; ++i) {
        QCOMPARE(back.layers[i].reference, set.layers[i].reference);
        QCOMPARE(back.layers[i].name, set.layers[i].name);
        QVERIFY(back.layers[i].source == set.layers[i].source);
    }
    const pl::Layer &g = back.layers[0];
    QVERIFY(g.colormap.isArray());
    QCOMPARE(g.composite, u"absorption"_s);
    QCOMPARE(g.opacity, 2.0);
    QCOMPARE(g.intensity, 0.4);
    QCOMPARE(g.quantityField, u"temperature"_s);
    QVERIFY(g.quantityLog);
    QVERIFY(g.extra.contains(u"filters"_s));
    QVERIFY(g.range && g.range->top == 1e3 && !g.rangeDraft);
    QVERIFY(!g.quantityRange);   // measured on a sample: measured again
    QVERIFY(!back.layers[1].visible);
    QCOMPARE(back.layers[2].intensity, 3.0);
    QVERIFY(back.layers[3].isMarkers());
    // What was kept is what is sent.
    QCOMPARE(layerOf(back, true, 0).value(u"opacity"_s).toDouble(), 2.0);
}

void TestParticleLayers::aDamagedSessionIsReadAsFarAsItGoes()
{
    QCOMPARE(pl::LayerSet::fromSession(QJsonObject()).layers.size(), 0);
    const QJsonObject damaged{
        { u"gamma"_s, 99.0 },
        { u"layers"_s,
          QJsonArray{
                  QJsonObject{ { u"name"_s, u"no reference"_s } },
                  QJsonObject{ { u"reference"_s, u"/d/cat.csv"_s } },   // not a component
                  QJsonObject{ { u"reference"_s, kGas },
                               { u"scale"_s, u"cubic"_s },
                               { u"intensity"_s, 1e9 },
                               { u"range"_s, QJsonArray{ 3.0, 1.0 } },
                               { u"kind"_s, u"blob"_s } },
                  QJsonObject{ { u"reference"_s, kGas } },   // the same component twice
                  u"not an object"_s } }
    };
    const pl::LayerSet set = pl::LayerSet::fromSession(damaged);
    QCOMPARE(set.layers.size(), 1);
    QCOMPARE(set.gamma, 10.0);
    const pl::Layer &l = set.layers[0];
    QCOMPARE(l.scale, u"log"_s);
    QCOMPARE(l.kind, u"particles"_s);
    QCOMPARE(l.intensity, 100.0);
    QVERIFY(!l.range);   // top below bottom
}

void TestParticleLayers::componentsAreOfferedForSnapshotsOnly()
{
    QVERIFY(pl::offersComponents({ kGas, kDm, kStars }));
    QVERIFY(!pl::offersComponents({ kGas }));
    QVERIFY(!pl::offersComponents({}));
    QVERIFY(!pl::offersComponents({ u"/d/a.csv"_s, u"/d/b.csv"_s }));
    QCOMPARE(pl::samplingNote(true, 5), u"every particle"_s);
    QVERIFY(pl::samplingNote(false, 400000).contains(u"400000"_s));
}
