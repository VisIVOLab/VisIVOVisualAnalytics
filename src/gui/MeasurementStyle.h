#ifndef MeasurementStyle_h
#define MeasurementStyle_h

// MeasurementStyle.h
// How a ruler or an angle looks (#964): colour, line width, line style, label size, bold and
// halo. Colour, width, line style and size are a region's style (RegionStyle: the same
// fields, edited by the same RegionStyleEditor), so a measurement adds only bold and halo of
// its label, as an annotation does. Plain values with no widget and no VTK, so the window,
// the list and the tests share them.
//
// A zero or empty field is "the window's own", today's look: an orange line 2 px wide, a
// yellow bold label of 14 px with a shadow. A custom colour is used for the line and the label
// both.

#include "RegionModel.h"

#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <array>

namespace visivo::meas {

inline constexpr int kDefaultFontSize = 14;        ///< px
inline constexpr double kDefaultLineWidth = 2.0;   ///< px
inline const QString kDefaultLineColourName = QStringLiteral("#ffa600");
inline const QString kDefaultLabelColourName = QStringLiteral("#ffd91a");

struct MeasurementStyle
{
    /// colour (empty: orange line, yellow label), lineWidth (0: default), lineStyle and
    /// labelSize (the label's font size; 0: default). showLabel is not used.
    visivo::regions::RegionStyle look;
    bool bold{ true };   ///< today's look
    bool halo{ true };   ///< today's look: the label has a shadow, so it reads on any image

    bool operator==(const MeasurementStyle &o) const
    {
        return look == o.look && bold == o.bold && halo == o.halo;
    }
};

inline QString lineColour(const MeasurementStyle &s)
{
    return s.look.color.isEmpty() ? kDefaultLineColourName : s.look.color;
}

inline QString labelColour(const MeasurementStyle &s)
{
    return s.look.color.isEmpty() ? kDefaultLabelColourName : s.look.color;
}

inline double lineWidth(const MeasurementStyle &s)
{
    return s.look.lineWidth > 0.0 ? s.look.lineWidth : kDefaultLineWidth;
}

inline int fontSize(const MeasurementStyle &s)
{
    return s.look.labelSize > 0 ? s.look.labelSize : kDefaultFontSize;
}

/// The dash and the gap of the line, in image pixels, when one screen pixel covers
/// @p imagePxPerPixel of them; {0, 0} for a solid line. VTK's OpenGL backend has no line
/// stipple, so the window cuts the line into dashes itself (dashPolyline), as it does for a
/// region's outline and an arrow, with the same lengths (dashLengths).
inline std::array<double, 2> dashesInImagePixels(const MeasurementStyle &s, double imagePxPerPixel)
{
    const auto d = visivo::regions::dashLengths(s.look.lineStyle, lineWidth(s));
    return { d[0] * imagePxPerPixel, d[1] * imagePxPerPixel };
}

/// The style as JSON: the region style's own keys (colour, width, style, label_size), then
/// bold and halo.
inline QJsonObject toJson(const MeasurementStyle &s)
{
    QJsonObject o = visivo::regions::styleToJson(s.look);
    o.remove(QStringLiteral("show_label"));
    o[QStringLiteral("bold")] = s.bold;
    o[QStringLiteral("halo")] = s.halo;
    return o;
}

/// A style from its JSON; every missing or malformed field keeps the default, so data from
/// before the style existed (an empty object) loads as today's look.
inline MeasurementStyle fromJson(const QJsonObject &o)
{
    MeasurementStyle s;
    s.look = visivo::regions::styleFromJson(o);
    s.look.showLabel = false;
    s.bold = o.value(QStringLiteral("bold")).toBool(true);
    s.halo = o.value(QStringLiteral("halo")).toBool(true);
    return s;
}

}   // namespace visivo::meas

#endif   // MeasurementStyle_h
