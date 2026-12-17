#ifndef RegionListOverlay_h
#define RegionListOverlay_h

// RegionListOverlay.h
// The actors that draw a window's region list (issue #341) in one renderer.
//
// One overlay per place a list is shown: the image viewer's view, the cube
// viewer's 2-D slice and its moment window, and the cube's 3-D cutting plane
// (#343). Each draws the same RegionList: every outline in its own colour,
// width and line style (#583), the selected one thicker with a light fill, point regions as
// markers, lines and vectors as open paths, text regions and the labels a
// region file gave as text, and the selected region's handles. Positions are the list's
// full-resolution 0-based pixels, mapped to the renderer's world by `toWorld`
// (the identity on a 2-D view whose world is those pixels).

#include "RegionModel.h"

#include <vtkSmartPointer.h>
#include <vtkWeakPointer.h>

#include <array>
#include <functional>
#include <vector>

class vtkActor;
class vtkPolyData;
class vtkRenderer;
class vtkTextActor;

class RegionListOverlay
{
public:
    /// Screen pixels the windows' knob offset stands for: the overlay reads the
    /// zoom (list pixels per screen pixel) off it, to cut dashes in screen
    /// pixels. A knob offset of 0 (the 3-D cutting plane) is one list pixel per
    /// screen pixel.
    static constexpr double kKnobPx = 22.0;

    struct Style
    {
        /// Width of a region that has none of its own; the selected region is
        /// drawn (selectedLineWidth - lineWidth) wider than its own width.
        double lineWidth{ 2.0 };
        double selectedLineWidth{ 3.5 };
        double pointSize{ 11.0 };
        /// Label size of a region that has none of its own, in points.
        int labelSize{ 13 };
        double handleSize{ 9.0 };
        /// The selected region's light fill.
        bool fill{ true };
        /// Pull lines and markers this many depth units towards the camera, so
        /// a plane they lie on (the 3-D cutting plane) never hides them. Zero on
        /// a 2-D view, where nothing else shares their depth.
        double lineOffsetUnits{ 0.0 };
    };

    /// World position of a region-list pixel.
    using ToWorld = std::function<std::array<double, 3>(const visivo::regions::Vec2 &)>;

    /// The cyan the drawing tools have always used, for a region with no colour.
    static std::array<unsigned char, 3> colour(const visivo::regions::Region &region);

    /// Fill @p out with the triangles of a filled outline, mapped to the world by
    /// @p toWorld (the identity when empty): `loops[0]` is the outline, `loops[1]`
    /// a hole in it. The same fill the overlay draws for the selected region, for the
    /// polygon a window is drawing. Returns whether there is anything to draw.
    static bool buildFill(vtkPolyData *out, const std::vector<std::vector<visivo::regions::Vec2>> &loops,
                          const ToWorld &toWorld = ToWorld());

    RegionListOverlay();
    ~RegionListOverlay();
    RegionListOverlay(const RegionListOverlay &) = delete;
    RegionListOverlay &operator=(const RegionListOverlay &) = delete;

    /// Add the actors to @p renderer (once).
    void attach(vtkRenderer *renderer, const Style &style);
    void attach(vtkRenderer *renderer) { attach(renderer, Style()); }
    /// Remove them from the renderer they were added to.
    void detach();
    bool attached() const { return m_renderer != nullptr; }

    /// Draw @p list. @p knobOffset is how far the rotation knob stands off a
    /// box or an ellipse, in list pixels; @p withHandles false draws the
    /// selection without its handles (a view the region cannot be edited in).
    /// An empty @p toWorld places pixel (x, y) at world (x, y, 0).
    void update(const visivo::regions::RegionList &list, double knobOffset, const ToWorld &toWorld,
                bool withHandles = true);
    void update(const visivo::regions::RegionList &list, double knobOffset)
    {
        update(list, knobOffset, ToWorld());
    }

    /// The selected region's fill actor (for tests).
    vtkActor *fillActor() const { return m_fillActor; }

    /// Show or hide every actor at once (the list is kept).
    void setVisible(bool visible);
    bool visible() const { return m_visible; }

private:
    /// Weak: a pane's renderer can go before the overlay drawn in it.
    vtkWeakPointer<vtkRenderer> m_renderer;
    Style m_style;
    bool m_visible{ true };
    bool m_haveFill{ false };
    /// One actor per (width, selected) the list uses: the width is a property
    /// of an actor, not of a cell. (A dashed or dotted outline is cut into
    /// dashes in the geometry: VTK's OpenGL backend has no line stipple.)
    /// Reused between updates; the ones the list no longer needs are hidden.
    struct Layer
    {
        double width{ 0.0 };
        bool selected{ false };
        bool used{ false };
        vtkSmartPointer<vtkPolyData> data;
        vtkSmartPointer<vtkActor> actor;
    };
    Layer &layerFor(double width, bool selected);
    std::vector<Layer> m_layers;
    vtkSmartPointer<vtkPolyData> m_fillData;
    vtkSmartPointer<vtkActor> m_fillActor;
    vtkSmartPointer<vtkPolyData> m_pointData;       ///< point regions
    vtkSmartPointer<vtkActor> m_pointActor;
    vtkSmartPointer<vtkPolyData> m_handleData;      ///< the selected region's handles
    vtkSmartPointer<vtkActor> m_handleActor;
    /// The strings of text regions and the labels a region file gave
    /// (`text={…}`), one actor each, reused between updates.
    std::vector<vtkSmartPointer<vtkTextActor>> m_labels;
    int m_labelsShown{ 0 };
};

#endif   // RegionListOverlay_h
