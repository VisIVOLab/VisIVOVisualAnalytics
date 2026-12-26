#include "RaytraceOverlay.h"

#include "CameraFraming.h"
#include "ColourBarTicks.h"
#include "app/PointTableDisplay.h"
#include "ParticleFrame.h"
#include "ColourBarLayout.h"
#include "VolumeColorbar.h"

#include <QFont>
#include <QFontMetrics>
#include <QJsonArray>
#include <QLinearGradient>
#include <QMatrix4x4>
#include <QPainter>
#include <QPainterPath>
#include <QRectF>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;

namespace visivo {

namespace {

QVector3D vec(const QJsonObject &o, const QString &key)
{
    const QJsonArray a = o.value(key).toArray();
    return { float(a.at(0).toDouble()), float(a.at(1).toDouble()), float(a.at(2).toDouble()) };
}

/// The box's twelve edges, projected as the renderer projects (its camera:
/// particle_raytrace.project, ParticleGLView).
void paintBox(QPainter &p, const QRectF &target, const QJsonObject &table,
              const RaytraceOverlay &o)
{
    // Box and camera about the box's centre, shifted in double: in float a
    // box 1e9 from 0 and 2 wide is a point (issue #208).
    const ParticleFrame centred = ParticleFrame::centredOn(o.bounds);
    const QJsonObject camera = centred.localCamera(table);
    const QVector3D pos = vec(camera, u"position"_s), fp = vec(camera, u"focal_point"_s);
    const double angle = camera.value(u"view_angle"_s).toDouble(30.0);
    const double dist = std::max(1e-30, double((fp - pos).length()));
    const bool parallel = o.parallel || camera.value(u"parallel"_s).toBool();
    const double half = camera.value(u"parallel"_s).toBool()
            ? camera.value(u"parallel_scale"_s).toDouble(1.0)
            : dist * std::tan(angle * M_PI / 360.0);
    QMatrix4x4 view;
    view.lookAt(pos, fp, vec(camera, u"view_up"_s));
    QMatrix4x4 proj;
    const double aspect = target.width() / std::max(1.0, target.height());
    if (parallel)
        proj.ortho(float(-half * aspect), float(half * aspect), float(-half), float(half), 0.0f,
                   float(1e6 * dist));
    else
        proj.perspective(float(angle), float(aspect), float(1e-4 * dist), float(1e6 * dist));
    const QMatrix4x4 m = proj * view;
    const std::array<double, 6> b = centred.toLocal(o.bounds);
    std::array<QVector4D, 8> corners;
    for (int i = 0; i < 8; ++i)
        corners[i] = m * QVector4D(float(b[(i & 1) ? 1 : 0]), float(b[(i & 2) ? 3 : 2]),
                                   float(b[(i & 4) ? 5 : 4]), 1.0f);
    const auto toPixel = [&](const QVector4D &c) {
        return QPointF(target.left() + (c.x() / c.w() + 1.0) / 2.0 * target.width(),
                       target.top()
                               + (1.0 - o.axisFromBottom - c.y() / c.w() / 2.0) * target.height());
    };
    QPen pen(QColor(200, 210, 225, 170));
    pen.setWidthF(std::max(1.0, target.height() / 900.0));
    p.setPen(pen);
    for (int i = 0; i < 8; ++i)
        for (int bit : { 1, 2, 4 }) {
            const int j = i | bit;
            if (j == i)
                continue;
            // An edge reaching behind the camera is left out.
            if (corners[i].w() <= 0 || corners[j].w() <= 0)
                continue;
            p.drawLine(toPixel(corners[i]), toPixel(corners[j]));
        }
}

/// The X, Y, Z triad of the raster views' orientation marker (a vtkAxesActor as it comes, in
/// VTK's default corner viewport), painted: line shafts, cone tips, captions, VTK's colours.
void paintAxes(QPainter &p, const QRectF &target, const QJsonObject &table,
               const RaytraceOverlay &o)
{
    const auto camera = framing::cameraFromJson(table);
    if (!camera)
        return;
    const std::array<double, 3> direction{ camera->focal[0] - camera->position[0],
                                           camera->focal[1] - camera->position[1],
                                           camera->focal[2] - camera->position[2] };
    const QRectF corner(target.left(), target.bottom() - 0.2 * target.height(),
                        0.2 * target.width(), 0.2 * target.height());
    const auto at = [&](const std::array<double, 3> &point) {
        const framing::MarkerPoint m = framing::markerPoint(
                direction, camera->viewUp, point, corner.width(), corner.height());
        return QPointF(corner.center().x() + m.x, corner.center().y() - m.y);
    };
    // The axis pointing away first, so the nearer ones cover it.
    std::array<std::pair<double, int>, 3> order;
    for (int axis = 0; axis < 3; ++axis) {
        std::array<double, 3> tip{};
        tip[axis] = 1.0;
        order[axis] = { framing::markerPoint(direction, camera->viewUp, tip, 1.0, 1.0).towards,
                        axis };
    }
    std::sort(order.begin(), order.end());

    QFont font(u"Arial"_s);
    font.setPixelSize(std::max(8, int(std::lround(0.08 * corner.height()))));
    font.setBold(true);
    font.setItalic(true);
    for (const auto &[towards, axis] : order) {
        const QColor colour(axis == 0 ? 255 : 0, axis == 1 ? 255 : 0, axis == 2 ? 255 : 0);
        const auto along = [&, axis = axis](double length, double angle, double radius) {
            std::array<double, 3> point{};
            point[axis] = length;
            point[(axis + 1) % 3] = radius * std::cos(angle);
            point[(axis + 2) % 3] = radius * std::sin(angle);
            return at(point);
        };
        p.setPen(QPen(colour, 0));
        p.drawLine(along(0.0, 0.0, 0.0), along(0.8, 0.0, 0.0));
        // The cone: the last fifth of the axis, its base circle filled with each side.
        constexpr int kSides = 16;
        constexpr double kRadius = 0.08;
        p.setPen(Qt::NoPen);
        p.setBrush(colour);
        QPolygonF base;
        for (int i = 0; i < kSides; ++i) {
            const double a = 2.0 * framing::kPi * i / kSides;
            const double b = 2.0 * framing::kPi * (i + 1) / kSides;
            base << along(0.8, a, kRadius);
            const QPointF side[] = { along(1.0, 0.0, 0.0), along(0.8, a, kRadius),
                                     along(0.8, b, kRadius) };
            p.drawPolygon(side, 3);
        }
        p.setBrush(colour.darker(150));
        if (towards < 0.0)   // the base faces the viewer
            p.drawPolygon(base);
        // Up and to the right of the tip, clear of the cone.
        const QPointF label = along(1.0, 0.0, 0.0)
                + QPointF(0.03 * corner.height(), -0.03 * corner.height());
        p.setFont(font);
        p.setPen(QColor(0, 0, 0, 160));
        p.drawText(label + QPointF(1.0, 1.0), QString(QChar(u'X' + axis)));
        p.setPen(Qt::white);
        p.drawText(label, QString(QChar(u'X' + axis)));
    }
}

/// The bar as the 3-D view's own (VolumeColorbar): the same place, size and
/// type, so it does not change with the style; a still larger than the view
/// draws it larger by the same factor. Over the picture only for an overlay
/// whose bar is not outside.
void paintBar(QPainter &p, const QRectF &target, const RaytraceOverlay &o)
{
    const std::optional<VolumeColorbar::Look> look = raytraceBarLook(o);
    if (!look)
        return;
    const double s = std::max(0.1, o.scale);
    const QFont &font = o.font;
    p.save();
    p.setFont(font);
    p.translate(target.topLeft());
    p.scale(s, s);
    const QFontMetrics fm(font, p.device());
    const QSize host(int(std::lround(target.width() / s)), int(std::lround(target.height() / s)));
    VolumeColorbar::paint(p, VolumeColorbar::placement(host, fm, *look), fm, *look);
    p.restore();
}

/// The text of the frame's stamp with a dark edge, so it reads over bright gas
/// as over the dark of space.
void paintOutlined(QPainter &p, const QPointF &baseline, const QString &text, const QFont &font)
{
    QPainterPath path;
    path.addText(baseline, font, text);
    p.setPen(QPen(QColor(0, 0, 0, 190), std::max(1.0, font.pixelSize() / 12.0), Qt::SolidLine,
                  Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(245, 247, 250));
    p.drawPath(path);
}

/// The title and the date at the top left, the scale bar at the bottom left,
/// sized by the picture's height so a 4K frame reads as a 1080p one.
void paintStamp(QPainter &p, const QRectF &target, const QJsonObject &camera,
                const RaytraceOverlay &o)
{
    const stamp::FrameStamp &s = o.stamp;
    const bool hasText = !s.title.isEmpty() || !s.date.isEmpty();
    if (!hasText && !s.scaleBar)
        return;
    const double unit = std::max(8.0, target.height() / 36.0);
    QFont font = o.font;
    font.setPixelSize(static_cast<int>(std::lround(unit)));
    font.setBold(true);
    const double margin = unit * 0.9;
    double y = target.top() + margin + unit;
    for (const QString &line : { s.title, s.date }) {
        if (line.isEmpty())
            continue;
        paintOutlined(p, QPointF(target.left() + margin, y), line, font);
        y += unit * 1.35;
    }
    if (!s.scaleBar || !(s.kpcPerUnit > 0.0))
        return;
    const auto cam = framing::cameraFromJson(camera);
    if (!cam)
        return;
    const stamp::ScaleBar bar = stamp::scaleBar(stamp::viewHeight(*cam), s.kpcPerUnit,
                                                static_cast<int>(std::lround(target.height())));
    if (!bar.valid)
        return;
    const double thickness = std::max(2.0, unit / 6.0);
    const double left = target.left() + margin;
    const double base = target.bottom() - margin - unit * 1.4;
    // The bar with its two ends, and its length above it.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, 190));
    p.drawRect(QRectF(left - thickness * 0.5, base - thickness * 1.5, bar.pixels + thickness,
                      thickness * 4.0));
    p.setBrush(QColor(245, 247, 250));
    p.drawRect(QRectF(left, base, bar.pixels, thickness));
    p.drawRect(QRectF(left, base - thickness, thickness, thickness * 3.0));
    p.drawRect(QRectF(left + bar.pixels - thickness, base - thickness, thickness, thickness * 3.0));
    paintOutlined(p, QPointF(left, base - unit * 0.4), bar.label, font);
}

} // namespace

void paintRaytraceOverlay(QPainter &painter, const QRectF &target, const QJsonObject &camera,
                          const RaytraceOverlay &overlay)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    painter.setClipRect(target);
    if (overlay.box && overlay.hasBounds && !camera.isEmpty())
        paintBox(painter, target, camera, overlay);
    if (overlay.axes && !camera.isEmpty())
        paintAxes(painter, target, camera, overlay);
    if (overlay.colourbar && overlay.hasBar && !overlay.barOutside)
        paintBar(painter, target, overlay);
    paintStamp(painter, target, camera, overlay);
    painter.restore();
}

std::optional<VolumeColorbar::Look> raytraceBarLook(const RaytraceOverlay &o)
{
    VolumeColorbar::Look look;
    if (!o.hasBar || o.lut.empty() || !(o.hi > o.lo)) {
        // No bar (a single colour, a map still being graded): the note alone, so the view
        // still says how its particles are drawn (#732), in the same strip as a bar.
        if (o.note.isEmpty())
            return std::nullopt;
        look.note = o.note;
        return look;
    }
    look.colours.reserve(int(o.lut.size()));
    for (const QVector3D &c : o.lut)
        look.colours << QColor::fromRgbF(std::clamp(c.x(), 0.0f, 1.0f),
                                         std::clamp(c.y(), 0.0f, 1.0f),
                                         std::clamp(c.z(), 0.0f, 1.0f));
    const bool log = o.log && o.lo > 0;
    if (o.constant) {
        // A column that does not vary: the colour its points have and its one
        // value, not the range made around it (#563); as the 3-D view's bar.
        const double f = visivo::pointtable::fractionAlong(*o.constant, o.lo, o.hi, log);
        const QColor colour = look.colours.value(
                int(std::lround(f * double(look.colours.size() - 1))));
        look.colours = QVector<QColor>(256, colour);
        look.ticks << qMakePair(0.5, visivo::tickLabels({ *o.constant }).value(0));
        look.title = visivo::pointtable::constantBarTitle(o.title);
    } else {
        const auto value = [&](double f) {
            return log ? o.lo * std::pow(o.hi / o.lo, f) : o.lo + (o.hi - o.lo) * f;
        };
        // Labelled as the 3-D view's: the same five places, repeats left out.
        look.ticks = visivo::colourbar::scaleTicks(value);
        look.title = o.title;
    }
    look.note = o.note;
    return look;
}

QImage withBarStrip(const QImage &image, const RaytraceOverlay &overlay, const QColor &background)
{
    if (!overlay.colourbar || !overlay.barOutside)
        return image;
    std::optional<VolumeColorbar::Look> look = raytraceBarLook(overlay);
    if (!look)
        return image;
    const double s = std::max(0.1, overlay.scale);
    QFont font = overlay.font;
    const QFontMetrics fm(font);
    // The strip as narrow as it was in the view (VolumeColorbar::stripFormFor): the picture's own
    // width cannot say, as the strip took its share of the view.
    const auto form = VolumeColorbar::stripFormFor(fm, *look, overlay.stripViewWidth);
    if (form == colourbar::StripForm::Hidden)
        return image;
    *look = VolumeColorbar::inForm(*look, form);
    // The strip as the view's column: the bar's width, in the picture's scale.
    const int width = VolumeColorbar::widthFor(fm, *look);
    const int logicalStrip = look->slim ? colourbar::slimColumnWidth({ width })
                                        : colourbar::columnWidth({ width });
    // Even, so a movie of these frames keeps the even width its encoder needs.
    const int strip = (int(std::lround(logicalStrip * s)) + 1) & ~1;
    QImage out(image.width() + strip, image.height(), QImage::Format_RGB32);
    out.fill(background);
    QPainter painter(&out);
    painter.drawImage(0, 0, image);
    painter.translate(image.width(), 0);
    painter.scale(s, s);
    painter.setFont(font);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);
    const QFontMetrics scaled(font, painter.device());
    const QSize host(logicalStrip, int(std::lround(image.height() / s)));
    VolumeColorbar::Look drawn = *look;
    drawn.background = background;
    VolumeColorbar::paint(painter, VolumeColorbar::placement(host, scaled, drawn), scaled, drawn);
    return out;
}

} // namespace visivo
