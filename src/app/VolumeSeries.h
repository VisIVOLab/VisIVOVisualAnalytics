#pragma once

// VolumeSeries.h
// The outputs of a simulation's volume as a series (issue #586), as pure
// logic: what POST /v1/volumes/series answers, how an output and its time are
// labelled (in code units or in the physical ones of PhysicalUnits.h), whether
// the next output can take the place of the open one, which output to read
// ahead, and what a replacement window takes over from the one it replaces.
// The stepping rules themselves (which output can be opened, where a slider
// lands) are the particle window's, SnapshotTimelineSteps.h: one timeline.
// No widgets, no VTK: tests/test_volume_series.cpp.

#include "PhysicalUnits.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QRect>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace visivo::volseries {

/// The reply of POST /v1/volumes/series.
struct Series
{
    bool valid{ false };
    QString error;
    QString kind;               ///< "pluto" (by dbl.out) or "files" (by the number in the name)
    QStringList paths;          ///< references /v1/datasets/open takes, in order
    QVector<int> numbers;
    QVector<double> times;      ///< simulation time, code units; NaN where unknown
    int index{ -1 };
    int count{ 0 };
};

inline Series parse(const QJsonObject &o)
{
    Series s;
    s.valid = o.value(QLatin1String("valid")).toBool(false);
    s.error = o.value(QLatin1String("error")).toString();
    if (!s.valid)
        return s;
    s.kind = o.value(QLatin1String("kind")).toString();
    for (const QJsonValue &v : o.value(QLatin1String("paths")).toArray())
        s.paths.append(v.toString());
    for (const QJsonValue &v : o.value(QLatin1String("numbers")).toArray())
        s.numbers.append(v.toInt());
    for (const QJsonValue &v : o.value(QLatin1String("times")).toArray())
        s.times.append(v.isDouble() ? v.toDouble() : std::numeric_limits<double>::quiet_NaN());
    s.index = o.value(QLatin1String("index")).toInt(-1);
    s.count = o.value(QLatin1String("count")).toInt(static_cast<int>(s.paths.size()));
    // A reply that does not line up is no series: a timeline on it would step
    // to the wrong file.
    if (s.paths.isEmpty() || s.numbers.size() != s.paths.size() || s.index < 0
        || s.index >= s.paths.size()) {
        s = Series{};
        s.error = QStringLiteral("The series reply does not line up.");
        return s;
    }
    // Times are optional; when sent they line up too, else they are unknown.
    while (s.times.size() < s.paths.size())
        s.times.append(std::numeric_limits<double>::quiet_NaN());
    s.times.resize(s.paths.size());
    return s;
}

/// Whether a timeline is offered: the volume has a neighbour to step to.
inline bool hasTimeline(const Series &s)
{
    return s.valid && s.paths.size() > 1 && s.index >= 0;
}

/// A run's output time as the window shows it: "t = 3.7e+07 (code units)", or
/// in physical units when they are on and known ("t = 1.2e+13 s"). @p units are
/// the window's, whose own time is replaced by the output's. Empty when the
/// output has no time.
inline QString timeText(const units::PhysicalUnits &units, double codeTime, bool physical)
{
    if (!std::isfinite(codeTime))
        return QString();
    units::PhysicalUnits at = units;
    at.timeCode = codeTime;
    return units::timeLabel(at, physical);
}

/// The line the timeline card shows for output @p k: "Output 62 · 2 of 7 · t = ...".
inline QString outputText(const Series &s, int k, const units::PhysicalUnits &units, bool physical)
{
    QString text = QStringLiteral("Output %1 · %2 of %3")
                           .arg(s.numbers.value(k)).arg(k + 1).arg(s.count);
    const QString time = timeText(units, s.times.value(k, std::numeric_limits<double>::quiet_NaN()),
                                  physical);
    if (!time.isEmpty())
        text += QStringLiteral(" · ") + time;
    return text;
}

/// The grid of an output, as /v1/datasets/open reports it.
struct Grid
{
    std::array<int, 3> size{ 0, 0, 0 };
    std::array<double, 3> spacing{ 1.0, 1.0, 1.0 };
    std::array<double, 3> origin{ 0.0, 0.0, 0.0 };
};

/// Whether an output is on the grid of the one it replaces. A step keeps the
/// slice position, the camera, the contour levels and every field of the open
/// output, and each of them is a place on that grid: another grid (a run that
/// changed its resolution, a restart on a new domain) is opened in a window of
/// its own instead. Spacing and origin may differ by rounding of the printed
/// grid.
inline bool sameGrid(const Grid &a, const Grid &b)
{
    if (a.size != b.size)
        return false;
    const auto near = [](double x, double y, double scale) {
        return std::fabs(x - y) <= 1e-6 * std::max(std::fabs(scale), 1e-300);
    };
    for (std::size_t i = 0; i < 3; ++i) {
        if (!near(a.spacing[i], b.spacing[i], a.spacing[i]))
            return false;
        // The origin against the extent: an origin of 0 differs from 1e-12 by rounding only.
        const double extent = std::fabs(a.spacing[i]) * std::max(a.size[i], 1);
        if (!near(a.origin[i], b.origin[i], std::max(std::fabs(a.origin[i]), extent)))
            return false;
    }
    return true;
}

/// The output to read ahead while this one is looked at: the next in the
/// direction the user is stepping (Play and Next go forward), or none at the
/// end of the series. @p available as SnapshotTimelineSteps marks it.
inline int prefetchTarget(const QVector<bool> &available, int count, int index, int lastDelta)
{
    const int direction = lastDelta < 0 ? -1 : 1;
    for (int k = index + direction; k >= 0 && k < count; k += direction) {
        if (k >= available.size() || available.at(k))
            return k;
    }
    return -1;
}

/// The reference of the field named @p name in another output's fields
/// ((name, reference) as /v1/datasets/open lists them); empty when that output
/// has no such field.
inline QString fieldReference(const QList<QPair<QString, QString>> &fields, const QString &name)
{
    for (const auto &f : fields)
        if (f.first == name)
            return f.second;
    return QString();
}

/// How a field added to the view (a second variable of the run) looks, kept
/// by name: the next output has the same variables.
struct FieldLook
{
    QString name;
    bool shown{ true };
    double opacity{ 1.0 };
    QString colourMap;
    int scale{ 0 };                    ///< LutScale::Mode
    bool hasLo{ false }, hasHi{ false }, hasThreshold{ false };
    double lo{ 0.0 }, hi{ 0.0 }, threshold{ 0.0 };
};

/// The switches of the 3-D view and of its layers: whatever the user turned on
/// or off stays so from output to output. The defaults are the window's own.
struct Switches
{
    bool rendering3d{ true };          ///< LAYERS: "3D rendering"
    bool cuttingPlane{ true };         ///< LAYERS: the cutting plane
    int cuttingPlanePercent{ 50 };     ///< its opacity
    bool axes3d{ false };              ///< LAYERS: the 3-D (WCS) axes box
    bool skyGrid{ true };              ///< the sky grid / axes on the 2-D panes
    bool colourBars{ true };           ///< the colour bars on the 2-D panes
    bool cinematic{ false };           ///< cinematic lighting of the volume
    bool defaultMask{ true };          ///< the line cube's "Default mask" switch
    bool raytraced{ false };           ///< the ray-traced light is on
    QJsonObject raytrace;              ///< its settings (VolumeRaytracePanel::state())
};

/// What the replacement window of a step takes over from the window it
/// replaces, as plain values. Each part is applied by the window when what it
/// needs exists: the slice's own parts when the window is made, its camera when
/// the plane is drawn, the volume's when the preview is (a colour range is a
/// range of the data).
struct View
{
    bool valid{ false };
    Grid grid;                         ///< the output it was taken from: a view is a place on it

    int sliceAxis{ 2 };                ///< 0 x, 1 y, 2 z
    int sliceIndex{ -1 };              ///< 0-based plane along it
    bool showPhysical{ true };

    // The slice's colours. The range is carried only when it is locked: a
    // locked range is the user's choice of one scale for every plane, and an
    // output after output is the same kind of comparison; an unlocked one is
    // the plane's own min..max, and the next output has its own.
    QString sliceColormap;
    int sliceScaleMode{ 0 };
    double sliceGamma{ 2.0 };
    bool sliceInvert{ false };
    bool sliceRangeLocked{ false };
    std::array<double, 2> sliceRange{ 0.0, 0.0 };

    // The slice's camera, relative to the data (centre, world height).
    bool hasSliceCamera{ false };
    std::array<double, 2> sliceCenter{ 0.0, 0.0 };
    double sliceWorldHeight{ 0.0 };

    // The volume's colours; the range only when typed in the LUT editor.
    QString volumeColormap;
    int volumeScaleMode{ 0 };
    double volumeGamma{ 2.0 };
    bool volumeRangeFixed{ false };
    std::array<double, 2> volumeRange{ 0.0, 0.0 };
    int blendMode{ 0 };
    bool isosurface{ false };
    bool hasThreshold{ false };
    double threshold{ 0.0 };
    bool thresholdUserSet{ false };    ///< moved on the slider, typed, or set by the copilot

    Switches switches;

    // The 3-D camera, relative to the data's centre and diagonal.
    bool hasCamera{ false };
    std::array<double, 3> cameraDirection{ 0.0, 0.0, 1.0 };
    std::array<double, 3> cameraUp{ 0.0, 1.0, 0.0 };
    std::array<double, 3> cameraOffset{ 0.0, 0.0, 0.0 };
    double cameraDistance{ 1.0 };
    double cameraScale{ 1.0 };
    double cameraViewAngle{ 30.0 };

    QList<FieldLook> fields;           ///< fields added to the view
    int fieldLayout{ 0 };              ///< how the slice combines them
    bool hasFieldSeam{ false };
    double fieldSeam{ 0.0 };
    bool mainFieldShown{ true };
    double mainFieldOpacity{ 1.0 };

    int renderMode{ 0 };               ///< Auto, Local or Remote (the window's enum)
    QRect geometry;                    ///< the window's place on the screen
    bool maximised{ false };
    bool playing{ false };             ///< the timeline was playing: it goes on
};

/// The volume's colour range as a view takes it from the window. The window holds a
/// default range (the preview's or its mask's) as a range of its own too
/// (@p ownRange with @p rangeIsDefault): that one is the output's, so only a range
/// the user typed is fixed and goes on to the next output (#1128).
inline void takeVolumeRange(View &v, double lo, double hi, bool ownRange, bool rangeIsDefault)
{
    v.volumeRange = { lo, hi };
    v.volumeRangeFixed = ownRange && !rangeIsDefault;
}

/// Whether the 3-D threshold is carried: one the user set (slider, typed), a
/// surface at a level (the same level in every output) or one over a colour
/// range the user fixed. A threshold nobody touched is the default rule's: the
/// next output starts from its own.
inline bool carriesThreshold(const View &v)
{
    return v.hasThreshold && (v.thresholdUserSet || v.isosurface || v.volumeRangeFixed);
}

/// The threshold to hand on. @p shown is what the window shows now; @p carried
/// the level the user chose in an earlier output, which the window had to
/// clamp into this output's range (@p lo..@p hi) and may not have touched since:
/// then the chosen level goes on, not the clamped one, so a threshold that
/// does not fit one output is back where it was in the next that does.
inline double thresholdToCarry(double shown, const std::optional<double> &carried, double lo,
                               double hi)
{
    if (!carried || !(hi >= lo))
        return shown;
    const double clamped = std::clamp(*carried, lo, hi);
    const double tolerance = 1e-3 * std::max({ std::fabs(clamped), std::fabs(shown), 1e-300 });
    return std::fabs(clamped - shown) <= tolerance ? *carried : shown;
}

/// Whether the replacement window of a step may be shown over the one it
/// replaces: its first plane is drawn and, when the view was kept, every part of
/// the carry has found its moment; or it has waited @p giveUpMs (an output that
/// loads slowly is not hidden behind the old window for ever).
inline bool readyToShow(bool viewKept, bool carryPending, bool planeDrawn, qint64 waitedMs,
                        qint64 giveUpMs)
{
    if (waitedMs >= giveUpMs)
        return true;
    return planeDrawn && !(viewKept && carryPending);
}

/// Whether the volume's colour range and threshold are carried: only a range
/// typed in the LUT editor is the user's; the data's own range is the next
/// output's to find.
inline bool carriesVolumeRange(const View &v)
{
    return v.volumeRangeFixed && v.volumeRange[1] > v.volumeRange[0];
}

inline bool carriesSliceRange(const View &v)
{
    return v.sliceRangeLocked && v.sliceRange[1] > v.sliceRange[0];
}

}   // namespace visivo::volseries
