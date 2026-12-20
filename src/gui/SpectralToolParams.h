#ifndef SpectralToolParams_h
#define SpectralToolParams_h
// SpectralToolParams.h
// What the cube's spectral tools (line-width map, baseline subtraction, stacking)
// read from their blocks in the right Inspector (issue #685), as pure inline
// logic: no Qt widgets, no VTK, unit-tested in tests/test_tool_params.cpp. The
// blocks only show the fields; these decide what a field value means and whether
// the run may start, so the same answer holds wherever a tool is run from.

#include <QCryptographicHash>
#include <QFileInfo>
#include <QHash>
#include <QPair>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

#include <algorithm>
#include <cmath>
#include <functional>

namespace visivo::spectral {

using namespace Qt::StringLiterals;

// ── Line-width map ───────────────────────────────────────────────────────────

/// What the cube's third axis is, which decides whether a rest frequency is
/// asked for: a velocity axis needs none, a frequency or wavelength one cannot
/// give widths in km/s without it.
enum class AxisKind { Velocity, Frequency, Wavelength, Unknown };

inline AxisKind classifyAxis(const QString &axisType, const QString &axisUnit)
{
    const QString t = axisType.trimmed().toUpper();
    const QString u = axisUnit.trimmed().toLower();
    if (t.startsWith(u"VRAD"_s) || t.startsWith(u"VOPT"_s) || t.startsWith(u"FELO"_s)
        || t.startsWith(u"VELO"_s) || t.contains(u"VELO"_s) || u == u"m/s"_s || u == u"km/s"_s)
        return AxisKind::Velocity;
    if (t.startsWith(u"FREQ"_s) || u == u"hz"_s || u == u"khz"_s || u == u"mhz"_s
        || u == u"ghz"_s)
        return AxisKind::Frequency;
    if (t.startsWith(u"WAVE"_s) || t.startsWith(u"AWAV"_s) || u == u"m"_s || u == u"nm"_s
        || u == u"um"_s || u == u"angstrom"_s || u == u"aa"_s)
        return AxisKind::Wavelength;
    return AxisKind::Unknown;
}

inline QString axisLabel(AxisKind kind)
{
    switch (kind) {
    case AxisKind::Velocity:   return u"Velocity"_s;
    case AxisKind::Frequency:  return u"Frequency"_s;
    case AxisKind::Wavelength: return u"Wavelength"_s;
    case AxisKind::Unknown:    break;
    }
    return u"Unknown"_s;
}

/// The line-width map's three methods. The Gaussian fit runs one curve fit per
/// pixel (minutes on a large cube); the other two are vectorised (seconds).
struct LinewidthMethod
{
    QString key;             ///< "fwhm" | "fwhm_fast" | "ew"
    bool fastPath{ true };   ///< the backend's vectorised path
    QString frame;           ///< which returned frame to show: "fwhm" | "ew"
};

inline LinewidthMethod linewidthMethod(const QString &key)
{
    LinewidthMethod m;
    m.key = key;
    m.fastPath = key != u"fwhm"_s;
    m.frame = key.startsWith(u"fwhm"_s) ? u"fwhm"_s : u"ew"_s;
    return m;
}

struct LinewidthInputs
{
    int channelStart{ 1 };   ///< 1-based, as the spinners show them
    int channelEnd{ 1 };
    int depth{ 1 };
    AxisKind axis{ AxisKind::Unknown };
    double restFreqGHz{ 0.0 };
};

/// Why the run cannot start, or an empty string when it can. A rest frequency
/// is required for a frequency or wavelength axis, and optional for an unknown
/// one (the user may still run without it).
inline QString linewidthProblem(const LinewidthInputs &in)
{
    if (in.channelStart > in.channelEnd)
        return u"Start channel must be ≤ end channel."_s;
    if (in.channelStart < 1 || in.channelEnd > in.depth)
        return u"Channel range is outside the valid range for this dataset."_s;
    if ((in.axis == AxisKind::Frequency || in.axis == AxisKind::Wavelength)
        && in.restFreqGHz <= 0.0)
        return u"A rest frequency > 0 is required for %1 axes.\n"
               u"Enter the line rest frequency in GHz."_s.arg(axisLabel(in.axis).toLower());
    return {};
}

/// The rest frequency sent to the backend, in Hz: none for a velocity axis.
inline double linewidthRestFreqHz(AxisKind axis, double restFreqGHz)
{
    return axis == AxisKind::Velocity ? 0.0 : restFreqGHz * 1.0e9;
}

/// How the map was made, for its provenance in Session Data.
inline QVariantMap linewidthRecipe(const QString &methodText, int channelStart1, int channelEnd1,
                                   bool maskEnabled, double threshold,
                                   const QString &thresholdSource, double restFreqHz)
{
    QVariantMap recipe;
    recipe.insert(u"Method"_s, methodText);
    recipe.insert(u"Channels"_s, u"%1–%2"_s.arg(channelStart1).arg(channelEnd1));
    recipe.insert(u"Mask"_s,
                  !maskEnabled ? u"none"_s
                  : thresholdSource.isEmpty()
                          ? u">= %1"_s.arg(threshold, 0, 'g', 6)
                          : u">= %1 (%2)"_s.arg(threshold, 0, 'g', 6).arg(thresholdSource));
    if (restFreqHz > 0.0)
        recipe.insert(u"Rest frequency"_s, u"%1 GHz"_s.arg(restFreqHz / 1.0e9, 0, 'f', 6));
    return recipe;
}

// ── Baseline subtraction ─────────────────────────────────────────────────────

/// Parse "1-50, 200-300" (1-based, inclusive; "N-M", "N..M" or "N:M"; a single
/// channel is a range of one) into 0-based [start, end] pairs. Empty on failure,
/// with the reason in @p errorOut.
inline QVector<QPair<int, int>> parseLineFreeRanges(const QString &text, int depth,
                                                    QString &errorOut)
{
    QVector<QPair<int, int>> result;
    const QStringList parts = text.split(QRegularExpression(u"[,;]+"_s), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString trimmed = part.trimmed();
        const QRegularExpression re(u"^(\\d+)\\s*[-.:]+(\\s*(\\d+))?$"_s);
        const auto match = re.match(trimmed);
        if (!match.hasMatch()) {
            bool ok = false;
            const int ch = trimmed.toInt(&ok);
            if (!ok || ch < 1 || ch > depth) {
                errorOut = u"Cannot parse channel range: \"%1\""_s.arg(trimmed);
                return {};
            }
            result.append({ ch - 1, ch - 1 });
            continue;
        }
        bool ok1 = false, ok2 = false;
        const int start = match.captured(1).toInt(&ok1);
        const int end = match.captured(3).isEmpty() ? start : match.captured(3).toInt(&ok2);
        if (!ok1 || (!match.captured(3).isEmpty() && !ok2)) {
            errorOut = u"Cannot parse channel range: \"%1\""_s.arg(trimmed);
            return {};
        }
        if (start < 1 || end < 1 || start > depth || end > depth) {
            errorOut = u"Channel range out of bounds (1–%1): \"%2\""_s.arg(depth).arg(trimmed);
            return {};
        }
        if (start > end) {
            errorOut = u"Start channel must be ≤ end channel in: \"%1\""_s.arg(trimmed);
            return {};
        }
        result.append({ start - 1, end - 1 });
    }
    return result;
}

// ── Stacking ─────────────────────────────────────────────────────────────────

/// One session dataset offered to the stack. The shape tells which cubes can be
/// stacked with the reference one; the path is a file's identity.
struct StackEntry
{
    QString datasetId;
    QString kind;    ///< "cube" | "image" | "" (unknown)
    QString label;   ///< human-readable name (falls back to the id)
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    QString path;
};

/// One row per FILE. The same path can be registered in a session more than
/// once (a baseline run registers its output, and opening that output registers
/// it again under a second id); stacking a cube with itself is nobody's wish.
/// The registration @p currentId names wins its group, so a window opened from
/// the re-opened cube keeps its own cube pre-checked. @p canonical maps a path
/// to its canonical form (QFileInfo::canonicalFilePath in the app).
inline QVector<StackEntry> uniqueByFile(const QVector<StackEntry> &entries,
                                        const QString &currentId,
                                        const std::function<QString(const QString &)> &canonical)
{
    QVector<StackEntry> unique;
    QHash<QString, int> indexByPath;
    for (const StackEntry &e : entries) {
        const QString canon = e.path.isEmpty() ? QString() : canonical(e.path);
        const QString key = canon.isEmpty() ? e.path : canon;
        if (key.isEmpty()) {   // unknown path: cannot be a duplicate
            unique.append(e);
            continue;
        }
        const auto it = indexByPath.constFind(key);
        if (it == indexByPath.cend()) {
            indexByPath.insert(key, unique.size());
            unique.append(e);
        } else if (e.datasetId == currentId) {
            unique[it.value()] = e;
        }
    }
    return unique;
}

struct StackShape
{
    int width{ 0 };
    int height{ 0 };
    int depth{ 0 };
    bool known() const { return width > 0 && height > 0 && depth > 0; }
};

/// The shape every cube must match: the current cube's, else the first cube
/// whose shape is known; unknown (all zero) when none is.
inline StackShape stackReference(const QVector<StackEntry> &entries, const QString &currentId)
{
    const auto shapeOf = [](const StackEntry &e) {
        return StackShape{ e.width, e.height, e.depth };
    };
    for (const StackEntry &e : entries)
        if (e.datasetId == currentId && shapeOf(e).known())
            return shapeOf(e);
    for (const StackEntry &e : entries)
        if (shapeOf(e).known())
            return shapeOf(e);
    return {};
}

/// Only cubes stack; "image" is out, an unknown kind is given the benefit.
inline bool stackable(const StackEntry &e)
{
    return e.kind.isEmpty() || e.kind == u"cube"_s;
}

/// A cube of another shape cannot be stacked with the reference; one whose
/// shape is not known yet is let through (the backend checks).
inline bool shapeCompatible(const StackEntry &e, const StackShape &ref)
{
    const StackShape s{ e.width, e.height, e.depth };
    return !ref.known() || !s.known()
            || (s.width == ref.width && s.height == ref.height && s.depth == ref.depth);
}

/// What a run needs: at least two cubes checked.
inline bool stackReady(int checked)
{
    return checked >= 2;
}

/// What the stack makes: the mean spectrum of each cube combined into one 1-D spectrum, or the
/// cubes combined voxel by voxel into one cube.
enum class StackOutput { Spectrum, Cube };

/// The cubes the user checked, as far as a cube stack can tell before it asks the backend: why they
/// cannot be combined voxel by voxel, or empty when nothing known is against it. Cubes combine
/// only on one shape; an unknown shape is let through (the backend checks the shape again, and
/// the grid and WCS, which only it reads).
inline QString stackCubeRefusal(const QVector<StackEntry> &checked)
{
    if (!stackReady(static_cast<int>(checked.size())))
        return u"Check two or more cubes to combine."_s;
    const StackShape ref = stackReference(checked, checked.first().datasetId);
    for (const StackEntry &e : checked)
        if (!shapeCompatible(e, ref))
            return u"%1 is %2 x %3 x %4 (width x height x channels), not %5 x %6 x %7 like the "
                   u"others: cubes of another shape cannot be combined voxel by voxel."_s
                    .arg(e.label.isEmpty() ? e.datasetId : e.label)
                    .arg(e.width).arg(e.height).arg(e.depth)
                    .arg(ref.width).arg(ref.height).arg(ref.depth);
    return {};
}

/// The datasets of a stack in the order they are sent: the window's own first when it is
/// among them (the backend labels the stacked spectrum with the first cube's axis and unit),
/// the rest as they were checked.
inline QStringList stackSendOrder(const QStringList &checked, const QString &windowDatasetId)
{
    QStringList out = checked;
    const qsizetype at = out.indexOf(windowDatasetId);
    if (at > 0)
        out.move(at, 0);
    return out;
}

/// What a spectrum stack is drawn on: the cubes' spectral axis and brightness unit, like a
/// probe spectrum of the reference cube, so it overlays one.
struct StackAxis
{
    QVector<double> key;
    QString xLabel;
    QString yLabel;
    double valueScale{ 1.0 };   ///< the "Show as" scale the values are brought to
    bool fromWindow{ false };
};

/// What the axis of a stacked spectrum is made from: the window's own axis when the reference
/// (first) cube is the window's, else what the backend reported of the reference cube.
struct StackAxisSources
{
    bool windowIsReference{ false };
    QVector<double> windowKey;   ///< the window's spectral axis, one value per channel
    QString windowXTitle;        ///< e.g. "Velocity (km/s)"
    QString windowYLabel;        ///< e.g. "Intensity (Jy/beam)"
    double windowScale{ 1.0 };
    QVector<double> axis;        ///< the backend's axis of the reference cube
    QString axisUnit;
    QString axisType;            ///< its CTYPE ("VRAD"), or "CHANNEL" when the cube has no axis
    QString bunit;
    /// The cubes are not on one spectral axis (the backend stacked them by channel): neither
    /// the window's axis nor the reference cube's describes the spectrum.
    bool axesDiffer{ false };
};

/// The axis and unit to draw @p nChan channels of a stacked spectrum on. The window's own axis
/// and display unit when the reference cube is the window's (the stack then overlays the probe
/// spectra exactly), else the reference cube's own, else the channel index.
inline StackAxis stackAxis(const StackAxisSources &s, int nChan)
{
    StackAxis out;
    if (!s.axesDiffer && s.windowIsReference && s.windowKey.size() == nChan && !s.windowXTitle.isEmpty()) {
        out.key = s.windowKey;
        out.xLabel = s.windowXTitle;
        out.yLabel = s.windowYLabel.isEmpty() ? u"Intensity"_s : s.windowYLabel;
        out.valueScale = s.windowScale;
        out.fromWindow = true;
        return out;
    }
    out.yLabel = s.bunit.isEmpty() ? u"Intensity"_s : u"Intensity (%1)"_s.arg(s.bunit);
    if (!s.axesDiffer && s.axis.size() == nChan && !s.axisType.isEmpty()
        && s.axisType.compare(u"CHANNEL"_s, Qt::CaseInsensitive) != 0) {
        out.key = s.axis;
        out.xLabel = s.axisUnit.isEmpty() ? s.axisType : u"%1 (%2)"_s.arg(s.axisType, s.axisUnit);
        return out;
    }
    out.key.resize(nChan);
    for (int i = 0; i < nChan; ++i)
        out.key[i] = i;
    out.xLabel = u"Channel"_s;
    return out;
}

// ── A cube a tool saved (issue #998) ─────────────────────────────────────────
// Baseline, Mask 3-D Region, Export Sub-Cube and the lasso's masked cube each write a
// cube into the backend's Workspace Exports. They share one record of it in Session
// Data and one way to open it; what that record holds and how a derived cube is named
// are decided here.

/// What the Session Data row of a saved cube keeps. "Output path" is what Open, Enter
/// and the right-click menu use; "Storage" says the file is a Workspace Export, which
/// removing the row never deletes. @p extra is the tool's own recipe, kept as it is.
inline QVariantMap resultCubeParams(const QString &outputPath, const QString &datasetId,
                                    const QVariantMap &extra = {})
{
    QVariantMap p = extra;
    p.insert(u"Output path"_s, outputPath);
    if (!datasetId.isEmpty())
        p.insert(u"New dataset ID"_s, datasetId);
    p.insert(u"File"_s, QFileInfo(outputPath).fileName());
    p.insert(u"Storage"_s, u"Workspace Exports"_s);
    return p;
}

/// "Baseline-subtracted cube 2 (WALLABY.fits)": @p base, the number @p n and the cube it was
/// made from. The number is the one in the saved file's name, so the row and the file in
/// Workspace Exports carry the same one; a run not saved yet (n <= 0) has none.
inline QString numberedProductLabel(const QString &base, int n, const QString &source)
{
    return n > 0 ? u"%1 %2 (%3)"_s.arg(base).arg(n).arg(source) : u"%1 (%2)"_s.arg(base, source);
}

/// The number the backend gave a saved result, from its name ("WALLABY_baseline_poly1_2.fits"
/// is 2), or 0 when the name has none.
inline int exportNumber(const QString &path)
{
    static const QRegularExpression re(u"_(\\d+)\\.fits$"_s,
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(QFileInfo(path).fileName());
    return m.hasMatch() ? m.captured(1).toInt() : 0;
}

/// Line-free ranges sorted and merged (overlapping or touching ranges become one), so that
/// the same channels written two ways are one selection, as the backend reads them.
inline QVector<QPair<int, int>> normalizedRanges(QVector<QPair<int, int>> ranges)
{
    std::sort(ranges.begin(), ranges.end());
    QVector<QPair<int, int>> merged;
    for (const auto &r : std::as_const(ranges)) {
        if (!merged.isEmpty() && r.first <= merged.last().second + 1)
            merged.last().second = std::max(merged.last().second, r.second);
        else
            merged.append(r);
    }
    return merged;
}

/// A short stable key of a run's parameters: the same parameters give the same key,
/// so a repeated run finds its own Session Data row and updates it.
inline QString runKey(const QStringList &parts)
{
    const QByteArray hash = QCryptographicHash::hash(parts.join(u'\x1f').toUtf8(),
                                                     QCryptographicHash::Sha1);
    return QString::fromLatin1(hash.toHex().left(10));
}

/// A cube of the session that a Session Data row made (its id on the backend and its file).
struct DerivedCube
{
    QString label;      ///< the row's name
    QString datasetId;
    QString path;
};

/// The Session Data name of the cube @p datasetId / @p path, or empty when no row made
/// it. A pick list names a derived cube by this, not by its file name. The file is
/// matched through @p canonical (QFileInfo::canonicalFilePath in the app) so that the
/// cube opened again from its file, under a second id, keeps its row's name.
inline QString derivedCubeName(const QVector<DerivedCube> &derived, const QString &datasetId,
                               const QString &path,
                               const std::function<QString(const QString &)> &canonical)
{
    const QString canon = path.isEmpty() ? QString() : canonical(path);
    for (const DerivedCube &d : derived) {
        if (!datasetId.isEmpty() && d.datasetId == datasetId)
            return d.label;
        if (!canon.isEmpty() && !d.path.isEmpty() && canonical(d.path) == canon)
            return d.label;
    }
    return {};
}

}   // namespace visivo::spectral

#endif   // SpectralToolParams_h
