#ifndef CubeWcsUtil_h
#define CubeWcsUtil_h

// Shared WCS-axis / celestial-coordinate formatting helpers, identical between
// the cube and image viewers (deduplicated). Free functions, no class state.

#include "WcsAxisTicks.h"

#include <QMargins>
#include <QString>
#include <array>
#include <limits>
#include <vector>

// Forward declaration only: the header is also read by the test build, which
// has no VTK (it uses the QString helpers below).
template <class T>
class vtkSmartPointer;
class vtkActor2D;
class vtkAxisActor2D;
class vtkRenderer;
class vtkTextActor;
class vtkTextProperty;

namespace CubeWcs {

/// Where a tool's hint may stand (ViewHintLabel) over a view @p sizePx device pixels large, as
/// insets from its edges in logical pixels: left to the y axis, top to the upper end of it, and
/// right to the colour bar's room (@p rightPx, the gutter), not to the x axis' end, which draws
/// in with a zoomed-out picture (#1093). The bottom is not measured.
QMargins axisMargins(vtkAxisActor2D *xAxis, vtkAxisActor2D *yAxis, const int sizePx[2],
                     double rightPx, double dpr);
/// The top inset alone: from the view's top edge to the upper end of the y axis.
int axisTopMargin(vtkAxisActor2D *yAxis, int heightPx, double dpr);

/// @p inViewport counts the end points from the corner of the viewport the axis is
/// drawn in rather than of the window: the same for a renderer that fills the
/// window, and right for one of several panels (an image window's).
void configureAxisActor(vtkAxisActor2D *axis, double x1, double y1, double x2, double y2,
                        bool inViewport = false);
/// Puts a 2-D actor at pixel (@p x, @p y) of the viewport it is drawn in, counted
/// from that viewport's lower left corner. SetDisplayPosition counts from the
/// WINDOW's, which is the same only while one renderer fills the window.
void placeInViewport(vtkActor2D *actor, int x, int y);
void configureTickLabelActor(vtkTextActor *actor, bool rightAligned);
/// A backing in the colour of @p renderer's background behind an axis label or title:
/// unseen on the empty view, and it keeps the text legible where a zoomed image lies under
/// the axes. The same for the image window and the cube's 2-D panes.
void backAxisText(vtkTextActor *actor, vtkRenderer *renderer);
void configureVerticalAxisTitle(vtkAxisActor2D *axis);
/// Draw only the x tick labels that fit side by side: measures the labels as
/// they are drawn (their text already set), picks every k-th one
/// (visivo::tickLabelStride) and hides the rest. @p axisPx is the x axis' length
/// in display pixels, @p dpr scales the gap kept between labels. @p skipFirst
/// also hides the leftmost one, where the viewers that put the bottom y label in
/// the corner leave it out; it is hidden too when it would meet the last one.
/// Shared by every 2-D viewer's overlay.
void thinXTickLabels(vtkRenderer *renderer,
                     const std::vector<vtkSmartPointer<vtkTextActor>> &labels, double axisPx,
                     double dpr, bool skipFirst);
/// The y axis' counterpart: hides the labels (those shown) that would stand on their
/// neighbours on an axis @p axisPx tall (visivo::yTickLabelStride) and returns the stride kept,
/// 0 for none. @p bottomLifted: the lowest label sits on the x axis instead of across it, so the
/// pair above it needs that much more room. Shared by every 2-D viewer's overlay (#1079).
int thinYTickLabels(vtkRenderer *renderer,
                    const std::vector<vtkSmartPointer<vtkTextActor>> &labels, double axisPx,
                    double dpr, bool bottomLifted = false);
/// What the axes draw beyond the picture, read from the text actors as they are placed (their
/// display position and bounding box, in device pixels): the far edge of the y labels and
/// title to the left of @p axisX, the lowest edge of the x labels and title under
/// @p bottomMargin, the highest edge of the y labels over @p yTop. Hidden actors count for
/// nothing. The plot block of a 2-D pane is centred on this (#846).
visivo::AxisReach measureAxesReach(vtkRenderer *renderer,
                                   const std::vector<vtkSmartPointer<vtkTextActor>> &xTicks,
                                   const std::vector<vtkSmartPointer<vtkTextActor>> &yTicks,
                                   vtkTextActor *xTitle, vtkTextActor *yTitle, double axisX,
                                   double bottomMargin, double yTop);
/// Point a VTK text property at the app's bundled Lato (extracted from resources to
/// a cache file) so the 2-D overlays share the UI font, not VTK's default (§3.0c #8).
/// VTK ignores SetBold for a font file, so this picks Lato Bold when the property is bold
/// at the time of the call: call it after SetBold, and again whenever bold is toggled.
void applyOverlayFont(vtkTextProperty *tp);
/// A sexagesimal coordinate. @p axisSpan, the degrees a five-tick axis spans, sets the
/// decimals so that neighbouring ticks differ; unknown (≤ 0, a readout) keeps the usual ones.
QString formatCelestialCoordinate(int frame, int axis, double value, double axisSpan = -1.0);
QString upperCtype(const QString &value);
/// The libwcs system (WCS_J2000, WCS_B1950, WCS_GALACTIC, WCS_ECLIPTIC) of a
/// celestial frame; -1 for none. ICRS reads as J2000 (the libwcs conversions do
/// not tell them apart), FK4 as B1950.
int wcsSystemOf(visivo::SkyFrame frame);
/// The native celestial system of an image from its CTYPE pair and RADESYS /
/// EQUINOX (see visivo::skyFrameFromHeader); -1 when the axes are not on the sky.
int inferCelestialFrameFromCtypePair(const std::array<QString, 3> &ctype,
                                     const QString &radesys = QString(),
                                     double equinox = std::numeric_limits<double>::quiet_NaN());
bool axisHasAnyMetadata(const QString &ctype, const QString &cunit, double crval, double crpix, double cdelt);
bool axisHasLinearWcs(const QString &ctype, double crval, double crpix, double cdelt);
bool isCelestialLikeAxis(const QString &ctypeRaw);

/// An axis of space in length units, not of the sky and not a spectrum: the X, Y
/// and Z every simulation export writes (PLUTO runs, VBT fields). The Sanity
/// check must not take such a third axis for an ambiguous spectral one.
inline bool isLinearSpatialAxis(const QString &ctypeRaw)
{
    const QString ctype = ctypeRaw.trimmed().toUpper();
    return ctype == QLatin1String("X") || ctype == QLatin1String("Y")
            || ctype == QLatin1String("Z");
}

}  // namespace CubeWcs

#endif  // CubeWcsUtil_h
