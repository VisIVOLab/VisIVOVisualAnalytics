#ifndef ImageFitRegions_h
#define ImageFitRegions_h

// ImageFitRegions.h
// How the image fit (issue #493) uses a window's region list, as pure QtCore
// logic that the unit tests can exercise (tests/test_image_fit_request.cpp):
//
//   * the fit region is the selected region that has an area;
//   * components can be started from the point regions the user clicked with
//     the ordinary Point tool;
//   * a fitted component is drawn as an ELLIPSE REGION tagged with its run, in
//     the list every viewer already draws. A run replaces its own untagged-by-
//     the-user ellipses; "Keep as regions" removes the tag, which is all
//     turning a fit into regions means. No second drawing mechanism exists.

#include "RegionModel.h"
#include "app/ImageFitRequest.h"

#include <QJsonObject>
#include <QList>
#include <QString>

#include <cmath>
#include <vector>

namespace visivo::imagefit {

/// Property that marks a region as the drawing of component fit run N.
inline QString runTagKey() { return QStringLiteral("image_fit_run"); }

inline int runOf(const regions::Region &r)
{
    const QJsonValue v = r.props.value(runTagKey());
    return v.isDouble() ? v.toInt() : 0;
}

/// The selected region when it can be fitted on: it has an area, and is not
/// one of the fit's own ellipses (fitting inside last run's ellipse would
/// chase the model).
inline const regions::Region *fitRegionOf(const regions::RegionList &list)
{
    const regions::Region *r = list.selectedVisible();
    if (!r || !regions::hasArea(r->shape) || runOf(*r) != 0)
        return nullptr;
    // A point is one pixel, not a place to fit; the rings are holes.
    if (r->shape == regions::Shape::Point || r->shape == regions::Shape::Annulus
        || r->shape == regions::Shape::EllipseAnnulus
        || r->shape == regions::Shape::BoxAnnulus || regions::isBackground(*r))
        return nullptr;
    return r;
}

/// A component to start from at every drawn point region (not a fit's own).
inline QList<Guess> guessesFromPointRegions(const regions::RegionList &list)
{
    QList<Guess> out;
    for (const regions::Region &r : list.regions()) {
        if (r.shape != regions::Shape::Point || !r.visible || runOf(r) != 0)
            continue;
        Guess g;
        g.x = r.center[0];
        g.y = r.center[1];
        out.append(g);
        if (out.size() >= kMaxComponents)
            break;
    }
    return out;
}

/// The ellipse that draws a fitted component: FWHM contour, so its semi-axes
/// are half the FWHM along and across the position angle.
inline regions::Region ellipseRegion(const Component &c, int run, int index)
{
    regions::Region r;
    r.shape = regions::Shape::Ellipse;
    r.name = QStringLiteral("Fit %1.%2").arg(run).arg(index);
    r.color = QStringLiteral("#ff9f1a");
    r.center = { c.x.value, c.y.value };
    r.semiAxes = { c.semiMajorPx, c.semiMinorPx };
    r.angleDeg = c.angleDeg;
    r.props.insert(runTagKey(), run);
    return r;
}

/// Draw run ``run``: its ellipses replace the ones of the previous run the
/// user has not kept. Returns the ids added.
inline std::vector<int> drawRun(regions::RegionList &list, const Result &result, int run)
{
    // The region the fit was run inside stays the selected one: adding the
    // ellipses selects the first of them, and the next Fit would then find no
    // region to fit in (a fit's own ellipse is refused as one).
    const int selected = list.selectedId();
    std::vector<int> stale;
    for (const regions::Region &r : list.regions())
        if (runOf(r) != 0)
            stale.push_back(r.id);
    for (int id : stale)
        list.remove(id);
    std::vector<regions::Region> ellipses;
    int index = 0;
    for (const Component &c : result.components) {
        ++index;
        if (std::isfinite(c.x.value) && std::isfinite(c.y.value) && c.semiMajorPx > 0
            && c.semiMinorPx > 0 && std::isfinite(c.angleDeg))
            ellipses.push_back(ellipseRegion(c, run, index));
    }
    const std::vector<int> ids = list.addAll(ellipses);
    // Back to the selection from before, unless it was one of the ellipses
    // just replaced (then the list selects the first new one, as for any add).
    if (selected != -1 && list.find(selected))
        list.select(selected);
    return ids;
}

/// Take the run's ellipses out of the list (the product that owned them was
/// removed). Returns whether any went.
inline bool eraseRun(regions::RegionList &list, int run)
{
    std::vector<int> mine;
    for (const regions::Region &r : list.regions())
        if (runOf(r) == run)
            mine.push_back(r.id);
    for (int id : mine)
        list.remove(id);
    return !mine.empty();
}

/// Turn the drawn ellipses into ordinary regions: the tag goes, so the next
/// fit leaves them alone and they export, move and delete like any other.
/// Returns how many were kept.
inline int keepRun(regions::RegionList &list)
{
    std::vector<regions::Region> tagged;
    for (const regions::Region &r : list.regions())
        if (runOf(r) != 0)
            tagged.push_back(r);
    for (regions::Region r : tagged) {
        r.props.remove(runTagKey());
        list.replace(r);
    }
    return static_cast<int>(tagged.size());
}

}   // namespace visivo::imagefit

#endif
