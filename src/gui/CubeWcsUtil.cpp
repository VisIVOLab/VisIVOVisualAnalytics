#include "CubeWcsUtil.h"

#include "WcsAxisTicks.h"
#include "wcs.h"  // libwcs: ra2str / dec2str / WCS_J2000 / WCS_GALACTIC / WCS_ECLIPTIC

#include <vtkActor2D.h>
#include <vtkAxisActor2D.h>
#include <vtkCoordinate.h>
#include <vtkProperty2D.h>
#include <vtkRenderer.h>
#include <vtkSmartPointer.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QString>
#include <array>
#include <string>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;

namespace CubeWcs {

namespace {
// VTK renders text with its own font engine; its default (Arial-ish, faintly
// serif at small sizes) makes the 2-D overlays read as a different application
// from the Qt UI. Point VTK at the app's bundled Lato — but VTK wants a filesystem
// path, and our fonts live in the Qt resource bundle, so extract it once into the
// cache directory (§3.0c #8). No mono .ttf is bundled; Lato is the UI font.
const char *overlayFontFile(bool bold)
{
    // VTK ignores SetBold for a font file, so the bold weight is a file of its own.
    const auto extract = [](const QString &name) -> std::string {
        const QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        if (cacheDir.isEmpty())
            return {};
        QDir().mkpath(cacheDir);
        const QString dest = cacheDir + u"/visivo-overlay-"_s + name;
        if (!QFile::exists(dest)) {
            QFile src(u":/fonts/"_s + name);
            if (!src.copy(dest))
                return {};
            QFile::setPermissions(dest, QFile::ReadOwner | QFile::WriteOwner);
        }
        return dest.toStdString();
    };
    static const std::string regular = extract(u"Lato-Regular.ttf"_s);
    static const std::string boldFile = extract(u"Lato-Bold.ttf"_s);
    return (bold && !boldFile.empty() ? boldFile : regular).c_str();
}
}  // namespace

void applyOverlayFont(vtkTextProperty *tp)
{
    if (!tp)
        return;
    const char *ff = overlayFontFile(tp->GetBold() != 0);
    if (ff && ff[0]) {
        tp->SetFontFamily(VTK_FONT_FILE);
        tp->SetFontFile(ff);
    }
}

void placeInViewport(vtkActor2D *actor, int x, int y)
{
    vtkCoordinate *position = actor->GetPositionCoordinate();
    position->SetCoordinateSystemToViewport();
    position->SetValue(x, y);
}

QMargins axisMargins(vtkAxisActor2D *xAxis, vtkAxisActor2D *yAxis, const int sizePx[2],
                     double dpr)
{
    const double left = xAxis->GetPoint1()[0];
    const double right = xAxis->GetPoint2()[0];
    return QMargins(int(std::max(0.0, left) / dpr), axisTopMargin(yAxis, sizePx[1], dpr),
                    int(std::max(0.0, sizePx[0] - right) / dpr), 0);
}

int axisTopMargin(vtkAxisActor2D *yAxis, int heightPx, double dpr)
{
    return int(std::max(0.0, heightPx - yAxis->GetPoint1()[1]) / dpr);
}

void configureAxisActor(vtkAxisActor2D *axis, double x1, double y1, double x2, double y2,
                        bool inViewport)
{
    if (inViewport) {
        axis->GetPoint1Coordinate()->SetCoordinateSystemToViewport();
        axis->GetPoint2Coordinate()->SetCoordinateSystemToViewport();
    } else {
        axis->GetPoint1Coordinate()->SetCoordinateSystemToDisplay();
        axis->GetPoint2Coordinate()->SetCoordinateSystemToDisplay();
    }
    axis->GetPoint1Coordinate()->SetValue(x1, y1);
    axis->GetPoint2Coordinate()->SetValue(x2, y2);
    // Five ticks evenly spaced, where every caller writes its five labels
    // (t = 0, 1/4, … 1). AdjustLabels moved the ticks to round values of the
    // axis range, so each label stood beside its tick, not on it (#516).
    axis->SetNumberOfLabels(5);
    axis->AdjustLabelsOff();
    axis->SetLabelFormat("%-#6.4g");
    axis->SetFontFactor(0.6);
    axis->SetTickLength(6);
    axis->AxisVisibilityOn();
    axis->TickVisibilityOn();
    axis->LabelVisibilityOn();
    axis->TitleVisibilityOn();
    axis->GetProperty()->SetColor(1., 1., 1.);
    axis->GetLabelTextProperty()->SetColor(1., 1., 1.);
    axis->GetTitleTextProperty()->SetColor(1., 1., 1.);
    axis->GetLabelTextProperty()->SetFontSize(14);
    axis->GetTitleTextProperty()->SetFontSize(16);
    applyOverlayFont(axis->GetLabelTextProperty());
    applyOverlayFont(axis->GetTitleTextProperty());
}

void thinXTickLabels(vtkRenderer *renderer,
                     const std::vector<vtkSmartPointer<vtkTextActor>> &labels, double axisPx,
                     double dpr, bool skipFirst)
{
    const int intervals = static_cast<int>(labels.size()) - 1;
    double widest = 0.0;
    for (const auto &label : labels) {
        if (!label)
            continue;
        double bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
        label->GetBoundingBox(renderer, bbox);   // width as drawn (font, HiDPI, digits)
        widest = std::max(widest, bbox[1] - bbox[0]);
    }
    const int stride = visivo::tickLabelStride(axisPx, widest, 10.0 * dpr, intervals);
    const bool hideFirst = skipFirst || !visivo::xTickEndsFit(axisPx, widest, 10.0 * dpr);
    for (int i = 0; i <= intervals; ++i) {
        const auto &label = labels[static_cast<std::size_t>(i)];
        if (!label)
            continue;
        label->SetVisibility(!(hideFirst && i == 0) && i % stride == 0);
        if (visivo::xTickLabelEndsAtTick(i, intervals))
            label->GetTextProperty()->SetJustificationToRight();
        else
            label->GetTextProperty()->SetJustificationToCentered();
    }
}

int thinYTickLabels(vtkRenderer *renderer,
                    const std::vector<vtkSmartPointer<vtkTextActor>> &labels, double axisPx,
                    double dpr, bool bottomLifted)
{
    double tallest = 0.0;
    for (const auto &label : labels) {
        if (!label || !label->GetVisibility())
            continue;
        double bbox[4] = { 0.0, 0.0, 0.0, 0.0 };
        label->GetBoundingBox(renderer, bbox);
        tallest = std::max(tallest, bbox[3] - bbox[2]);
    }
    const double lift = bottomLifted ? 0.5 * tallest + 2.0 * dpr : 0.0;
    const int stride = visivo::yTickLabelStride(axisPx, tallest, 4.0 * dpr + lift,
                                                static_cast<int>(labels.size()) - 1);
    // Only labels already shown: a blank or switched-off one stays as it is.
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (labels[i] && labels[i]->GetVisibility())
            labels[i]->SetVisibility(stride > 0 && static_cast<int>(i) % stride == 0);
    }
    return stride;
}

visivo::AxisReach measureAxesReach(vtkRenderer *renderer,
                                   const std::vector<vtkSmartPointer<vtkTextActor>> &xTicks,
                                   const std::vector<vtkSmartPointer<vtkTextActor>> &yTicks,
                                   vtkTextActor *xTitle, vtkTextActor *yTitle, double axisX,
                                   double bottomMargin, double yTop)
{
    visivo::AxisReach r;
    if (!renderer)
        return r;
    // A text actor's box is relative to its own position.
    const auto box = [renderer](vtkTextActor *a, double out[4]) {
        if (!a || !a->GetVisibility())
            return false;
        a->GetBoundingBox(renderer, out);
        if (!(out[1] > out[0]) || !(out[3] > out[2]))
            return false;
        const double *p = a->GetPositionCoordinate()->GetValue();
        out[0] += p[0];
        out[1] += p[0];
        out[2] += p[1];
        out[3] += p[1];
        return true;
    };
    double b[4];
    const auto leftOf = [&](vtkTextActor *a) {
        if (box(a, b))
            r.left = std::max(r.left, axisX - b[0]);
    };
    for (const auto &tick : yTicks) {
        leftOf(tick);
        if (box(tick, b))
            r.top = std::max(r.top, b[3] - yTop);
    }
    leftOf(yTitle);
    for (const auto &tick : xTicks)
        if (box(tick, b))
            r.bottom = std::max(r.bottom, bottomMargin - b[2]);
    if (box(xTitle, b))
        r.bottom = std::max(r.bottom, bottomMargin - b[2]);
    return r;
}

void configureTickLabelActor(vtkTextActor *actor, bool rightAligned)
{
    actor->GetTextProperty()->SetColor(1., 1., 1.);
    actor->GetTextProperty()->SetFontSize(12);
    actor->GetTextProperty()->SetVerticalJustificationToCentered();
    if (rightAligned) {
        actor->GetTextProperty()->SetJustificationToRight();
    } else {
        actor->GetTextProperty()->SetJustificationToCentered();
    }
    applyOverlayFont(actor->GetTextProperty());
}

void backAxisText(vtkTextActor *actor, vtkRenderer *renderer)
{
    if (!actor || !renderer)
        return;
    double background[3];
    renderer->GetBackground(background);
    actor->GetTextProperty()->SetBackgroundColor(background);
    actor->GetTextProperty()->SetBackgroundOpacity(0.75);
}

void configureVerticalAxisTitle(vtkAxisActor2D *axis)
{
    auto *titleProp = axis->GetTitleTextProperty();
    titleProp->SetOrientation(90.);
    titleProp->SetJustificationToCentered();
    titleProp->SetVerticalJustificationToCentered();
    titleProp->SetColor(1., 1., 1.);
    titleProp->SetFontSize(14);
    applyOverlayFont(titleProp);
    axis->SetTitlePosition(0.5);
}

QString formatCelestialCoordinate(int frame, int axis, double value, double axisSpan)
{
    char buffer[64] = { 0 };
    if (frame == WCS_J2000 && axis == 0) {
        ra2str(buffer, sizeof(buffer), value,
               visivo::sexagesimalTickDecimals(axisSpan, 240.0, 1));
    } else {
        dec2str(buffer, sizeof(buffer), value,
                visivo::sexagesimalTickDecimals(axisSpan, 3600.0, axis == 0 ? 1 : 0));
    }
    return QString::fromLatin1(buffer).trimmed();
}

QString upperCtype(const QString &value)
{
    return value.trimmed().toUpper();
}

int wcsSystemOf(visivo::SkyFrame frame)
{
    switch (frame) {
    case visivo::SkyFrame::Icrs:
    case visivo::SkyFrame::Fk5:
        return WCS_J2000;
    case visivo::SkyFrame::Fk4:
    case visivo::SkyFrame::Fk4NoE:   // never converted (skyFrameConvertible)
        return WCS_B1950;
    case visivo::SkyFrame::Galactic:
        return WCS_GALACTIC;
    case visivo::SkyFrame::Ecliptic:
        return WCS_ECLIPTIC;
    case visivo::SkyFrame::None:
        break;
    }
    return -1;
}

int inferCelestialFrameFromCtypePair(const std::array<QString, 3> &ctype, const QString &radesys,
                                     double equinox)
{
    return wcsSystemOf(visivo::skyFrameFromHeader(ctype[0], ctype[1], radesys, equinox));
}

bool axisHasAnyMetadata(const QString &ctype, const QString &cunit, double crval, double crpix, double cdelt)
{
    return !ctype.trimmed().isEmpty() || !cunit.trimmed().isEmpty() || std::isfinite(crval)
            || std::isfinite(crpix) || std::isfinite(cdelt);
}

bool axisHasLinearWcs(const QString &ctype, double crval, double crpix, double cdelt)
{
    return !ctype.trimmed().isEmpty() && std::isfinite(crval) && std::isfinite(crpix)
            && std::isfinite(cdelt) && std::abs(cdelt) > 1e-12;
}

bool isCelestialLikeAxis(const QString &ctypeRaw)
{
    const QString ctype = ctypeRaw.trimmed().toUpper();
    return ctype.startsWith(u"RA"_s) || ctype.startsWith(u"DEC"_s) || ctype.startsWith(u"GLON"_s)
            || ctype.startsWith(u"GLAT"_s) || ctype.startsWith(u"ELON"_s)
            || ctype.startsWith(u"ELAT"_s);
}

}  // namespace CubeWcs
