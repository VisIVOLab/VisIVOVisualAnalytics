#ifndef WCS_AXIS_TICKS_H
#define WCS_AXIS_TICKS_H
// WcsAxisTicks.h
// Where the coordinate printed beside a WCS axis tick is read.
//
// The 2-D views draw a straight x axis along the bottom of the image and a
// straight y axis down its left side, with five ticks each. Both used to read
// tick i at the same voxel, (xMin + t·w, yMin + t·h): a point on the image's
// DIAGONAL. That is right only while each sky coordinate depends on one pixel
// axis. In another frame it is not: an equatorial cube shown in Galactic
// coordinates (HCG 44) has b changing mostly along x, so the y axis printed,
// at each height, the latitude of a point far to the right of the axis. Its
// labels ran 54.59 (top) to 55.54 (bottom) where astropy gives 56.02 and 55.58
// along the left edge, and the hover readout (right) disagreed with the axis
// it sat beside.
//
// A tick names the coordinate at the tick: the x axis is read along the
// bottom edge (y = yMin), the y axis along the left edge (x = xMin).
//
// Header-only, so the rule is tested without a window (TestWcsAxisTicks).

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>

namespace visivo {

/// A position in voxel (pixel-index) coordinates of the displayed image.
struct AxisVoxel
{
    double x{ 0.0 };
    double y{ 0.0 };
};

/// The voxel the x axis's tick at fraction @p t (0 = left end, 1 = right
/// end) labels: on the bottom edge, where the axis is drawn.
inline AxisVoxel xAxisTickVoxel(double t, double xMin, double xMax, double yMin)
{
    return { xMin + t * (xMax - xMin), yMin };
}

/// The voxel the y axis's tick at fraction @p t (0 = bottom, 1 = top) labels:
/// on the left edge, where the axis is drawn.
inline AxisVoxel yAxisTickVoxel(double t, double yMin, double yMax, double xMin)
{
    return { xMin, yMin + t * (yMax - yMin) };
}

/// How far apart two longitudes (or any angle) are, the short way round:
/// 359.99 and 0.01 are 0.02° apart, not 359.98°.
inline double angularAxisSpan(double a, double b)
{
    double d = std::fabs(a - b);
    if (d > 180.0)
        d = 360.0 - d;
    return d;
}

/// Decimals for the degree labels of an axis spanning @p axisSpan degrees with
/// five ticks (spacing span/4): enough that neighbouring ticks differ, so a
/// field of a few arcseconds does not print "29.53" on every tick (issue #502).
/// A span that is unknown (≤ 0, the hover readout) keeps two decimals.
inline int degreeTickDecimals(double axisSpan)
{
    if (!(axisSpan > 0.0) || !std::isfinite(axisSpan))
        return 2;
    const double spacing = axisSpan / 4.0;
    // Down to microarcseconds: a VLBI image zoomed to a few pixels.
    return std::clamp(static_cast<int>(std::ceil(-std::log10(spacing))) + 1, 2, 12);
}

/// A degree label at the precision the axis needs; a tiny negative value at
/// the origin reads "0.000", not "-0.000".
inline QString formatDegreeTick(double value, double axisSpan)
{
    QString text = QString::number(value, 'f', degreeTickDecimals(axisSpan));
    if (text.startsWith(QLatin1Char('-')) && text.mid(1).toDouble() == 0.0)
        text.remove(0, 1);
    return text;
}

/// The span of an axis read at its two ends, @p a and @p b. Only a longitude wraps at 360: an
/// RA axis across 0h is a few arcseconds long, a 300 AU one is not 60.
inline double axisTickSpan(double a, double b, bool longitude)
{
    return longitude ? angularAxisSpan(a, b) : std::fabs(a - b);
}

/// Decimals of the seconds of a sexagesimal tick label on an axis spanning @p axisSpan degrees
/// with five ticks (issue #1078). @p secondsPerDegree is 240 for hours of right ascension and 3600
/// for degrees; @p minimum what a wide field prints (and an unknown span, the hover readout). The
/// last decimal is at most half the tick spacing: libwcs carries 59.95 s over to the next minute,
/// which at one unit per tick could make two neighbours read the same.
inline int sexagesimalTickDecimals(double axisSpan, double secondsPerDegree, int minimum)
{
    if (!(axisSpan > 0.0) || !std::isfinite(axisSpan))
        return minimum;
    const double spacing = axisSpan / 4.0 * secondsPerDegree;
    return std::clamp(static_cast<int>(std::ceil(-std::log10(spacing / 2.0))), minimum, 6);
}

/// A tick of a linear (non-sky) axis. Mapping a pixel to a coordinate leaves
/// rounding noise where the value is really zero ("1.63e-16" at x = 0), so a
/// value far below the axis' own span reads "0". Eight significant digits, more when the ticks
/// are closer together than that resolves (a deep zoom far from the origin, issue #1078).
inline QString formatLinearTick(double value, double axisSpan)
{
    int digits = 8;
    if (std::isfinite(axisSpan) && axisSpan > 0.0) {
        if (std::fabs(value) < 1e-9 * axisSpan)
            value = 0.0;
        if (std::isfinite(value) && value != 0.0) {
            // From the value's leading digit down to a tenth of the tick spacing.
            const double needed = std::floor(std::log10(std::fabs(value)))
                    - std::floor(std::log10(axisSpan / 4.0)) + 2.0;
            digits = static_cast<int>(std::clamp(needed, 8.0, 17.0));   // all a double has
        }
    }
    return QString::number(value, 'g', digits);
}

/// Which tick labels of an axis to draw, so neighbours do not overlap. The axis
/// has @p intervals + 1 evenly spaced ticks over @p axisPx display pixels, each
/// labelled with text up to @p widestLabelPx wide; labels are drawn on every
/// k-th tick and k is returned: the smallest divisor of @p intervals that leaves
/// @p gapPx between neighbours. When even that does not fit, only the two ends
/// are drawn (k = @p intervals). A small image on screen has little room, and
/// its labels carry many digits ("136.9141" next to "136.9114", issue #544).
/// The last label ends at its tick (xTickLabelEndsAtTick), so
/// the last pair (a centred label, then one that ends at its tick) needs one and
/// a half label widths plus the gap; that pair is always drawn, so it decides.
inline int tickLabelStride(double axisPx, double widestLabelPx, double gapPx, int intervals)
{
    if (intervals <= 1 || !(axisPx > 0.0) || !std::isfinite(axisPx))
        return std::max(1, intervals);
    for (int k = 1; k < intervals; ++k) {
        if (intervals % k == 0 && k * axisPx / intervals >= 1.5 * widestLabelPx + gapPx)
            return k;
    }
    return intervals;
}

/// Whether x tick label @p i of 0..@p intervals ends at its tick instead of standing centred on
/// it. The last one does, in every viewer: centred, half of it ran past the axis' end, onto the
/// colour bar beside the picture (#1092).
inline bool xTickLabelEndsAtTick(int i, int intervals)
{
    return i >= intervals;
}

/// Whether the two end labels of an x axis fit side by side. When they do not (a picture zoomed
/// far out), the viewers draw the last one alone rather than two on top of each other (#1079).
inline bool xTickEndsFit(double axisPx, double widestLabelPx, double gapPx)
{
    return axisPx >= 1.5 * widestLabelPx + gapPx;
}

/// What the status bar and the Inspector call the frame of a WCS that is not
/// on the sky: a PLUTO run in X, Y, Z is not "Galactic".
inline QString linearFrameLabel(const QString &ctype1, const QString &ctype2)
{
    const QString a = ctype1.trimmed();
    const QString b = ctype2.trimmed();
    if (a.isEmpty() && b.isEmpty())
        return QStringLiteral("pixel");
    return QStringLiteral("linear (%1, %2)")
            .arg(a.isEmpty() ? QStringLiteral("?") : a, b.isEmpty() ? QStringLiteral("?") : b);
}

/// The y axis' counterpart of tickLabelStride: labels are centred on their ticks, so each needs
/// only its own height and the gap. The smallest divisor of @p intervals that leaves that between
/// neighbours; 0 when even the two ends would overlap (a view too short for any label), so none is
/// drawn (#916). An axis whose lowest label is lifted onto it (the image window's) asks for that
/// lift in @p gapPx too.
inline int yTickLabelStride(double axisPx, double labelHeightPx, double gapPx, int intervals)
{
    if (intervals < 1 || !(axisPx > 0.0) || !std::isfinite(axisPx))
        return 0;
    for (int k = 1; k <= intervals; ++k) {
        if (intervals % k == 0 && k * axisPx / intervals >= labelHeightPx + gapPx)
            return k;
    }
    return 0;
}

/// What an axis of the image viewer is called. A linear WCS names its axes
/// LINEAR, which says nothing (a smoothed slice and a projected map both write
/// it): such an axis reads as the image's own x, y or z.
inline QString axisTitleFromCtype(const QString &ctype, int axis)
{
    const QString name = ctype.trimmed();
    const QString plain = axis == 0 ? QStringLiteral("X")
                                    : (axis == 1 ? QStringLiteral("Y") : QStringLiteral("Z"));
    if (name.isEmpty() || name.startsWith(QLatin1String("LINEAR"), Qt::CaseInsensitive))
        return plain;
    return name;
}

/// Where one axis of the image viewer runs on screen, and what it reads there.
/// The image sits in the middle of a viewport it rarely fills, so an axis laid
/// from edge to edge of the viewport but labelled with the image's own range
/// put every tick at the wrong coordinate. The axis is instead laid along the
/// part of the image on screen, clipped to the room the labels need, and read
/// at its two ends.
struct AxisFit
{
    double screenLo{ 0.0 };   ///< display pixel of the axis' start
    double screenHi{ 0.0 };   ///< display pixel of its end
    double worldLo{ 0.0 };    ///< world coordinate under screenLo
    double worldHi{ 0.0 };    ///< world coordinate under screenHi
    bool valid{ false };      ///< false when too little of the image is on screen
};

/// @p viewportPx the viewport's extent along this axis; @p focal the camera's
/// world position along it and @p pxPerUnit its zoom (parallel projection);
/// [@p visibleLo, @p visibleHi] the part of the image on screen, in world
/// units; @p marginLo/@p marginHi the room kept at either end for the labels;
/// @p minExtent the shortest axis, in pixels, worth labelling.
///
/// With @p spanViewport the axis runs the whole room the labels leave, image or
/// not (the frame of the view, as CARTA and DS9 draw it): panned or zoomed out
/// beyond the image the ticks keep reading the coordinate under them, because
/// a WCS is defined past the edge of the pixel grid. The caller blanks the
/// ticks where the projection is not (skyCoordinateDefined).
inline AxisFit fitAxisToImage(double viewportPx, double focal, double pxPerUnit, double visibleLo,
                              double visibleHi, double marginLo, double marginHi,
                              double minExtent = 60.0, bool spanViewport = false)
{
    AxisFit fit;
    if (!(pxPerUnit > 0.0) || !std::isfinite(pxPerUnit) || !(viewportPx > 0.0))
        return fit;
    const double centre = 0.5 * viewportPx;
    fit.screenLo = spanViewport ? marginLo
                                : std::max(marginLo, centre + (visibleLo - focal) * pxPerUnit);
    fit.screenHi = spanViewport
            ? viewportPx - marginHi
            : std::min(viewportPx - marginHi, centre + (visibleHi - focal) * pxPerUnit);
    fit.worldLo = focal + (fit.screenLo - centre) / pxPerUnit;
    fit.worldHi = focal + (fit.screenHi - centre) / pxPerUnit;
    fit.valid = fit.screenHi - fit.screenLo >= minExtent;
    return fit;
}

/// A clipping plane of the plane of the image: a point on it and the normal, which points to the
/// side that is kept (the way a mapper's clipping planes read it).
struct FramePlane
{
    double originX{ 0.0 }, originY{ 0.0 };
    double normalX{ 0.0 }, normalY{ 0.0 };
};

/// The four planes that keep what lies inside the frame the axes are drawn along, from its
/// world extent (the two ends of either order). Lines drawn over the image (catalogue outlines)
/// reach well past the axes otherwise: nothing but the camera bounds them (#916).
inline std::array<FramePlane, 4> frameClipPlanes(double xA, double xB, double yA, double yB)
{
    const double x0 = std::min(xA, xB), x1 = std::max(xA, xB);
    const double y0 = std::min(yA, yB), y1 = std::max(yA, yB);
    return { { { x0, y0, 1.0, 0.0 },     // left edge, keeps x >= x0
               { x1, y0, -1.0, 0.0 },    // right edge, keeps x <= x1
               { x0, y0, 0.0, 1.0 },     // bottom edge, keeps y >= y0
               { x0, y1, 0.0, -1.0 } } };   // top edge, keeps y <= y1
}

/// The celestial frame a 2-D image's first two axes are in, as the FITS WCS
/// standard (Calabretta & Greisen 2002, section 3.1) and astropy/WCSLIB read it.
///
/// Fk4NoE is FK4 without the E-terms of aberration (RADESYS "FK4-NO-E"): the
/// libwcs conversions only know FK4 with them, so such a file is shown as it is
/// (skyFrameConvertible), never converted to another frame.
enum class SkyFrame { None, Icrs, Fk5, Fk4, Fk4NoE, Galactic, Ecliptic };

/// The frame of an image from its CTYPE pair and the RADESYS / EQUINOX cards
/// (@p radesys empty and @p equinox NaN when the header has none). RA/DEC is
/// equatorial: RADESYS names the system; without it EQUINOX decides (before 1984
/// FK4, from then FK5), and without both it is ICRS. GLON/GLAT is Galactic and
/// ELON/ELAT ecliptic, whatever the other cards say. None for anything else (a
/// linear WCS, a time-frequency plane).
inline SkyFrame skyFrameFromHeader(const QString &ctype1, const QString &ctype2,
                                   const QString &radesys, double equinox)
{
    const QString c1 = ctype1.trimmed().toUpper();
    const QString c2 = ctype2.trimmed().toUpper();
    if (c1.startsWith(QLatin1String("GLON")) && c2.startsWith(QLatin1String("GLAT")))
        return SkyFrame::Galactic;
    if (c1.startsWith(QLatin1String("ELON")) && c2.startsWith(QLatin1String("ELAT")))
        return SkyFrame::Ecliptic;
    if (!(c1.startsWith(QLatin1String("RA")) && c2.startsWith(QLatin1String("DEC"))))
        return SkyFrame::None;
    const QString system = radesys.trimmed().toUpper();
    if (system == QLatin1String("ICRS"))
        return SkyFrame::Icrs;
    if (system == QLatin1String("FK5"))
        return SkyFrame::Fk5;
    if (system == QLatin1String("FK4"))
        return SkyFrame::Fk4;
    if (system == QLatin1String("FK4-NO-E"))
        return SkyFrame::Fk4NoE;
    // No (or an unknown) system: the equinox says which, as the standard has it.
    if (std::isfinite(equinox))
        return equinox < 1984.0 ? SkyFrame::Fk4 : SkyFrame::Fk5;
    return SkyFrame::Icrs;
}

/// Whether the first two axes are a celestial pair in the order latitude,
/// longitude (GLAT/GLON, ELAT/ELON, DEC/RA). Such a cube is on the sky, but the
/// frame and format choices of the WCS menu read the first axis as longitude, so
/// they are not offered for it: the axes are drawn in the file's own degrees.
inline bool skyAxesLatitudeFirst(const QString &ctype1, const QString &ctype2)
{
    const QString c1 = ctype1.trimmed().toUpper();
    const QString c2 = ctype2.trimmed().toUpper();
    const auto pair = [&](const char *lat, const char *lon) {
        return c1.startsWith(QLatin1String(lat)) && c2.startsWith(QLatin1String(lon));
    };
    return pair("GLAT", "GLON") || pair("ELAT", "ELON") || pair("DEC", "RA");
}

/// Title of the WCS menu of a cube whose axes cannot take a frame/format choice.
/// "no celestial axes" is true of a simulation box and false of a cube that
/// lists latitude first, which is on the sky all the same.
inline QString wcsMenuTitleWithoutSkyChoice(const QString &ctype1, const QString &ctype2)
{
    return skyAxesLatitudeFirst(ctype1, ctype2) ? QStringLiteral("WCS (latitude axis first)")
                                                : QStringLiteral("WCS (no celestial axes)");
}

/// The tooltip that goes with wcsMenuTitleWithoutSkyChoice().
inline QString wcsMenuToolTipWithoutSkyChoice(const QString &ctype1, const QString &ctype2)
{
    if (skyAxesLatitudeFirst(ctype1, ctype2))
        return QStringLiteral("This cube is on the sky, but its first axis is the latitude "
                              "(%1, %2). The frame and format choices read the first axis as the "
                              "longitude, so the axes and readouts keep the file's own "
                              "coordinates, in degrees.")
                .arg(ctype1.trimmed(), ctype2.trimmed());
    return QStringLiteral("This cube's spatial axes are not celestial (no RA/Dec, Galactic or "
                          "ecliptic coordinates to draw), so there is no frame or format to "
                          "choose.");
}

/// The equinox the coordinates of @p frame are expressed at: the header's, else
/// the standard's (B1950 for FK4, J2000 otherwise).
inline double skyFrameEquinox(SkyFrame frame, double equinox)
{
    const bool fk4 = frame == SkyFrame::Fk4 || frame == SkyFrame::Fk4NoE;
    if (std::isfinite(equinox) && (fk4 || frame == SkyFrame::Fk5))
        return equinox;
    return fk4 ? 1950.0 : 2000.0;
}

/// Whether coordinates of this frame can be shown in another one. FK4 without
/// E-terms cannot (see SkyFrame): its coordinates are shown as written.
inline bool skyFrameConvertible(SkyFrame frame)
{
    return frame != SkyFrame::Fk4NoE;
}

/// The frame a window starts in: the file's own, so a J2000 image reads in
/// equatorial coordinates and a Galactic one in Galactic. The viewers offer
/// Galactic, FK5 (J2000) and Ecliptic; ICRS and FK4 open as FK5, converted.
/// The user's later choice wins.
inline SkyFrame initialDisplayFrame(SkyFrame native)
{
    switch (native) {
    case SkyFrame::Galactic:
    case SkyFrame::Ecliptic:
        return native;
    case SkyFrame::Icrs:
    case SkyFrame::Fk5:
    case SkyFrame::Fk4:
    case SkyFrame::Fk4NoE:   // the equatorial slot, unconverted
        return SkyFrame::Fk5;
    case SkyFrame::None:
        break;
    }
    return SkyFrame::None;
}

/// What the Frame row of the Properties page and the status line call the frame the
/// axes are drawn in (issue #751), for a file whose own frame is @p native when the
/// frame menu is on @p slot (Galactic, Ecliptic, or Fk5 for the equatorial slot).
/// The equatorial slot shows an ICRS or an FK4-NO-E file as it is, so it says ICRS or
/// FK4-NO-E; any other file there is FK5 (J2000), converted. The image and the cube
/// windows use this one rule.
inline QString displayedFrameLabel(SkyFrame native, SkyFrame slot)
{
    if (slot == SkyFrame::Galactic)
        return QStringLiteral("Galactic");
    if (slot == SkyFrame::Ecliptic)
        return QStringLiteral("Ecliptic");
    return native == SkyFrame::Icrs ? QStringLiteral("ICRS")
            : (native == SkyFrame::Fk4NoE ? QStringLiteral("FK4-NO-E") : QStringLiteral("FK5"));
}

/// The title of an equatorial axis: "RA (J2000)" / "Dec (J2000)", or "(ICRS)"
/// when the file is in ICRS and is shown as it is.
inline QString equatorialAxisTitle(int axis, SkyFrame native)
{
    const QString system = native == SkyFrame::Icrs
            ? QStringLiteral("ICRS")
            : (native == SkyFrame::Fk4NoE ? QStringLiteral("FK4-NO-E") : QStringLiteral("J2000"));
    return QStringLiteral("%1 (%2)").arg(axis == 0 ? QStringLiteral("RA") : QStringLiteral("Dec"),
                                         system);
}

/// Whether a tick read at this longitude/latitude (degrees) is on the sky. The
/// axes run past the image, and the plane the WCS is read in does not exist
/// there once the latitude leaves [-90, 90]: such a tick is left blank, not
/// printed as a coordinate that is nowhere.
inline bool skyCoordinateDefined(double longitude, double latitude)
{
    return std::isfinite(longitude) && std::isfinite(latitude) && std::fabs(latitude) <= 90.0;
}

/// Display x of the rotated y-axis title. It sits at @p defaultX unless the tick
/// labels, which end @p tickGap left of the axis and run @p labelChars wide at
/// @p charWidth each, reach it: a small field prints long labels
/// ("230.751234") that the title used to be drawn over (issue #502). Never
/// further left than @p minX.
inline double yAxisTitleX(double axisX, double defaultX, double minX, int labelChars,
                          double charWidth, double tickGap, double titleHalfWidth = 9.0)
{
    const double clear = axisX - tickGap - labelChars * charWidth - 6.0 - titleHalfWidth;
    return std::max(minX, std::min(defaultX, clear));
}

/// Room the left gutter needs for the rotated y title to sit clear of the tick
/// labels: from the window's edge, @p edge, the title's own thickness, a @p gap
/// to the labels, their widest width and the @p tickGap between them and the
/// axis. Measured widths in, so a sexagesimal label with decimals, wider than
/// the default gutter, still leaves the title room (issue #575).
inline double yAxisGutterNeeded(double labelWidth, double titleThickness, double tickGap = 10.0,
                                double gap = 6.0, double edge = 4.0)
{
    return edge + titleThickness + gap + labelWidth + tickGap;
}

/// Room the right gutter needs for the last x tick label to be whole: half its
/// width (it is centred on its tick wherever it is not drawn ending at it) and a
/// small @p pad. Measured width in; used by the panel layouts, whose renderer
/// viewport clips the label at the plot's edge (issue #776). The gutter is then
/// stored and drawn with yAxisGutterUsed / yAxisGutterNext, given the plain
/// view's 34 px as @c minimum: the same grow-at-once, shrink-past-slack rule.
inline double xAxisRightGutterNeeded(double labelWidth, double pad = 4.0)
{
    return 0.5 * std::max(0.0, labelWidth) + pad;
}

/// The left gutter to draw with: @p stored (what the labels last needed), never
/// under the default @p minimum and never over 40% of the viewport @p width, so a
/// window that narrows takes the axes back inside it.
inline double yAxisGutterUsed(double stored, double width, double minimum = 136.0)
{
    const double cap = std::max(minimum, 0.4 * width);
    return std::min(std::max(minimum, stored), cap);
}

/// The gutter to store after measuring the labels, or @p used when it is near
/// enough (it grows at once but shrinks only by more than @p slack, so the axes
/// do not flicker between two label widths).
inline double yAxisGutterNext(double used, double needed, double width, double minimum = 136.0,
                              double slack = 8.0)
{
    const double target = yAxisGutterUsed(needed, width, minimum);
    if (target > used + 0.5 || target < used - slack)
        return target;
    return used;
}

/// What one measuring pass of the axes decides about the two gutters.
struct WcsGutterStep
{
    double left{ 0.0 };    ///< the left gutter to draw with
    double right{ 0.0 };   ///< the right margin to draw with
    bool changed{ false }; ///< either one moved: the axes are drawn again, a panel's picture refitted
};

/// The two gutters after measuring the labels as drawn. The y labels (@p yLabelWidth, with the
/// title's @p titleThickness) set the left one; the x labels (@p xLabelWidth) set the right
/// one, which is measured only in the panel layouts (@p measureRight, #776) and otherwise stays
/// as it is (@p rightMinimum is the plain view's margin). A width of 0 (every label blank past a projection's edge) leaves
/// that gutter as it is, so the two are measured apart.
inline WcsGutterStep wcsGutterStep(double usedLeft, double yLabelWidth, double titleThickness,
                                   double usedRight, double xLabelWidth, double width,
                                   bool measureRight, double rightMinimum = 34.0)
{
    WcsGutterStep step;
    step.left = yLabelWidth > 0.0
            ? yAxisGutterNext(usedLeft, yAxisGutterNeeded(yLabelWidth, titleThickness), width)
            : usedLeft;
    step.right = measureRight && xLabelWidth > 0.0
            ? yAxisGutterNext(usedRight, xAxisRightGutterNeeded(xLabelWidth), width, rightMinimum)
            : usedRight;
    step.changed = step.left != usedLeft || step.right != usedRight;
    return step;
}

// ---- where the 2-D views of the cube window draw their axes (logical px from the picture) ----
// One set of numbers for the drawing (updateSliceWcsOverlay, updateMomentWcsOverlay,
// Pane2DView::updateOverlay) and for the plot block the layout centres (#846).
inline constexpr double kYTickGap = 10.0;        ///< y labels end this far left of the axis
inline constexpr double kYTitleOffset = 74.0;    ///< the rotated y title's centre, left of the axis
inline constexpr double kYLabelCharWidth = 7.5;  ///< what a y label's character is taken to be
inline constexpr double kYTitleHalf = 9.0;       ///< half the rotated title's thickness
inline constexpr double kXTickOffset = 18.0;     ///< x labels stand this far under the axis
inline constexpr double kXTitleOffset = 38.0;    ///< the x title's centre, under the axis
inline constexpr double kLabelHalfHeight = 9.0;  ///< half a tick label's height

/// What the axes draw beyond the picture's edges, in device pixels (@p dpr scales the logical
/// offsets above, as the overlays scale them), from the longest y label (@p yLabelChars, 0 when
/// not measured yet). The overlays measure the actors as placed once they have drawn
/// (CubeWcs::measureAxesReach); this estimate stands until then.
struct AxisReach
{
    double left{ 0.0 };
    double bottom{ 0.0 };
    double top{ 0.0 };
};

/// The reach of the axes drawn as the overlays above do: the y title where yAxisTitleX puts it
/// (it moves left for long labels; its clearance is in device pixels there, as here), or the
/// labels alone when the title is hidden (a squeezed axis column); the x title under its labels,
/// or the labels alone when it is hidden (a short pane above the channel bar); half a label
/// above the picture. No axes: nothing.
inline AxisReach axisReach(bool axesShown, int yLabelChars, bool yTitleShown, bool xTitleShown,
                           double dpr)
{
    AxisReach r;
    if (!axesShown)
        return r;
    const double labels = (kYTickGap + yLabelChars * kYLabelCharWidth) * dpr;
    if (yTitleShown) {
        const double titleCentre = std::max(kYTitleOffset * dpr, labels + 6.0 + 9.0);
        r.left = titleCentre + kYTitleHalf * dpr;
    } else {
        r.left = labels;
    }
    r.bottom = ((xTitleShown ? kXTitleOffset : kXTickOffset) + kLabelHalfHeight) * dpr;
    r.top = kLabelHalfHeight * dpr;
    return r;
}

/// Whether a newly measured reach differs from the kept one by more than a few pixels: a label
/// that lost a digit is not worth refitting the picture for.
inline bool axisReachMoved(const AxisReach &kept, const AxisReach &now, double slack = 3.0)
{
    return std::abs(now.left - kept.left) > slack || std::abs(now.bottom - kept.bottom) > slack
            || std::abs(now.top - kept.top) > slack;
}

}   // namespace visivo

#endif   // WCS_AXIS_TICKS_H
