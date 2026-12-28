#ifndef KinematicRings_h
#define KinematicRings_h

// KinematicRings.h
// The ring table of the Kinematic Model tool (a warp / rotation curve: PA, inclination and
// Vrot that vary with radius), as plain logic with no widgets: what a typed table is taken
// to mean, the rings a first "per-ring" switch-on starts from, and where "Add ring" puts the
// next one. The block in the Inspector (KinematicModelBlock) reads and writes the table
// through these, and the tests pin the rules.

#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo::kinematic {

/// One ring: radius (px), position angle (deg), inclination (deg), rotation velocity.
using Ring = std::array<double, 4>;

/// The table's text rows (four cells each) as rings, or an empty list with the reason in
/// @p error. A cell that is not a number is an error, not a zero; radii must be positive and
/// distinct (the backend rejects duplicates), inclinations within 0 to 90 degrees.
inline QVector<Ring> parseRings(const QVector<QStringList> &rows, QString *error)
{
    QVector<Ring> out;
    for (int row = 0; row < rows.size(); ++row) {
        Ring ring{};
        for (int c = 0; c < 4; ++c) {
            bool ok = false;
            const double v = c < rows[row].size() ? rows[row][c].trimmed().toDouble(&ok) : 0.0;
            if (!ok || !std::isfinite(v)) {
                *error = QStringLiteral("Ring %1 has a non-numeric value, fix the table or "
                                        "disable per-ring mode.").arg(row + 1);
                return {};
            }
            ring[c] = v;
        }
        if (ring[0] <= 0.0) {
            *error = QStringLiteral("Ring %1: radius must be > 0.").arg(row + 1);
            return {};
        }
        if (ring[2] < 0.0 || ring[2] > 90.0) {
            *error = QStringLiteral("Ring %1: inclination must be between 0 and 90\u00b0.")
                             .arg(row + 1);
            return {};
        }
        out.append(ring);
    }
    QVector<double> radii;
    for (const Ring &ring : out)
        radii.append(ring[0]);
    std::sort(radii.begin(), radii.end());
    if (std::adjacent_find(radii.begin(), radii.end()) != radii.end()) {
        *error = QStringLiteral("Ring radii must be distinct.");
        return {};
    }
    return out;
}

/// The table's text rows as one string, for a settings file: rows by ";", cells by a space.
/// The cells are kept as typed, so a half-edited table comes back as it was left.
inline QString tableToText(const QVector<QStringList> &rows)
{
    QStringList lines;
    for (const QStringList &cells : rows) {
        QStringList clean;
        for (const QString &cell : cells)
            clean << cell.simplified().remove(QLatin1Char(' ')).remove(QLatin1Char(';'));
        lines << clean.join(QLatin1Char(' '));
    }
    return lines.join(QLatin1Char(';'));
}

/// The rows tableToText() wrote (four cells each; a short row is padded with empty cells).
inline QVector<QStringList> tableFromText(const QString &text)
{
    QVector<QStringList> rows;
    for (const QString &line : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        QStringList cells = line.split(QLatin1Char(' '));
        while (cells.size() < 4)
            cells << QString();
        rows.append(cells.mid(0, 4));
    }
    return rows;
}

/// The two rings the table starts from when per-ring mode is first switched on: the inner
/// third of the disc at half the rotation velocity, the edge at the full one.
inline QVector<Ring> seedRings(double rmax, double pa, double incl, double vrot)
{
    return { Ring{ std::max(1.0, rmax / 3.0), pa, incl, vrot * 0.5 }, Ring{ rmax, pa, incl, vrot } };
}

/// The radius of a ring added to a table whose outermost is @p outermost (0 for none): a
/// quarter of the disc beyond it, or the disc's edge for the first.
inline double nextRingRadius(int ringCount, double outermost, double rmax)
{
    if (ringCount == 0)
        return rmax;
    return outermost + std::max(1.0, rmax * 0.25);
}

/// The Wireframe of the built model is drawn as the lines its surface leaves on planes
/// across x, y and the channels. How many planes each axis takes, for a surface spanning
/// @p extent (x, y, z, in voxels of the view): one about every sixth of the longest side,
/// so the wire stays as open on a small model as on a large one at the same size on
/// screen, never closer than two voxels, and at least two on an axis, to show depth.
inline std::array<int, 3> wirePlanes(const std::array<double, 3> &extent)
{
    constexpr int kAcrossLongest = 6;
    constexpr int kAtLeast = 2;
    const double longest = std::max({ extent[0], extent[1], extent[2] });
    const double step = std::max(longest / kAcrossLongest, 2.0);
    std::array<int, 3> planes{};
    for (int axis = 0; axis < 3; ++axis)
        planes[axis] = std::max(kAtLeast, int(std::lround(extent[axis] / step)));
    return planes;
}

}   // namespace visivo::kinematic

#endif   // KinematicRings_h
