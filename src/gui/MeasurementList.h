#ifndef MeasurementList_h
#define MeasurementList_h

// MeasurementList.h
// The rulers and angles drawn on an image (#884): what stays after the last
// click, how each is named in Session Data ("Ruler 1 · 20.5′"), and the arithmetic
// of an angle. The window draws them; this is the list it draws from, and the one
// source the rows of Session Data are written from.
//
// Points are in world coordinates (the full-resolution pixel frame the overlays
// share), so a measurement stays on the same sky position when the displayed
// image is decimated or reloaded at another level.
//
// Pure QtCore, header-only, so it is unit-tested without a window
// (tests/test_measurement_list.cpp).

#include "MeasurementStyle.h"

#include <QString>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace visivo::meas {

enum class Kind { Ruler, Angle };

/// Clicks a measurement of this kind takes: two ends, or the two arms and their vertex.
inline int pointsNeeded(Kind kind) { return kind == Kind::Ruler ? 2 : 3; }

inline QString kindName(Kind kind)
{
    return kind == Kind::Ruler ? QStringLiteral("Ruler") : QStringLiteral("Angle");
}

using Point = std::array<double, 2>;

struct Measurement
{
    int id{ 0 };            ///< never reused in a window: rows and actors are known by it
    Kind kind{ Kind::Ruler };
    int number{ 0 };        ///< the "1" of "Ruler 1": per kind, in the order they were made
    std::vector<Point> world;
    QString summary;        ///< "20.5′" or "91.2°": what the row shows after the name
    bool visible{ true };
    MeasurementStyle style;   ///< colour, width, line, label (#964); the default is today's look
};

/// "Ruler 1 · 20.5′".
inline QString rowText(const Measurement &m)
{
    const QString name = QStringLiteral("%1 %2").arg(kindName(m.kind)).arg(m.number);
    return m.summary.isEmpty() ? name : name + QStringLiteral(" · ") + m.summary;
}

/// The angle at @p b between the arms to @p a and @p c, in degrees [0, 180]; 0 when
/// an arm has no length.
inline double angleDegrees(const Point &a, const Point &b, const Point &c)
{
    const double bax = a[0] - b[0], bay = a[1] - b[1];
    const double bcx = c[0] - b[0], bcy = c[1] - b[1];
    const double magBA = std::sqrt(bax * bax + bay * bay);
    const double magBC = std::sqrt(bcx * bcx + bcy * bcy);
    if (!(magBA > 0.0) || !(magBC > 0.0))
        return 0.0;
    const double cosine = std::clamp((bax * bcx + bay * bcy) / (magBA * magBC), -1.0, 1.0);
    return std::acos(cosine) * 180.0 / 3.14159265358979323846;
}

inline QString angleSummary(double degrees)
{
    return QStringLiteral("%1°").arg(degrees, 0, 'f', 1);
}

/// What the ruler row shows: the sky distance when the image has a WCS
/// (@p angular, already in its unit), else the length in pixels.
inline QString rulerSummary(double pixels, const QString &angular)
{
    return angular.isEmpty() ? QStringLiteral("%1 px").arg(pixels, 0, 'f', 1) : angular;
}

/// The keys of the rows. A key is "meas:" and the id.
inline QString keyOf(int id) { return QStringLiteral("meas:%1").arg(id); }
inline bool isKey(const QString &key) { return key.startsWith(QStringLiteral("meas:")); }
/// The id of a measurement row's key; 0 when it is not one.
inline int idOfKey(const QString &key)
{
    if (!isKey(key))
        return 0;
    bool ok = false;
    const int id = key.mid(5).toInt(&ok);
    return ok && id > 0 ? id : 0;
}

/// Distance from @p p to the segment @p a-@p b.
inline double distanceToSegment(const Point &p, const Point &a, const Point &b)
{
    const double dx = b[0] - a[0], dy = b[1] - a[1];
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0.0 ? ((p[0] - a[0]) * dx + (p[1] - a[1]) * dy) / len2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::hypot(p[0] - (a[0] + t * dx), p[1] - (a[1] + t * dy));
}

/// The lines a measurement is drawn with: the ruler's one, the angle's two arms.
inline std::vector<std::pair<Point, Point>> segmentsOf(const Measurement &m)
{
    std::vector<std::pair<Point, Point>> out;
    for (std::size_t i = 0; i + 1 < m.world.size(); ++i)
        out.emplace_back(m.world[i], m.world[i + 1]);
    return out;
}

class MeasurementList
{
public:
    /// Adds a finished measurement; it takes the next free number of its kind.
    const Measurement &add(Kind kind, std::vector<Point> world, const QString &summary,
                           const MeasurementStyle &style = MeasurementStyle())
    {
        Measurement m;
        m.id = ++m_lastId;
        m.kind = kind;
        for (const Measurement &other : m_items)
            if (other.kind == kind)
                m.number = std::max(m.number, other.number);
        ++m.number;
        m.world = std::move(world);
        m.summary = summary;
        m.style = style;
        m_items.push_back(std::move(m));
        return m_items.back();
    }

    const Measurement *find(int id) const
    {
        for (const Measurement &m : m_items)
            if (m.id == id)
                return &m;
        return nullptr;
    }

    struct Near
    {
        int id{ 0 };           ///< 0: none
        double distance{ 0.0 };
    };

    /// The shown measurement whose line passes within @p tolerance of @p p (world), the nearest
    /// when several do, with its distance; id 0 when none. What a click on the image picks.
    Near nearest(const Point &p, double tolerance) const
    {
        Near best;
        double bestDistance = tolerance;
        for (const Measurement &m : m_items) {
            if (!m.visible)
                continue;
            for (const auto &[a, b] : segmentsOf(m)) {
                const double d = distanceToSegment(p, a, b);
                if (d <= bestDistance) {
                    bestDistance = d;
                    best = { m.id, d };
                }
            }
        }
        return best;
    }

    int idNear(const Point &p, double tolerance) const { return nearest(p, tolerance).id; }

    bool remove(int id)
    {
        const auto it = std::find_if(m_items.begin(), m_items.end(),
                                     [id](const Measurement &m) { return m.id == id; });
        if (it == m_items.end())
            return false;
        m_items.erase(it);
        return true;
    }

    bool setStyle(int id, const MeasurementStyle &style)
    {
        for (Measurement &m : m_items)
            if (m.id == id) {
                m.style = style;
                return true;
            }
        return false;
    }

    bool setVisible(int id, bool visible)
    {
        for (Measurement &m : m_items)
            if (m.id == id) {
                m.visible = visible;
                return true;
            }
        return false;
    }

    void clear() { m_items.clear(); }
    bool empty() const { return m_items.empty(); }
    int size() const { return static_cast<int>(m_items.size()); }
    const std::vector<Measurement> &items() const { return m_items; }

private:
    std::vector<Measurement> m_items;
    int m_lastId{ 0 };
};

}   // namespace visivo::meas

#endif   // MeasurementList_h
