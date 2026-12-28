#ifndef CUBE_LOD_STATUS_H
#define CUBE_LOD_STATUS_H
// CubeLodStatus.h
// The sentences the cube viewer shows about what its 3-D view is drawn from
// (issues #320, #321, #1124 and #1132): which preview it holds, where a refined box
// adds finer detail, when the isosurface is of a sampled copy, and which backend holds
// the data. Pure, so the
// wording is unit-tested (tests/test_cube_lod_assembly.cpp) and stays the same
// in the status line, the data-state badge and the documentation.

#include "CubeLodGeometry.h"

#include <QString>
#include <QStringList>

#include <array>

namespace CubeLodStatus {

/// "1st", "2nd", "3rd", "4th", "11th", "21st": every N-th voxel.
inline QString ordinal(int n)
{
    using namespace Qt::StringLiterals;
    const int mod100 = n % 100;
    const int mod10 = n % 10;
    QString suffix = u"th"_s;
    if (mod100 < 11 || mod100 > 13) {
        if (mod10 == 1)
            suffix = u"st"_s;
        else if (mod10 == 2)
            suffix = u"nd"_s;
        else if (mod10 == 3)
            suffix = u"rd"_s;
    }
    return QString::number(n) + suffix;
}

/// How a grid of samples was made, as a short phrase: "block means, pyramid
/// level 3" for a pyramid level, "every 8th voxel" for a strided read, "every
/// voxel" for the cube itself. @p source is the backend's word (pyramid,
/// strided, cube), @p level the pyramid level, @p stride cube voxels per sample.
inline QString samplingPhrase(const QString &source, int level, int stride)
{
    using namespace Qt::StringLiterals;
    if (stride <= 1 || source == u"cube"_s)
        return u"every voxel"_s;
    if (source == u"pyramid"_s)
        return level >= 0 ? u"block means, pyramid level %1"_s.arg(level) : u"block means"_s;
    return u"every %1 voxel"_s.arg(ordinal(stride));
}

/// The status line's word on the preview: "Preview: block means, pyramid
/// level 3" or "Preview: every 8th voxel".
inline QString previewText(const QString &source, int level, int stride)
{
    using namespace Qt::StringLiterals;
    return u"Preview: "_s + samplingPhrase(source, level, stride);
}

/// "x 512..767, y 0..255, z 1024..1279": a half-open box of cube voxels, as
/// the inclusive ranges a user reads elsewhere in the viewer.
inline QString boxText(const CubeLodGeometry::Box &box)
{
    using namespace Qt::StringLiterals;
    return u"x %1..%2, y %3..%4, z %5..%6"_s.arg(box.lo[0])
            .arg(box.hi[0] - 1)
            .arg(box.lo[1])
            .arg(box.hi[1] - 1)
            .arg(box.lo[2])
            .arg(box.hi[2] - 1);
}

/// The status line while a refined box is shown: "Detail: level 0 in x ..,
/// y .., z ..; elsewhere block means, pyramid level 3".
inline QString detailText(int fineLevel, const QString &fineSource, const CubeLodGeometry::Box &box,
                          const QString &previewSource, int previewLevel, int previewStride)
{
    using namespace Qt::StringLiterals;
    QString fine = u"level %1"_s.arg(fineLevel);
    if (fineLevel > 0 && fineSource == u"strided"_s)
        fine += u" (every %1 voxel)"_s.arg(ordinal(int(CubeLodGeometry::levelScale(fineLevel))));
    return u"Detail: %1 in %2; elsewhere %3"_s.arg(
            fine, boxText(box), samplingPhrase(previewSource, previewLevel, previewStride));
}

/// "2" or, when the axes differ, "2\u00d72\u00d71" (x, y, z): the voxels per sample of an
/// isosurface, from the backend's (z, y, x) @p stride. Empty for the cube's own grid.
inline QString surfaceStep(const std::array<int, 3> &stride)
{
    using namespace Qt::StringLiterals;
    const auto [z, y, x] = stride;
    if (x <= 1 && y <= 1 && z <= 1)
        return {};
    if (x == y && y == z)
        return QString::number(x);
    return u"%1\u00d7%2\u00d7%3"_s.arg(x).arg(y).arg(z);
}

/// The data badge's tooltip line on which backend holds the data (#1132). Not where the
/// 3-D view is drawn: that is the line above it.
inline QString dataOriginText(bool backendIsLocal)
{
    using namespace Qt::StringLiterals;
    return backendIsLocal ? u"Data: local backend (this machine)"_s : u"Data: remote backend"_s;
}

/// The status bar's word on a sampled isosurface, in the place of the data's
/// resolution. Empty when the surface is of the cube's own grid.
inline QString surfaceSamplingText(const std::array<int, 3> &stride)
{
    using namespace Qt::StringLiterals;
    const QString step = surfaceStep(stride);
    return step.isEmpty() ? QString() : u"surface sampled every %1 voxels"_s.arg(step);
}

/// Why the surface is of a sampled copy. @p sampledFor is the backend's: "size"
/// (the cube is too large to mesh in full), "triangles" (the surface had too
/// many), or nothing from an older backend. Only the triangles' sampling is
/// helped by a higher level. @p levels: several level surfaces, not one.
inline QString surfaceSamplingMessage(const std::array<int, 3> &stride,
                                      const QStringList &sampledFor, bool levels)
{
    using namespace Qt::StringLiterals;
    const QString step = surfaceStep(stride);
    if (step.isEmpty())
        return {};
    const bool size = sampledFor.contains(u"size"_s);
    const bool triangles = sampledFor.contains(u"triangles"_s);
    const bool even = stride[0] == stride[1] && stride[1] == stride[2];
    const QString copy = u"drawn from a copy of the cube sampled every %1 voxels%2"_s.arg(
            step, even ? QString() : u" (x, y, z)"_s);
    const QString subject = levels ? u"the surfaces are "_s : u"the surface is "_s;
    const QString advice = levels ? u"; raise the lowest level for finer ones."_s
                                  : u"; raise the threshold for a finer one."_s;
    if (size) {
        return (triangles ? u"The cube is too large to mesh in full, with too many "
                            u"triangles: "_s
                          : u"The cube is too large to mesh in full: "_s)
                + subject + copy + (triangles ? advice : u"."_s);
    }
    const QString sentence = (levels ? u"The surfaces are "_s : u"The surface is "_s) + copy;
    if (triangles)
        return sentence + u" (too many triangles at full resolution)"_s + advice;
    return sentence + u"."_s;
}

}   // namespace CubeLodStatus

#endif   // CUBE_LOD_STATUS_H
