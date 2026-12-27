// test_pane_layout.cpp
// Unit tests for the 1 / 2 / 4 pane layout rules the cube and particle windows share
// (PaneLayoutModel.h) and the particle panes' widget-free state (ParticlePaneState.h).
// The cube window's own pane behaviour was moved onto the same rules, so these are
// also the guard that the layouts it shows did not change.

#include "TestPaneLayout.h"

#include "ParticlePaneState.h"
#include "PaneLayoutModel.h"

#include <QJsonArray>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

using namespace visivo::panes;
using namespace visivo::particlepanes;
using Slots = std::array<bool, kSlots>;

void TestPaneLayout::aMaximisedPaneReadsAsOne()
{
    // The toggle shows the pane on screen while one fills the grid (#993), the layout otherwise.
    for (const int panes : { 1, 2, 4 }) {
        QCOMPARE(shownCount(panes, true), 1);
        QCOMPARE(shownCount(panes, false), panes);
    }
    QCOMPARE(shownCount(3, false), 1);
    // Only the "1" of a maximised pane asks for something the toggle already shows.
    QVERIFY(clickLeavesMaximise(true, 0));
    QVERIFY(!clickLeavesMaximise(true, 1));
    QVERIFY(!clickLeavesMaximise(true, 2));
    QVERIFY(!clickLeavesMaximise(false, 0));
}

void TestPaneLayout::normalisedCount_acceptsOnlyOneTwoFour()
{
    QCOMPARE(normalisedCount(1), 1);
    QCOMPARE(normalisedCount(2), 2);
    QCOMPARE(normalisedCount(4), 4);
    QCOMPARE(normalisedCount(3), 1);
    QCOMPARE(normalisedCount(0), 1);
    QCOMPARE(normalisedCount(-2), 1);
}

void TestPaneLayout::visibleSlots_perLayout()
{
    QCOMPARE(visibleSlots(1, false), (Slots{ true, false, false, false }));
    QCOMPARE(visibleSlots(2, false), (Slots{ true, true, false, false }));
    QCOMPARE(visibleSlots(4, false), (Slots{ true, true, true, true }));
    QCOMPARE(visibleSlots(4, true), (Slots{ true, true, true, true }));
    QCOMPARE(visibleSlots(7, false), (Slots{ true, false, false, false }));
}

void TestPaneLayout::visibleSlots_twoPanesStackedUseTheLeftColumn()
{
    QCOMPARE(visibleSlots(2, true), (Slots{ true, false, true, false }));
}

void TestPaneLayout::columns_leftHoldsSlotsZeroAndTwo()
{
    QVERIFY(inLeftColumn(0));
    QVERIFY(!inLeftColumn(1));
    QVERIFY(inLeftColumn(2));
    QVERIFY(!inLeftColumn(3));
}

void TestPaneLayout::growth_goesOneTwoFour()
{
    QCOMPARE(grownCount(1), 2);
    QCOMPARE(grownCount(2), 4);
    QCOMPARE(grownCount(4), 4);
    QVERIFY(canGrow(1));
    QVERIFY(canGrow(2));
    QVERIFY(!canGrow(4));
}

void TestPaneLayout::linkChips_needTargetsAndTheMaster()
{
    QVERIFY(linkChipsEnabled(true, true));
    QVERIFY(!linkChipsEnabled(true, false));    // Linked off
    QVERIFY(!linkChipsEnabled(false, true));    // nothing to link
    QVERIFY(!linkChipsEnabled(false, false));
}

void TestPaneLayout::newPane_takesTheFirstFreeVisibleSlot()
{
    int count = 0;
    QCOMPARE(slotForNewPane(4, false, Slots{ true, false, true, false }, &count), 1);
    QCOMPARE(count, 4);
    QCOMPARE(slotForNewPane(2, false, Slots{ true, false, false, false }, &count), 1);
    QCOMPARE(count, 2);
}

void TestPaneLayout::newPane_growsWhenEverySlotIsTaken()
{
    int count = 0;
    QCOMPARE(slotForNewPane(1, false, Slots{ true, false, false, false }, &count), 1);
    QCOMPARE(count, 2);   // 1 -> 2: the second pane goes beside the first
    QCOMPARE(slotForNewPane(2, false, Slots{ true, true, false, false }, &count), 2);
    QCOMPARE(count, 4);   // 2 -> 4
}

void TestPaneLayout::newPane_stackedPairGrowsIntoTheRightColumn()
{
    int count = 0;
    // A stacked pair holds slots 0 and 2; the next pane takes slot 1, not a slot that
    // would move either view.
    QCOMPARE(slotForNewPane(2, true, Slots{ true, false, true, false }, &count), 1);
    QCOMPARE(count, 4);
}

void TestPaneLayout::newPane_refusedWhenFull()
{
    int count = 0;
    QCOMPARE(slotForNewPane(4, false, Slots{ true, true, true, true }, &count), -1);
    QCOMPARE(count, 0);   // untouched
}

void TestPaneLayout::computedMap_takesTheSlicePaneInTheDefaultLayout()
{
    constexpr MapPane Shows = MapPane::Shows, Free = MapPane::Free, Map = MapPane::Map,
                      Slice = MapPane::Slice, Other = MapPane::Other;
    Q_UNUSED(Shows) Q_UNUSED(Free) Q_UNUSED(Map) Q_UNUSED(Slice) Q_UNUSED(Other)
    // 3-D + 2-D Slice, the 3-D pane active: the map goes where the channels are.
    QCOMPARE(slotForComputedMap({ Other, Slice, Other, Other }, 0), 1);
}

void TestPaneLayout::computedMap_prefersFreeThenMapThenSlice()
{
    constexpr MapPane Shows = MapPane::Shows, Free = MapPane::Free, Map = MapPane::Map,
                      Slice = MapPane::Slice, Other = MapPane::Other;
    Q_UNUSED(Shows) Q_UNUSED(Free) Q_UNUSED(Map) Q_UNUSED(Slice) Q_UNUSED(Other)
    QCOMPARE(slotForComputedMap({ Slice, Map, Free, Shows }, 0), 3);
    QCOMPARE(slotForComputedMap({ Slice, Map, Free, Other }, 0), 2);
    QCOMPARE(slotForComputedMap({ Slice, Map, Other, Other }, 0), 1);
}

void TestPaneLayout::computedMap_activePaneFirstAmongEquals()
{
    constexpr MapPane Shows = MapPane::Shows, Free = MapPane::Free, Map = MapPane::Map,
                      Slice = MapPane::Slice, Other = MapPane::Other;
    Q_UNUSED(Shows) Q_UNUSED(Free) Q_UNUSED(Map) Q_UNUSED(Slice) Q_UNUSED(Other)
    QCOMPARE(slotForComputedMap({ Map, Other, Map, Other }, 2), 2);
    QCOMPARE(slotForComputedMap({ Slice, Other, Slice, Other }, 2), 2);
    QCOMPARE(slotForComputedMap({ Map, Other, Map, Other }, -1), 0);
    // Free panes are filled in order, as a new pane is.
    QCOMPARE(slotForComputedMap({ Free, Other, Free, Other }, 2), 0);
}

void TestPaneLayout::computedMap_asksForAPaneWhenNoneCanTakeIt()
{
    constexpr MapPane Shows = MapPane::Shows, Free = MapPane::Free, Map = MapPane::Map,
                      Slice = MapPane::Slice, Other = MapPane::Other;
    Q_UNUSED(Shows) Q_UNUSED(Free) Q_UNUSED(Map) Q_UNUSED(Slice) Q_UNUSED(Other)
    // 3-D alone, or 3-D and a spectrum: nothing is replaced, the layout grows.
    QCOMPARE(slotForComputedMap({ Other, Other, Other, Other }, 0), -1);
}

void TestPaneLayout::histogram_readsTheActiveImagePane()
{
    constexpr MapPane Map = MapPane::Map, Slice = MapPane::Slice, Other = MapPane::Other;
    // Moment 0 computed beside the 2D Slice and active: the histogram is of the map (#1105).
    QCOMPARE(imagePaneToRead({ Other, Slice, Map, Other }, 2, 1), 2);
    QCOMPARE(imagePaneToRead({ Other, Slice, Map, Other }, 1, 2), 1);
    // The map took the slice's pane.
    QCOMPARE(imagePaneToRead({ Other, Map, Other, Other }, 1, -1), 1);
    // A 3-D view or a spectrum in front: the image pane worked in last stays.
    QCOMPARE(imagePaneToRead({ Other, Slice, Map, Other }, 0, 2), 2);
    // ...unless it holds no image any more.
    QCOMPARE(imagePaneToRead({ Other, Map, Other, Other }, 0, 2), 1);
    // None worked in yet: the channel before a map.
    QCOMPARE(imagePaneToRead({ Other, Map, Slice, Other }, 0, -1), 2);
    QCOMPARE(imagePaneToRead({ Other, Other, Other, Other }, 0, 1), -1);
}

void TestPaneLayout::sliceRowClick_takesAMapPaneOnly()
{
    constexpr MapPane Free = MapPane::Free, Map = MapPane::Map, Slice = MapPane::Slice,
                      Other = MapPane::Other;
    // The map that replaced the 2D Slice, active: the click brings the channels back (#1106).
    QVERIFY(clickedSliceTakesPane({ Other, Map, Other, Other }, 1));
    QVERIFY(clickedSliceTakesPane({ Other, Free, Other, Other }, 1));
    // The channels on screen already: the click only goes to them.
    QVERIFY(!clickedSliceTakesPane({ Other, Slice, Map, Other }, 2));
    // A 3-D view or a spectrum keeps its pane.
    QVERIFY(!clickedSliceTakesPane({ Other, Map, Other, Other }, 0));
    QVERIFY(!clickedSliceTakesPane({ Other, Map, Other, Other }, -1));
}

void TestPaneLayout::survivor_activePaneMovesToSlotZero()
{
    QCOMPARE(survivorSwapSlot(1, 4, 3), 3);
    QCOMPARE(survivorSwapSlot(1, 2, 1), 1);
    QCOMPARE(survivorSwapSlot(1, 4, 0), -1);   // slot 0 already survives
    QCOMPARE(survivorSwapSlot(2, 4, 3), -1);   // only a shrink to one pane swaps
    QCOMPARE(survivorSwapSlot(1, 1, 0), -1);
}

namespace {
QList<QuantityChoice> gasColumns()
{
    return { { u"builtin:fixed"_s, QString() },
             { u"raw:0"_s, u"x"_s },
             { u"raw:1"_s, u"y"_s },
             { u"raw:2"_s, u"z"_s },
             { u"raw:3"_s, u"vx"_s },
             { u"raw:4"_s, u"mass"_s },
             { u"raw:5"_s, u"Temperature"_s },
             { u"raw:6"_s, u"rho"_s },
             { u"raw:7"_s, u"entropy"_s },
             { u"raw:8"_s, u"id"_s } };
}
const QStringList kNotQuantities{ u"x"_s, u"y"_s, u"z"_s, u"vx"_s, u"vy"_s, u"vz"_s };
} // namespace

void TestPaneLayout::nextQuantity_prefersDensityThenTemperatureThenEntropy()
{
    const auto choices = gasColumns();
    QSet<QString> used;
    int item = nextQuantity(choices, used, kNotQuantities);
    QCOMPARE(choices.at(item).name, u"rho"_s);
    used.insert(choices.at(item).key);
    item = nextQuantity(choices, used, kNotQuantities);
    QCOMPARE(choices.at(item).name, u"Temperature"_s);   // case-insensitive
    used.insert(choices.at(item).key);
    item = nextQuantity(choices, used, kNotQuantities);
    QCOMPARE(choices.at(item).name, u"entropy"_s);
}

void TestPaneLayout::nextQuantity_skipsShownAndCoordinates()
{
    const auto choices = gasColumns();
    const QSet<QString> used{ u"raw:6"_s, u"raw:5"_s, u"raw:7"_s };
    const int item = nextQuantity(choices, used, kNotQuantities);
    // Of what is left only mass is preferred; x, y, z and vx are never offered.
    QCOMPARE(choices.at(item).name, u"mass"_s);
}

void TestPaneLayout::nextQuantity_fallsBackToAnyColumn()
{
    const QList<QuantityChoice> choices{ { u"raw:0"_s, u"x"_s }, { u"raw:1"_s, u"hsml"_s } };
    const int item = nextQuantity(choices, {}, kNotQuantities);
    QCOMPARE(choices.at(item).name, u"hsml"_s);
}

void TestPaneLayout::nextQuantity_noneLeft()
{
    const QList<QuantityChoice> choices{ { u"raw:0"_s, u"x"_s }, { u"raw:1"_s, u"rho"_s } };
    QCOMPARE(nextQuantity(choices, QSet<QString>{ u"raw:1"_s }, kNotQuantities), -1);
    QCOMPARE(nextQuantity({}, {}, kNotQuantities), -1);
}

void TestPaneLayout::comparePreset_findsDensityTemperatureSoundSpeed()
{
    QList<QuantityChoice> choices = gasColumns();
    choices.append({ u"raw:9"_s, u"sound_speed"_s });
    const ComparePreset preset = comparePreset(choices);
    QVERIFY(preset.available());
    QCOMPARE(choices.at(preset.items[0]).name, u"rho"_s);
    QCOMPARE(choices.at(preset.items[1]).name, u"Temperature"_s);   // case-insensitive
    QCOMPARE(choices.at(preset.items[2]).name, u"sound_speed"_s);
    QVERIFY(preset.unavailableReason().isEmpty());
    // "density" and "temp" are the other names a table may use.
    const QList<QuantityChoice> other{ { u"raw:0"_s, u"density"_s },
                                       { u"raw:1"_s, u"temp"_s },
                                       { u"raw:2"_s, u"SOUND_SPEED"_s } };
    QVERIFY(comparePreset(other).available());
    // A built-in colour mode of the same name is not a column.
    const QList<QuantityChoice> builtin{ { u"raw:0"_s, u"rho"_s }, { u"raw:1"_s, u"temperature"_s },
                                         { u"builtin:speed"_s, u"sound_speed"_s } };
    QVERIFY(!comparePreset(builtin).available());
}

void TestPaneLayout::objectMapsPreset_isDensityTemperatureEntropy()
{
    QList<QuantityChoice> choices;
    for (const QuantityChoice &c : gasColumns())
        if (c.name != u"entropy"_s)
            choices.append(c);
    // Without entropy the preset is grey, and says so.
    const ComparePreset noEntropy = comparePreset(choices, PresetKind::ObjectMaps);
    QVERIFY(!noEntropy.available());
    QCOMPARE(noEntropy.missing(), QStringList{ u"entropy"_s });
    QVERIFY(noEntropy.unavailableReason().contains(u"entropy"_s));
    QVERIFY(!noEntropy.unavailableReason().contains(u"sound_speed"_s));
    choices.append({ u"raw:9"_s, u"Entropy"_s });
    const ComparePreset preset = comparePreset(choices, PresetKind::ObjectMaps);
    QVERIFY(preset.available());
    QCOMPARE(choices.at(preset.items[0]).name, u"rho"_s);
    QCOMPARE(choices.at(preset.items[1]).name, u"Temperature"_s);
    QCOMPARE(choices.at(preset.items[2]).name, u"Entropy"_s);
    // The other preset is unchanged: it wants the sound speed, not the entropy.
    QVERIFY(!comparePreset(choices).available());
}

void TestPaneLayout::mapKind_aDensityIsSummedAnythingElseAveraged()
{
    QCOMPARE(mapKindFor(u"rho"_s), MapKind::SurfaceDensity);
    QCOMPARE(mapKindFor(u"Density"_s), MapKind::SurfaceDensity);
    QCOMPARE(mapKindFor(u"temperature"_s), MapKind::WeightedMean);
    QCOMPARE(mapKindFor(u"entropy"_s), MapKind::WeightedMean);
    QCOMPARE(mapKindFor(u"metallicity"_s), MapKind::WeightedMean);
}

void TestPaneLayout::mapSpecs_followThePanesInOrder()
{
    const QJsonArray specs = mapSpecs({ u"rho"_s, u"temperature"_s, u"entropy"_s });
    QCOMPARE(specs.size(), 3);
    QCOMPARE(specs.at(0).toObject().value(u"kind"_s).toString(), u"surface_density"_s);
    QVERIFY(!specs.at(0).toObject().contains(u"field"_s));
    QCOMPARE(specs.at(1).toObject().value(u"kind"_s).toString(), u"weighted_mean"_s);
    QCOMPARE(specs.at(1).toObject().value(u"field"_s).toString(), u"temperature"_s);
    QCOMPARE(specs.at(2).toObject().value(u"field"_s).toString(), u"entropy"_s);
}

void TestPaneLayout::objectMapCamera_centresOnTheTargetWithoutPerspective()
{
    visivo::framing::Camera view;
    view.position = { 10.0, 0.0, 100.0 };
    view.focal = { 10.0, 0.0, 0.0 };
    view.viewUp = { 0.0, 1.0, 0.0 };
    const std::array<double, 3> target{ 2752.19, -6803.44, 2868.28 };
    const visivo::framing::Camera cam = objectMapCamera(view, target, 100.0);
    QVERIFY(cam.parallel);
    QCOMPARE(cam.focal, target);
    // The direction the view looked from and its distance are kept: the target as seen.
    QCOMPARE(cam.position[0], target[0]);
    QCOMPARE(cam.position[1], target[1]);
    QCOMPARE(cam.position[2], target[2] + 100.0);
    // Half the picture: the half-height the frame chose (objectFrame).
    QCOMPARE(cam.parallelScale, 100.0);
    QCOMPARE(cam.viewUp, view.viewUp);
}

void TestPaneLayout::objectMapCamera_keepsWhatAPerspectiveViewShowedWithoutARadius()
{
    visivo::framing::Camera view;
    view.position = { 0.0, 0.0, 200.0 };
    view.focal = { 5.0, 6.0, 7.0 };   // not on the axis: the direction is kept as it is
    view.viewAngle = 90.0;            // tan(45 deg) = 1: the half-height is the distance
    const std::array<double, 3> back{ view.position[0] - view.focal[0],
                                      view.position[1] - view.focal[1],
                                      view.position[2] - view.focal[2] };
    const double distance = std::sqrt(back[0] * back[0] + back[1] * back[1] + back[2] * back[2]);
    const visivo::framing::Camera cam = objectMapCamera(view, std::nullopt, 0.0);
    QVERIFY(cam.parallel);
    QCOMPARE(cam.focal, view.focal);   // no target: where the view already looked
    QVERIFY(std::abs(cam.parallelScale - distance) < 1e-9 * distance);
    for (int i = 0; i < 3; ++i)
        QVERIFY(std::abs(cam.position[i] - view.position[i]) < 1e-9 * distance);
    // A parallel view keeps its own scale.
    view.parallel = true;
    view.parallelScale = 37.0;
    QCOMPARE(objectMapCamera(view, std::nullopt, 0.0).parallelScale, 37.0);
    QCOMPARE(objectMapCamera(view, std::nullopt, std::nan("")).parallelScale, 37.0);
}

void TestPaneLayout::objectMapCamera_keepsThePointOfViewWhenCameraIsDegenerate()
{
    visivo::framing::Camera view;   // position == focal: no direction
    view.position = { 1.0, 1.0, 1.0 };
    view.focal = { 1.0, 1.0, 1.0 };
    const std::array<double, 3> target{ 0.0, 0.0, 0.0 };
    const visivo::framing::Camera cam = objectMapCamera(view, target, 10.0);
    // From the front, a unit away: a camera that looks at the target and is not NaN.
    QCOMPARE(cam.position[2], 1.0);
    QVERIFY(std::isfinite(cam.position[0]) && std::isfinite(cam.parallelScale));
}

void TestPaneLayout::defaultMapDepth_isAsDeepAsTheMapIsWide()
{
    QCOMPARE(defaultMapDepth(125.0), 250.0);
    QCOMPARE(defaultMapDepth(0.0), 0.0);
    QCOMPARE(defaultMapDepth(std::nan("")), 0.0);
}

void TestPaneLayout::objectMapsRequest_setsMapsCameraAndKeepsThePanesSettings()
{
    const QJsonObject base{ { u"dataset_id"_s, u"abc"_s },
                            { u"radius_field"_s, u"hsml"_s },
                            { u"intensity_field"_s, u"mass"_s },
                            { u"mode"_s, u"projected"_s },
                            { u"colour_by"_s, u"colour"_s },
                            { u"tone"_s, QJsonObject{ { u"ev"_s, 1.0 } } },
                            { u"filters"_s, QJsonArray{ QJsonObject{} } } };
    const QJsonObject camera{ { u"parallel"_s, true }, { u"parallel_scale"_s, 100.0 } };
    // A pane with no depth of its own takes the preset's.
    QJsonObject req = objectMapsRequest(base, { u"rho"_s, u"temperature"_s }, camera,
                                        u"snap_148, group 0"_s, 250.0, QSize(1080, 1080));
    QCOMPARE(req.value(u"slab"_s).toDouble(), 250.0);
    QCOMPARE(req.value(u"maps"_s).toArray().size(), 2);
    QCOMPARE(req.value(u"label"_s).toString(), u"snap_148, group 0"_s);
    QCOMPARE(req.value(u"cameras"_s).toArray().size(), 1);
    QCOMPARE(req.value(u"width"_s).toInt(), 1080);
    QCOMPARE(req.value(u"height"_s).toInt(), 1080);
    // What the pane shows is what is mapped: rows, sizes and weights stay.
    QCOMPARE(req.value(u"dataset_id"_s).toString(), u"abc"_s);
    QCOMPARE(req.value(u"radius_field"_s).toString(), u"hsml"_s);
    QCOMPARE(req.value(u"intensity_field"_s).toString(), u"mass"_s);
    QCOMPARE(req.value(u"filters"_s).toArray().size(), 1);
    // The backend colours each map itself, and the 3-D view's tone is not the map's.
    QVERIFY(!req.contains(u"mode"_s));
    QVERIFY(!req.contains(u"colour_by"_s));
    QVERIFY(!req.contains(u"tone"_s));
    // The weight is the mass as it is, whatever the pane's light was set to.
    QJsonObject odd = base;
    odd.insert(u"intensity_log10"_s, true);
    odd.insert(u"intensity_power"_s, 2.0);
    const QJsonObject plain =
            objectMapsRequest(odd, { u"rho"_s }, camera, QString(), 0.0, QSize(64, 64));
    QCOMPARE(plain.value(u"intensity_log10"_s).toBool(), false);
    QCOMPARE(plain.value(u"intensity_power"_s).toDouble(), 1.0);
    // The pane's own depth wins.
    QJsonObject withSlab = base;
    withSlab.insert(u"slab"_s, 40.0);
    QCOMPARE(objectMapsRequest(withSlab, { u"rho"_s }, camera, QString(), 250.0, QSize(64, 64))
                     .value(u"slab"_s).toDouble(), 40.0);
    // No depth anywhere: everything along the line of sight, no slab sent.
    QVERIFY(!objectMapsRequest(base, { u"rho"_s }, camera, QString(), 0.0, QSize(64, 64))
                     .contains(u"slab"_s));
}

void TestPaneLayout::sizeDefaults_useTheSmoothingLengthsAndNameTheNeighbours()
{
    // A table whose component declares its smoothing lengths starts sized by them (#728), as the
    // backend does; any other, even with a column of that name (a catalogue, the stars'), by the
    // neighbours, named in the request so the backend does not pick the lengths instead.
    const QStringList gas{ u"X"_s, u"Y"_s, u"mass"_s, u"hsml"_s, u"hsml_stars"_s };
    QCOMPARE(defaultSizeColumn(gas, u"hsml"_s), 3);
    QCOMPARE(defaultSizeColumn(gas, QString()), -1);              // nothing declared
    QCOMPARE(defaultSizeColumn(gas, u"smoothing_length"_s), -1);  // declared but not a column
    QCOMPARE(defaultSizeColumn({ u"X"_s, u"SmoothingLength"_s }, QString()), -1);
    QCOMPARE(defaultSizeColumn({}, u"hsml"_s), -1);
    QCOMPARE(sizeFields(u"hsml"_s).value(u"radius_field"_s).toString(), u"hsml"_s);
    QVERIFY(!sizeFields(u"hsml"_s).contains(u"size_from"_s));
    QCOMPARE(sizeFields(QString()).value(u"size_from"_s).toString(), u"neighbours"_s);
    QVERIFY(!sizeFields(QString()).contains(u"radius_field"_s));
}

void TestPaneLayout::kernelFields_areSentOnlyForAnSphMapAndSurviveTheSettings()
{
    // The kernel chosen is the request's, for a map sized by smoothing lengths.
    for (const auto &k : visivo::smooth::kSphKernels) {
        const QString id = QString::fromLatin1(k.id);
        QCOMPARE(kernelFields(true, id).value(u"kernel"_s).toString(), id);
        // Saved with the panel's settings, it comes back as it was.
        QJsonObject settings{ { u"kernel"_s, id } };
        QCOMPARE(kernelOfSettings(settings), id);
    }
    QCOMPARE(kernelFields(true, u"wendland_c6"_s).value(u"kernel"_s).toString(),
             u"wendland_c6"_s);
    // Any other size keeps the backend's own choice (the Gaussian): no kernel at all.
    QVERIFY(kernelFields(false, u"wendland_c6"_s).isEmpty());
    // "auto" (the run's kernel, else the cubic spline assumed) is the default, and what a name
    // the backend does not take (a Gaussian, a typo) or settings saved before the choice become.
    QCOMPARE(kernelFields(true, u"auto"_s).value(u"kernel"_s).toString(), u"auto"_s);
    QCOMPARE(kernelFields(true, u"gauss"_s).value(u"kernel"_s).toString(), u"auto"_s);
    QCOMPARE(kernelOfSettings(QJsonObject{}), u"auto"_s);
    QCOMPARE(kernelOfSettings(QJsonObject{ { u"kernel"_s, u"auto"_s } }), u"auto"_s);
    QCOMPARE(kernelOfSettings(QJsonObject{ { u"kernel"_s, u"wendland_c4"_s } }), u"wendland_c4"_s);
    // The Object-maps request is the pane's own: its kernel stays.
    const QJsonObject base = QJsonObject{ { u"dataset_id"_s, u"abc"_s } };
    QJsonObject withKernel = base;
    for (const QString &key : kernelFields(true, u"wendland_c6"_s).keys())
        withKernel.insert(key, kernelFields(true, u"wendland_c6"_s).value(key));
    const QJsonObject req = objectMapsRequest(withKernel, { u"rho"_s }, QJsonObject{ { u"parallel"_s, true } },
                                              QString(), 0.0, QSize(64, 64));
    QCOMPARE(req.value(u"kernel"_s).toString(), u"wendland_c6"_s);
}

void TestPaneLayout::objectMapsRequest_carriesTheWholeComponentAndTheFraming()
{
    // The request is the pane's own: its dataset is the component the backend opened from the
    // snapshot (every row of the gas), not a table the window holds a sample of, and nothing
    // in it limits the rows.
    const QJsonObject base{ { u"dataset_id"_s, u"gas-component"_s },
                            { u"max_particles"_s, 20000 } };
    const QJsonObject camera{ { u"parallel"_s, true } };
    const QJsonObject req = objectMapsRequest(base, { u"rho"_s }, camera, u"snap_148"_s, 0.0,
                                              QSize(64, 64), u"framed on a physical box"_s);
    QCOMPARE(req.value(u"dataset_id"_s).toString(), u"gas-component"_s);
    QVERIFY(!req.contains(u"max_particles"_s));
    QCOMPARE(req.value(u"framing"_s).toString(), u"framed on a physical box"_s);
}

void TestPaneLayout::kpcPerUnit_readsTheComponentsPhysicalLengths()
{
    const QJsonObject gadget{ { u"physical"_s,
                                QJsonObject{ { u"x"_s, QJsonObject{ { u"unit"_s, u"kpc"_s },
                                                                    { u"factor"_s, 1.3888889 } } } } } };
    QCOMPARE(kpcPerUnit(gadget), 1.3888889);
    // A table that states no lengths, or lengths in something else: none.
    QCOMPARE(kpcPerUnit(QJsonObject()), 0.0);
    QCOMPARE(kpcPerUnit(QJsonObject{ { u"physical"_s,
                                       QJsonObject{ { u"x"_s, QJsonObject{ { u"unit"_s, u"Mpc"_s },
                                                                           { u"factor"_s, 1.0 } } } } } }),
             0.0);
}

void TestPaneLayout::objectFrame_usesTheCataloguesRadiusElseAPhysicalBox()
{
    const double kpc = 1.3888889;   // physical kpc per table unit
    // A radius the catalogue states: framed by it with the double-click's margin.
    const ObjectFrame withRadius = objectFrame(400.0, u"rvir"_s, kpc, 1000.0);
    QCOMPARE(withRadius.halfHeight, 400.0 * visivo::framing::kRadiusMargin);
    QVERIFY(qFuzzyCompare(withRadius.boxKpc, 2.0 * 400.0 * visivo::framing::kRadiusMargin * kpc));
    QVERIFY(withRadius.text.contains(u"rvir"_s));
    // No radius: the box asked for, in physical kpc, whatever the table's unit.
    const ObjectFrame box = objectFrame(0.0, QString(), kpc, 600.0);
    QVERIFY(qFuzzyCompare(box.halfHeight, 300.0 / kpc));
    QCOMPARE(box.boxKpc, 600.0);
    QVERIFY(!box.text.isEmpty());
    // A table with no physical lengths cannot say a box in kpc: what the view showed (0).
    const ObjectFrame unknown = objectFrame(0.0, QString(), 0.0, 1000.0);
    QCOMPARE(unknown.halfHeight, 0.0);
    QCOMPARE(unknown.boxKpc, 0.0);
    QVERIFY(!unknown.text.isEmpty());
}

void TestPaneLayout::objectFrame_ofAGroupWithNoRadiusIsAMpcNotTheGroup()
{
    // Group 0 of a zoom-in production snapshot: lengths in comoving kpc/h with h = 0.72 and a = 1, so a
    // table unit is 1.3889 kpc; the legacy FoF group has no radius column and the view it
    // opened on showed the whole group, 62 000 units (86 Mpc) across.
    const double kpc = 1000.0 / 720.0;
    const double whole = 31000.0;   // what the view showed, half-height
    const ObjectFrame frame = objectFrame(0.0, QString(), kpc, kDefaultObjectBoxKpc);
    QVERIFY(frame.halfHeight > 0.0 && frame.halfHeight < whole / 50.0);
    QCOMPARE(frame.boxKpc, 1000.0);
    // The camera that results is centred on the object and 1 Mpc across.
    visivo::framing::Camera view;
    view.parallel = true;
    view.parallelScale = whole;
    const std::array<double, 3> centre{ 2165.72, -6636.95, 2832.66 };
    const visivo::framing::Camera cam = objectMapCamera(view, centre, frame.halfHeight);
    QCOMPARE(cam.focal, centre);
    QVERIFY(qFuzzyCompare(2.0 * cam.parallelScale * kpc, 1000.0));
    // The depth is as deep as the map is wide: 1 Mpc too, not the 86 Mpc of the group.
    QVERIFY(qFuzzyCompare(defaultMapDepth(cam.parallelScale) * kpc, 1000.0));
}

void TestPaneLayout::objectCentre_askedInPhysicalKpcAndReadBack()
{
    const std::array<double, 3> around{ 2752.19, -6803.44, 2868.28 };
    const double kpc = 1000.0 / 720.0;
    const QJsonObject req = objectCentreRequest(u"gas"_s, around, kpc);
    QCOMPARE(req.value(u"dataset_id"_s).toString(), u"gas"_s);
    QCOMPARE(req.value(u"around"_s).toArray().size(), 3);
    QVERIFY(qFuzzyCompare(req.value(u"radius"_s).toDouble() * kpc, kObjectCentreSearchKpc));
    // Nothing to search by without a dataset or a length in kpc.
    QVERIFY(objectCentreRequest(QString(), around, kpc).isEmpty());
    QVERIFY(objectCentreRequest(u"gas"_s, around, 0.0).isEmpty());

    const auto found = objectCentreFrom(QJsonObject{ { u"centre"_s, QJsonArray{ 1.0, 2.0, 3.0 } } });
    QVERIFY(found.has_value());
    QCOMPARE((*found)[2], 3.0);
    QVERIFY(!objectCentreFrom(QJsonObject{ { u"centre"_s, QJsonValue::Null },
                                           { u"reason"_s, u"no potential"_s } }).has_value());
    QVERIFY(!objectCentreFrom(QJsonObject{ { u"centre"_s, QJsonArray{ 1.0, 2.0 } } }).has_value());
}

void TestPaneLayout::mapsFileBase_doesNotDoubleThePngSuffix()
{
    // The dialog's name as typed, and as some platforms return it with the suffix added again.
    QCOMPARE(mapsFileBase(u"/data/out/object_maps.png"_s), u"/data/out/object_maps"_s);
    QCOMPARE(mapsFileBase(u"/data/out/object_maps.png.png"_s), u"/data/out/object_maps"_s);
    QCOMPARE(mapsFileBase(u"/data/out/object_maps.PNG"_s), u"/data/out/object_maps"_s);
    QCOMPARE(mapsFileBase(u"/data/out/object_maps"_s), u"/data/out/object_maps"_s);
    QCOMPARE(mapsFileBase(u"/data/out/group.0.png"_s), u"/data/out/group.0"_s);
    QCOMPARE(mapsFileBase(u"/data/out/.png"_s), u"/data/out/object_maps"_s);
}

void TestPaneLayout::comparePreset_greyWhenAnyOfTheThreeIsMissing()
{
    // gasColumns() has density and temperature but no sound_speed (an older backend).
    const ComparePreset noSound = comparePreset(gasColumns());
    QVERIFY(!noSound.available());
    QCOMPARE(noSound.missing(), QStringList{ u"sound_speed"_s });
    QVERIFY(noSound.unavailableReason().contains(u"sound_speed"_s));
    const ComparePreset none = comparePreset({ { u"raw:0"_s, u"x"_s } });
    QVERIFY(!none.available());
    QCOMPARE(none.missing(), (QStringList{ u"density"_s, u"temperature"_s, u"sound_speed"_s }));
    QVERIFY(!comparePreset({}).available());
}

void TestPaneLayout::comparePreset_needsRoomForTheMissingPanes()
{
    // One pane: two more fit (1 -> 2 -> 4). Nothing to add when three are open.
    QVERIFY(canAddPanes(1, false, Slots{ true, false, false, false }, 2));
    QVERIFY(canAddPanes(4, false, Slots{ true, true, true, false }, 0));
    // Two panes: one more fits.
    QVERIFY(canAddPanes(2, false, Slots{ true, true, false, false }, 1));
    // Four panes with a free slot: one more fits, two do not.
    QVERIFY(canAddPanes(4, false, Slots{ true, true, true, false }, 1));
    QVERIFY(!canAddPanes(4, false, Slots{ true, true, true, false }, 2));
    // A full grid takes none.
    QVERIFY(!canAddPanes(4, false, Slots{ true, true, true, true }, 1));
}

void TestPaneLayout::session_roundTrips()
{
    PaneSession s;
    s.count = 4;
    s.active = 2;
    s.panes = { { u"rho"_s, true }, { u"temperature"_s, true }, { u"entropy"_s, false }, { {}, true } };
    QCOMPARE(fromJson(toJson(s)), s);
}

void TestPaneLayout::session_toleratesGarbage()
{
    const PaneSession empty = fromJson({});
    QCOMPARE(empty.count, 1);
    QCOMPARE(empty.active, 0);
    QVERIFY(empty.panes.isEmpty());

    const PaneSession odd = fromJson({ { u"count"_s, 3 }, { u"active"_s, 9 },
                                       { u"panes"_s, QJsonArray{ 5, QJsonObject{ { u"quantity"_s, u"rho"_s } } } } });
    QCOMPARE(odd.count, 1);                  // not a layout: one pane shown, the rest kept
    QCOMPARE(odd.panes.size(), 2);
    QCOMPARE(odd.panes[1].quantity, u"rho"_s);
    QVERIFY(odd.panes[1].linked);            // linked unless said otherwise
    QVERIFY(odd.active >= 0 && odd.active < odd.panes.size());
}

void TestPaneLayout::session_countCoversThePaneList()
{
    QJsonArray many;
    for (int i = 0; i < 9; ++i)
        many.append(QJsonObject{ { u"quantity"_s, QString::number(i) } });
    // Four quantities kept in a one-pane layout: the list is capped at the grid's slots,
    // the layout stays as saved (the other panes wait in hidden slots).
    const PaneSession s = fromJson({ { u"count"_s, 1 }, { u"panes"_s, many } });
    QCOMPARE(s.count, 1);
    QCOMPARE(s.panes.size(), 4);
    const QJsonArray four{ QJsonObject{}, QJsonObject{}, QJsonObject{}, QJsonObject{} };
    const PaneSession two = fromJson({ { u"count"_s, 2 }, { u"panes"_s, four } });
    QCOMPARE(two.count, 2);
    QCOMPARE(two.panes.size(), 4);
}

void TestPaneLayout::stackedForWidth_followsTheWindowUntilTheGridIsLaidOut()
{
    // A grid not laid out yet (width 0): the window decides, so a reopened wide window
    // shows a pair side by side whatever orientation it was saved in.
    QVERIFY(!stackedForWidth(0, 3000));
    QVERIFY(stackedForWidth(0, 800));
    // Once laid out, the grid's own width decides.
    QVERIFY(stackedForWidth(700, 3000));
    QVERIFY(!stackedForWidth(1600, 800));
}

void TestPaneLayout::layoutSlots_visiblePanesStay()
{
    const Slots taken{ true, true, false, false };
    const std::array<int, kSlots> to = slotsForLayout(taken, visibleSlots(2, false));
    QCOMPARE(to, (std::array<int, kSlots>{ 0, 1, 2, 3 }));
}

void TestPaneLayout::layoutSlots_fourToTwoSideBySideKeepsPaneBesideTheFirst()
{
    // Four panes shrunk to two side by side show slots {0, 1}; the second pane sat in slot 2.
    const Slots taken{ true, false, true, false };
    const std::array<int, kSlots> to = slotsForLayout(taken, visibleSlots(2, false));
    QCOMPARE(to[0], 0);
    QCOMPARE(to[2], 1);
}

void TestPaneLayout::layoutSlots_stackedPairWidenedMovesTheLowerPane()
{
    // A stacked pair (slots 0 and 2) in a window that was widened: side by side shows {0, 1}.
    const Slots taken{ true, false, true, false };
    QCOMPARE(slotsForLayout(taken, visibleSlots(2, true))[2], 2);    // stacked: stays
    QCOMPARE(slotsForLayout(taken, visibleSlots(2, false))[2], 1);   // wide: moves up
    // And the other way: a side by side pair in a narrowed window.
    const Slots wide{ true, true, false, false };
    QCOMPARE(slotsForLayout(wide, visibleSlots(2, true))[1], 2);
}

void TestPaneLayout::layoutSlots_morePanesThanRoomStayHidden()
{
    // Three panes in a two-pane layout: the third has no free visible slot and stays put.
    const Slots taken{ true, true, true, false };
    const std::array<int, kSlots> to = slotsForLayout(taken, visibleSlots(2, false));
    QCOMPARE(to[0], 0);
    QCOMPARE(to[1], 1);
    QCOMPARE(to[2], 2);
    // Panes in hidden slots fill the free visible ones in slot order, never two in one.
    const Slots many{ false, true, true, true };
    const std::array<int, kSlots> m = slotsForLayout(many, visibleSlots(2, false));
    QCOMPARE(m[1], 1);
    QCOMPARE(m[2], 0);
    QCOMPARE(m[3], 3);
}

void TestPaneLayout::session_hostGoesFirstWhateverItsSlot()
{
    // The host's window sat in slot 2 (the layout moved it); the session lists it first.
    std::array<PaneSlotState, kSlots> cells;
    cells[0] = { true, u"temperature"_s, true };
    cells[1] = { true, u"entropy"_s, false };
    cells[2] = { true, u"rho"_s, true };
    const PaneSession s = makeSession(4, 0, 2, cells);
    QCOMPARE(s.count, 4);
    QCOMPARE(s.panes.size(), 3);
    QCOMPARE(s.panes[0].quantity, u"rho"_s);
    QCOMPARE(s.panes[1].quantity, u"temperature"_s);
    QCOMPARE(s.panes[2].quantity, u"entropy"_s);
    QVERIFY(!s.panes[2].linked);
    // It reads back as the same session.
    QCOMPARE(fromJson(toJson(s)), s);
}

void TestPaneLayout::session_activeFollowsItsPaneInTheNewOrder()
{
    std::array<PaneSlotState, kSlots> cells;
    cells[0] = { true, u"temperature"_s, true };
    cells[2] = { true, u"rho"_s, true };
    QCOMPARE(makeSession(2, 2, 2, cells).active, 0);   // the host is active: first
    QCOMPARE(makeSession(2, 0, 2, cells).active, 1);   // the other pane: second
}

void TestPaneLayout::session_noHostSlotKeepsSlotOrder()
{
    std::array<PaneSlotState, kSlots> cells;
    cells[1] = { true, u"b"_s, true };
    cells[3] = { true, u"d"_s, true };
    const PaneSession s = makeSession(4, 3, -1, cells);
    QCOMPARE(s.panes.size(), 2);
    QCOMPARE(s.panes[0].quantity, u"b"_s);
    QCOMPARE(s.active, 1);
}

void TestPaneLayout::session_keepsEachPanesSlotAndTheLayout()
{
    // Four quantities in slots 0-3 (LogMass is the host's), a stacked two-pane layout that
    // shows slots 0 and 2, and the pane in slot 2 active.
    std::array<PaneSlotState, kSlots> cells;
    cells[0] = { true, u"LogMass"_s, true };
    cells[1] = { true, u"LogT"_s, true };
    cells[2] = { true, u"LogD"_s, true };
    cells[3] = { true, u"vx"_s, true };
    const PaneSession s = makeSession(2, 2, 0, cells, true);
    QCOMPARE(s.count, 2);
    QVERIFY(s.stacked);
    QCOMPARE(s.panes.size(), 4);
    QCOMPARE(s.panes[2].quantity, u"LogD"_s);
    QCOMPARE(s.panes[2].slot, 2);
    QCOMPARE(s.active, 2);
    const PaneSession back = fromJson(toJson(s));
    QCOMPARE(back, s);
    QCOMPARE(back.panes[1].slot, 1);
    QVERIFY(back.stacked);
    // The host sat in slot 2: it is listed first and says so.
    const PaneSession moved = makeSession(4, 3, 2, cells);
    QCOMPARE(moved.panes[0].quantity, u"LogD"_s);
    QCOMPARE(moved.panes[0].slot, 2);
    QCOMPARE(moved.active, 3);     // slot 3 is the last pane in that order
    QVERIFY(!moved.stacked);
    // Only a two-pane layout is stacked.
    QVERIFY(!makeSession(4, 0, 0, cells, true).stacked);
    QVERIFY(!fromJson({ { u"count"_s, 4 }, { u"stacked"_s, true } }).stacked);
}

void TestPaneLayout::session_withoutSlotsReadsAsNotKept()
{
    // What an earlier build saved: quantity and link only, no slot, no orientation.
    const PaneSession old = fromJson(
            { { u"version"_s, 1 }, { u"count"_s, 2 }, { u"active"_s, 1 },
              { u"panes"_s, QJsonArray{ QJsonObject{ { u"quantity"_s, u"rho"_s } },
                                         QJsonObject{ { u"quantity"_s, u"u"_s },
                                                      { u"slot"_s, 9 } } } } });
    QCOMPARE(old.panes.size(), 2);
    QCOMPARE(old.panes[0].slot, -1);
    QCOMPARE(old.panes[1].slot, -1);     // out of range reads as not kept
    QVERIFY(!old.stacked);
    QCOMPARE(old.active, 1);
}

void TestPaneLayout::restoredSlots_putEachPaneBack()
{
    std::array<PaneSlotState, kSlots> cells;
    cells[0] = { true, u"LogMass"_s, true };
    cells[1] = { true, u"LogT"_s, true };
    cells[2] = { true, u"LogD"_s, true };
    cells[3] = { true, u"vx"_s, true };
    // Saved stacked, restored in a window that is stacked too: slots as they were.
    const PaneSession s = makeSession(2, 2, 0, cells, true);
    QCOMPARE(restoredSlots(s, 4, true), (QList<int>{ 0, 1, 2, 3 }));
    // Fewer panes made than were saved: the first ones, still unique.
    QCOMPARE(restoredSlots(s, 2, true), (QList<int>{ 0, 1 }));
    // A session whose host sat in slot 2.
    const PaneSession moved = makeSession(4, 3, 2, cells);
    QCOMPARE(restoredSlots(moved, 4, false), (QList<int>{ 2, 0, 1, 3 }));
}

void TestPaneLayout::restoredSlots_followTheOrientationOfNow()
{
    std::array<PaneSlotState, kSlots> cells;
    cells[0] = { true, u"LogMass"_s, true };
    cells[1] = { true, u"LogT"_s, true };
    cells[2] = { true, u"LogD"_s, true };
    cells[3] = { true, u"vx"_s, true };
    // Saved stacked (slots 0 and 2 shown), restored side by side (0 and 1 shown): the shown
    // pair stays the shown pair and the hidden ones stay hidden.
    const PaneSession stacked = makeSession(2, 2, 0, cells, true);
    const QList<int> to = restoredSlots(stacked, 4, false);
    QCOMPARE(to, (QList<int>{ 0, 2, 1, 3 }));
    QVERIFY(visibleSlots(2, false)[to[0]]);
    QVERIFY(visibleSlots(2, false)[to[2]]);      // LogD, the active pane
    QVERIFY(!visibleSlots(2, false)[to[1]]);
    QVERIFY(!visibleSlots(2, false)[to[3]]);
    // And the other way round.
    const PaneSession wide = makeSession(2, 1, 0, cells, false);
    const QList<int> back = restoredSlots(wide, 4, true);
    QCOMPARE(back, (QList<int>{ 0, 2, 1, 3 }));
    QVERIFY(visibleSlots(2, true)[back[1]]);     // the second pane
    // Four panes (or one) have no orientation: nothing moves.
    QCOMPARE(restoredSlots(makeSession(4, 0, 0, cells, false), 4, true),
             (QList<int>{ 0, 1, 2, 3 }));
}

void TestPaneLayout::restoredSlots_unusableSessionKeepsCreationOrder()
{
    PaneSession s;
    s.count = 2;
    s.panes = { { u"a"_s, true, -1 }, { u"b"_s, true, -1 } };
    QVERIFY(restoredSlots(s, 2, false).isEmpty());          // no slots kept
    s.panes = { { u"a"_s, true, 1 }, { u"b"_s, true, 1 } };
    QVERIFY(restoredSlots(s, 2, false).isEmpty());          // a slot twice
    s.panes = { { u"a"_s, true, 0 }, { u"b"_s, true, 1 } };
    QVERIFY(restoredSlots(s, 3, false).isEmpty());          // more made than saved
    QVERIFY(restoredSlots(s, 0, false).isEmpty());
    QCOMPARE(restoredSlots(s, 2, false), (QList<int>{ 0, 1 }));
}

void TestPaneLayout::filterTargets_linkedPanesOfTheSameTable()
{
    std::array<PaneFilterLink, kSlots> panes;
    panes[0] = { true, true, true };
    panes[1] = { true, true, true };
    panes[2] = { true, false, true };    // unlinked: keeps its own filters
    panes[3] = { true, true, false };    // another table
    QCOMPARE(filterTargets(0, panes), (QList<int>{ 1 }));
}

void TestPaneLayout::filterTargets_anyLinkedPaneCanBeTheSource()
{
    // The filter was edited in a pane that is not the host: the others (host included) follow.
    std::array<PaneFilterLink, kSlots> panes;
    panes[0] = { true, true, true };
    panes[1] = { true, true, true };
    panes[2] = { true, true, true };
    QCOMPARE(filterTargets(2, panes), (QList<int>{ 0, 1 }));
    QCOMPARE(filterTargets(1, panes), (QList<int>{ 0, 2 }));
}

void TestPaneLayout::filterTargets_unlinkedSourceKeepsItsFiltersToItself()
{
    std::array<PaneFilterLink, kSlots> panes;
    panes[0] = { true, true, true };
    panes[1] = { true, false, true };
    QVERIFY(filterTargets(1, panes).isEmpty());
    QVERIFY(filterTargets(3, panes).isEmpty());    // an empty slot is no source
    QVERIFY(filterTargets(-1, panes).isEmpty());
}

void TestPaneLayout::filterTargets_unlinkedPaneIsNeverATarget()
{
    // Four panes, the fourth unlinked (it is the active one when its filter is edited):
    // a filter edited in a linked pane reaches the other linked panes, not the fourth.
    std::array<PaneFilterLink, kSlots> panes;
    panes[0] = { true, true, true };
    panes[1] = { true, true, true };
    panes[2] = { true, true, true };
    panes[3] = { true, false, true };
    QCOMPARE(filterTargets(0, panes), (QList<int>{ 1, 2 }));
    QCOMPARE(filterTargets(2, panes), (QList<int>{ 0, 1 }));
    // And the fourth's own filter reaches nobody.
    QVERIFY(filterTargets(3, panes).isEmpty());
}

void TestPaneLayout::filterTargets_pairWithOneUnlinkedPane()
{
    // The host (slot 0) is the unlinked one: its filter stays with it, and the linked pane
    // beside it has no one to share with.
    std::array<PaneFilterLink, kSlots> panes;
    panes[0] = { true, false, true };
    panes[1] = { true, true, true };
    panes[2] = { true, true, true };
    QVERIFY(filterTargets(0, panes).isEmpty());
    QCOMPARE(filterTargets(1, panes), (QList<int>{ 2 }));
    QCOMPARE(filterTargets(2, panes), (QList<int>{ 1 }));
}

// ── GridState: pop-out / dock-back / maximise rules the cube window always had ──

void TestPaneLayout::grid_detachDockMaximiseState()
{
    GridState g;
    QVERIFY(!g.maximised);
    QCOMPARE(g.detachedCount(), 0);
    QVERIFY(g.canDetach(1));
    QVERIFY(g.detach(1));
    QVERIFY(g.isDetached(1));
    QCOMPARE(g.detachedCount(), 1);
    // Out already: a second pop-out is refused and changes nothing.
    QVERIFY(!g.canDetach(1));
    QVERIFY(!g.detach(1));
    QCOMPARE(g.detachedCount(), 1);
    QVERIFY(g.dock(1));
    QVERIFY(!g.isDetached(1));
    // Back in the grid, it can go out again.
    QVERIFY(g.detach(1));
}

void TestPaneLayout::grid_detachRefusedWhileMaximised()
{
    GridState g;
    g.maximise();
    QVERIFY(g.maximised);
    QVERIFY(!g.canDetach(0));
    QVERIFY(!g.detach(0));
    QCOMPARE(g.detachedCount(), 0);
    g.restore();
    QVERIFY(!g.maximised);
    QVERIFY(g.detach(0));
}

void TestPaneLayout::grid_dockIsIdempotent()
{
    GridState g;
    // Docking a pane that is not out (a stray close event, a second click) does nothing.
    QVERIFY(!g.dock(2));
    QVERIFY(g.detach(2));
    QVERIFY(g.dock(2));
    QVERIFY(!g.dock(2));
    QCOMPARE(g.detachedCount(), 0);
}

void TestPaneLayout::grid_invalidSlotsAreRefused()
{
    GridState g;
    QVERIFY(!g.detach(-1));
    QVERIFY(!g.detach(kSlots));
    QVERIFY(!g.isDetached(-1));
    QVERIFY(!g.isDetached(kSlots));
    QVERIFY(!g.dock(kSlots));
    QCOMPARE(g.detachedCount(), 0);
}

void TestPaneLayout::popOutSize_isNoNarrowerThanInTheGrid()
{
    const QSize screen(1920, 1080);
    QCOMPARE(popOutSize(QSize(420, 300), screen), QSize(640, 560));   // a small pane: the usual size
    QCOMPARE(popOutSize(QSize(1180, 260), screen), QSize(1180, 560));   // the row, whole (#1049)
    QCOMPARE(popOutSize(QSize(2400, 300), screen), QSize(1920, 560));
    QCOMPARE(popOutSize(QSize(900, 300), QSize(800, 500)), QSize(800, 500));
    QCOMPARE(popOutSize(QSize(900, 300), QSize()), QSize(900, 560));   // no screen to ask
}

void TestPaneLayout::grid_rowPopsOutLikeAPane()
{
    // The spectrum row follows the panes' rules (#1025).
    GridState g;
    QVERIFY(g.canDetachRow());
    QVERIFY(g.detachRow());
    QVERIFY(g.rowDetached);
    QVERIFY(!g.detachRow());   // out already
    QVERIFY(!g.canMaximiseRow());   // maximise and pop-out do not compose
    QVERIFY(g.dockRow());
    QVERIFY(!g.dockRow());   // a stray close event docks nothing
    QVERIFY(g.canMaximiseRow());
    g.rowMaximised = true;
    QVERIFY(!g.canDetachRow());
    QVERIFY(!g.detachRow());
    g.rowMaximised = false;
    QVERIFY(g.detachRow());
    // The row is not one of the pane slots: they are untouched.
    QCOMPARE(g.detachedCount(), 0);
    QVERIFY(g.detach(0));
}

void TestPaneLayout::grid_panesPopOutIndependently()
{
    GridState g;
    QVERIFY(g.detach(0));
    QVERIFY(g.detach(3));
    QVERIFY(g.isDetached(0));
    QVERIFY(!g.isDetached(1));
    QVERIFY(g.isDetached(3));
    QCOMPARE(g.detachedCount(), 2);
    // Maximising with panes out keeps them out; docking one leaves the other.
    g.maximise();
    QVERIFY(g.dock(0));
    QVERIFY(g.isDetached(3));
}

void TestPaneLayout::pauseStream_onlyAHiddenPaneOfAVisibleGrid()
{
    // A pane the layout hides, in a window that is up: its stream is given back.
    QVERIFY(pauseStream(/*inGrid=*/true, /*viewVisible=*/false, /*hostVisible=*/true));
    // Shown: it streams.
    QVERIFY(!pauseStream(true, true, true));
    // A window of its own (no grid), or one that is itself hidden or closing: left alone.
    QVERIFY(!pauseStream(false, false, true));
    QVERIFY(!pauseStream(true, false, false));
    // The grace is long enough for a layout change to move views through hidden.
    QVERIFY(kPauseGraceMs >= 1000);
}

void TestPaneLayout::paneRowLabels_aQuantityShownOnceKeepsItsName()
{
    QCOMPARE(paneRowLabels({ u"rho"_s, u"temperature"_s }, { 0, 1 }),
             QStringList({ u"rho"_s, u"temperature"_s }));
    QCOMPARE(paneRowLabels({}, {}), QStringList());
}

void TestPaneLayout::paneRowLabels_twoPanesOnTheSameQuantityAreToldApart()
{
    // A pane switched from entropy to the rho another pane already shows (#642).
    const QStringList labels =
            paneRowLabels({ u"rho"_s, u"temperature"_s, u"rho"_s }, { 0, 1, 3 });
    QCOMPARE(labels, QStringList({ u"rho (pane 1)"_s, u"temperature"_s, u"rho (pane 4)"_s }));
}

void TestPaneLayout::comparisonHeadline_followsThePanesShown()
{
    // 4 -> 2: the card counts the two panes on screen, and says the other two are kept (#738).
    QCOMPARE(comparisonHeadline(true, 4, 0), u"LINKED COMPARISON · 4 VIEWS"_s);
    QCOMPARE(comparisonHeadline(true, 2, 2), u"LINKED COMPARISON · 2 VIEWS (+2 NOT SHOWN)"_s);
    QCOMPARE(comparisonHeadline(false, 1, 0), u"UNLINKED VIEW · 1 VIEW"_s);
}

void TestPaneLayout::savedLayout_eachDatasetHasItsOwnGroup()
{
    const QString a = savedLayoutGroup(u"/data/pluto/data.0061.dbl"_s);
    QVERIFY(!a.isEmpty());
    QCOMPARE(savedLayoutGroup(u"/data/pluto/data.0061.dbl"_s), a);   // the same file finds it again
    // Another output of the run, or another file, has a group of its own.
    QVERIFY(savedLayoutGroup(u"/data/pluto/data.0062.dbl"_s) != a);
    QVERIFY(savedLayoutGroup(u"/data/b.fits"_s) != a);
    // Not under the global group of the docks' splitters, so an old global arrangement is
    // never read.
    QVERIFY(!a.startsWith(u"layout_v2/cube/"_s));
    QVERIFY(a != u"layout_v2/cube"_s);
}

void TestPaneLayout::savedLayout_withoutADatasetIsNotSaved()
{
    QVERIFY(savedLayoutGroup(QString()).isEmpty());
}

void TestPaneLayout::savedLayout_survivesOpeningAnotherFile()
{
    // A (four panes) -> B (default, then saved on close) -> A again: A's arrangement is still
    // there, and B's group was empty on its first open, so it opened at the default.
    QTemporaryDir dir;
    QSettings s(dir.filePath(u"prefs.ini"_s), QSettings::IniFormat);
    const QString a = savedLayoutGroup(u"/data/a.fits"_s);
    const QString b = savedLayoutGroup(u"/data/b.fits"_s);
    s.setValue(a + u"/paneCount"_s, 4);
    QVERIFY(!s.contains(b + u"/paneCount"_s));
    s.setValue(b + u"/paneCount"_s, 1);
    QCOMPARE(s.value(a + u"/paneCount"_s).toInt(), 4);
    QCOMPARE(s.value(b + u"/paneCount"_s).toInt(), 1);
}

void TestPaneLayout::rowFollow_movesOnlyWhenWhatThePaneShowsChanges()
{
    visivo::panes::RowFollow follow;
    QVERIFY(follow.moved(0, QStringLiteral("slice2d"), QString()));   // nothing seen yet
    follow.seen(0, QStringLiteral("slice2d"), QString());
    // A chrome refresh with the same pane in front: a row just registered (or picked) stays.
    QVERIFY(!follow.moved(0, QStringLiteral("slice2d"), QString()));
    QVERIFY(follow.moved(1, QStringLiteral("slice2d"), QString()));    // another pane
    QVERIFY(follow.moved(0, QStringLiteral("view3d"), QString()));     // another view
    QVERIFY(follow.moved(0, QString(), QStringLiteral("moment0")));    // a product
    follow.forget();   // the tree was moved off the pane's row
    QVERIFY(follow.moved(0, QStringLiteral("slice2d"), QString()));
}

void TestPaneLayout::rowFollow_takesTheHighlightBackEveryTimeTheViewChanges()
{
    // 2D Slice -> Moment 0 -> 2D Slice in one pane: each step is a change.
    visivo::panes::RowFollow follow;
    follow.seen(0, QStringLiteral("slice2d"), QString());
    QVERIFY(follow.moved(0, QString(), QStringLiteral("moment0")));
    follow.seen(0, QString(), QStringLiteral("moment0"));
    QVERIFY(follow.moved(0, QStringLiteral("slice2d"), QString()));
    follow.seen(0, QStringLiteral("slice2d"), QString());
    // Through a view with no row (a spectrum): coming back still counts.
    follow.seen(0, QString(), QString());
    QVERIFY(follow.moved(0, QStringLiteral("slice2d"), QString()));
}
