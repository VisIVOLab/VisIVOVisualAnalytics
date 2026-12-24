#ifndef RemoteLevels_h
#define RemoteLevels_h

// RemoteLevels.h
// The starting values of a remote 3-D view (issue #82).
//
// A remote session renders with a threshold and over a data range the backend
// computed from data the desktop does not have: the full-resolution cube, or a
// sample of its bricks. The cube viewer shows those values in its Threshold
// field and slider instead of its own preview-based default, and sends a
// threshold only once the user has chosen one.
//
// This header reads the backend's answer (create_session or /levels) and does
// the arithmetic of the slider's bounds, with no widgets, so it can be tested.

#include "DefaultMask.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <optional>

namespace visivo {

struct RemoteLevels
{
    std::optional<double> threshold;
    std::optional<double> dataMin;
    std::optional<double> dataMax;
    /// The colour range to start with where spikes stretch the data's (#755).
    std::optional<double> defaultLow;
    std::optional<double> defaultHigh;
    /// The default line mask of a spectral-line cube the session holds in
    /// memory (#755); absent for any other session.
    std::optional<defmask::Info> defaultMask;
    /// The cube is still streaming into the session: ask /levels again.
    bool pending = false;
};

/// The values in a create_session answer (``levels_pending``) or a /levels
/// answer (``pending``). A null or missing value is not known yet; a range
/// that is empty or reversed is dropped.
inline RemoteLevels parseRemoteLevels(const QJsonObject &o)
{
    RemoteLevels l;
    const auto number = [&o](const char *key) -> std::optional<double> {
        const QJsonValue v = o.value(QLatin1String(key));
        return v.isDouble() ? std::optional<double>(v.toDouble()) : std::nullopt;
    };
    l.threshold = number("threshold");
    l.dataMin = number("data_min");
    l.dataMax = number("data_max");
    if (!l.dataMin || !l.dataMax || !(*l.dataMax > *l.dataMin)) {
        l.dataMin.reset();
        l.dataMax.reset();
    }
    const QJsonArray range = o.value(QLatin1String("default_range")).toArray();
    if (range.size() == 2 && range.at(0).isDouble() && range.at(1).isDouble()
        && range.at(1).toDouble() > range.at(0).toDouble()) {
        l.defaultLow = range.at(0).toDouble();
        l.defaultHigh = range.at(1).toDouble();
    }
    l.defaultMask = defmask::parseInfo(o.value(QLatin1String("default_mask")));
    l.pending = o.value(QLatin1String("pending")).toBool()
            || o.value(QLatin1String("levels_pending")).toBool();
    return l;
}

/// The same values in the unit the window shows. A render session works in the
/// file's own unit (it reads the file); the window shows ``scale`` times that
/// (BackendClient::displayValueScale: a simulation's physical units, a radio
/// cube's brightness unit). This is the one place the session's answer crosses
/// into the window's unit, so the Threshold field, the colour bar's range and
/// its ticks all read the same numbers. A scale that cannot be applied (zero,
/// negative, not finite) leaves the values as they are.
inline RemoteLevels scaled(RemoteLevels l, double scale)
{
    if (!(scale > 0.0) || !std::isfinite(scale) || scale == 1.0)
        return l;
    const auto by = [scale](std::optional<double> &v) {
        if (v)
            *v *= scale;
    };
    by(l.threshold);
    by(l.dataMin);
    by(l.dataMax);
    by(l.defaultLow);
    by(l.defaultHigh);
    if (l.defaultMask)
        l.defaultMask = defmask::rescaled(*l.defaultMask, scale);
    return l;
}

/// A state command of the window, in the unit shown, made ready for the session,
/// which works in the file's own unit: the values it carries are divided by
/// ``scale`` (the inverse of scaled()). Only a threshold and the positions of
/// the colour and opacity functions are values of the data; every other command
/// (names, modes, indices, switches) is returned as it came.
inline QVariantMap toSessionUnits(QVariantMap command, double scale)
{
    if (!(scale > 0.0) || !std::isfinite(scale) || scale == 1.0)
        return command;
    const QString type = command.value(QStringLiteral("type")).toString();
    if (type == QLatin1String("set_threshold")) {
        if (command.value(QStringLiteral("value")).canConvert<double>())
            command[QStringLiteral("value")] =
                    command.value(QStringLiteral("value")).toDouble() / scale;
    } else if (type == QLatin1String("set_transfer_functions")) {
        // Each node is [x, ...]: x is the data value, the rest colours or opacity.
        for (const char *key : { "color", "opacity" }) {
            if (!command.contains(QLatin1String(key)))
                continue;   // not added where the command had none
            QVariantList nodes = command.value(QLatin1String(key)).toList();
            for (QVariant &node : nodes) {
                QVariantList n = node.toList();
                if (!n.isEmpty())
                    n[0] = n.at(0).toDouble() / scale;
                node = n;
            }
            command[QLatin1String(key)] = nodes;
        }
    }
    return command;
}

/// A threshold as the Threshold field shows it: the shortest text that reads
/// back as the same float. Not QString::number(v, 'g', Shortest), which takes
/// a double and shows the float's widening (0.1f as 0.10000000149011612).
inline QString thresholdText(float v)
{
    // Nine significant digits always read back as the float (and
    // std::to_chars of a float needs macOS 13.3).
    for (int digits = 6; digits < 9; ++digits) {
        const QString text = QString::number(double(v), 'g', digits);
        if (text.toFloat() == v)
            return text;
    }
    return QString::number(double(v), 'g', 9);
}

/// The number a threshold stands for in the Threshold field: what its shortest
/// text (thresholdText) reads as, so 0.1f is applied as 0.1.
inline double thresholdValue(float v)
{
    return thresholdText(v).toDouble();
}

/// The bounds of the threshold slider.
struct ThresholdBounds
{
    float lower = 0.f;
    float upper = 1.f;
};

/// The slider's bounds over a data range: from 3 % of the span above the
/// minimum (below it is the constant background) to the maximum, as for a
/// preview's range.
inline ThresholdBounds boundsFromRange(double min, double max)
{
    return { static_cast<float>(min + 0.03 * (max - min)), static_cast<float>(max) };
}

/// Bounds that hold both: the backend's full-resolution range is wider than
/// a preview's (averaging narrows it), and the local view keeps its own.
inline ThresholdBounds unite(ThresholdBounds a, ThresholdBounds b)
{
    return { std::min(a.lower, b.lower), std::max(a.upper, b.upper) };
}

/// Bounds widened to hold ``value``: the backend's threshold is shown as it
/// is, never clamped to a range the desktop took from its preview.
inline ThresholdBounds including(ThresholdBounds b, float value)
{
    return { std::min(b.lower, value), std::max(b.upper, value) };
}

/// The slider's position, 0..100, for ``value``.
inline int thresholdSliderPosition(ThresholdBounds b, float value)
{
    const float span = b.upper - b.lower;
    if (!(span > 0.f))
        return 0;
    return std::clamp(static_cast<int>(100.f * (value - b.lower) / span), 0, 100);
}

} // namespace visivo

#endif // RemoteLevels_h
