#ifndef MomentParams_h
#define MomentParams_h

// MomentParams.h
// The parameters of a moment map and how they are remembered per cube, as pure
// logic (no widgets): the Moments block in the Inspector (MomentToolBlock) reads
// and writes them, MomentMapController runs them, AnalysisParamStore keeps them.
// Unit-tested in tests/test_moment_params.cpp.

#include <QString>
#include <QVariantMap>

#include <algorithm>
#include <cmath>

namespace visivo::moment {

struct Config
{
    int order{ 0 };
    int channelStart{ 0 };
    int channelEnd{ 0 };
    // Mask ON with an auto (~3·σ) threshold by default: M1/M2 need masking to be
    // physically clean, and CASA/SoFiA mask by default too.
    bool maskEnabled{ true };
    double thresholdValue{ 0.0 };
    bool thresholdAuto{ true };
    /// Where a manual threshold came from, for its provenance: empty when
    /// typed, "3σ of the noise estimate (…)" when taken from Estimate Noise.
    QString thresholdSource;
};

/// What is kept for a cube between sessions. The order is not: it comes from
/// the menu entry or the empty-state button that opened the tool. The threshold
/// is kept in the file's unit: @p displayScale is what the unit the window shows
/// multiplies the file's values by (issue #582).
inline QVariantMap toSaved(const Config &c, double displayScale = 1.0)
{
    return { { QStringLiteral("channelStart"), c.channelStart },
             { QStringLiteral("channelEnd"), c.channelEnd },
             { QStringLiteral("maskEnabled"), c.maskEnabled },
             { QStringLiteral("thresholdAuto"), c.thresholdAuto },
             { QStringLiteral("thresholdValue"), c.thresholdValue / displayScale } };
}

/// The channel range clamped to a cube of @p depth channels; an empty or
/// inverted range (never set, or a hand-edited settings file) means the whole
/// cube.
inline void clampChannels(Config &c, int depth)
{
    const int maxCh = std::max(0, depth - 1);
    c.channelStart = std::clamp(c.channelStart, 0, maxCh);
    c.channelEnd = std::clamp(c.channelEnd, 0, maxCh);
    if (c.channelEnd <= c.channelStart) {
        c.channelStart = 0;
        c.channelEnd = std::max(1, depth) - 1;
    }
}

/// @p base with what was saved for the cube laid over it, and the channels
/// clamped to @p depth. @p restored says whether anything was saved.
inline Config fromSaved(Config base, const QVariantMap &saved, int depth,
                        bool *restored = nullptr, double displayScale = 1.0)
{
    if (restored)
        *restored = !saved.isEmpty();
    if (saved.contains(QStringLiteral("channelStart")))
        base.channelStart = saved.value(QStringLiteral("channelStart")).toInt();
    if (saved.contains(QStringLiteral("channelEnd")))
        base.channelEnd = saved.value(QStringLiteral("channelEnd")).toInt();
    if (saved.contains(QStringLiteral("maskEnabled")))
        base.maskEnabled = saved.value(QStringLiteral("maskEnabled")).toBool();
    if (saved.contains(QStringLiteral("thresholdAuto")))
        base.thresholdAuto = saved.value(QStringLiteral("thresholdAuto")).toBool();
    if (saved.contains(QStringLiteral("thresholdValue")))
        base.thresholdValue = saved.value(QStringLiteral("thresholdValue")).toDouble() * displayScale;
    clampChannels(base, depth);
    return base;
}

/// A range the Compute button may run: start not after end (channels 0-based).
inline bool validChannelRange(int start, int end)
{
    return start <= end;
}

/// Decimals for the threshold box so a small 3σ shows as itself, not as
/// 0.000000: four digits past the first significant one, within [6, 15].
inline int thresholdDecimals(double threshold)
{
    if (!(threshold > 0.0))
        return 6;
    return std::clamp(static_cast<int>(std::ceil(-std::log10(threshold))) + 4, 6, 15);
}

}   // namespace visivo::moment

#endif   // MomentParams_h
