#include "RegionListOverlay.h"
#include "CubeWcsUtil.h"
#include "RegionFill.h"

#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkCoordinate.h>
#include <vtkRenderer.h>
#include <vtkTextActor.h>
#include <vtkTextProperty.h>
#include <vtkUnsignedCharArray.h>

#include <QColor>

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

using visivo::regions::Region;
using visivo::regions::Vec2;

namespace {

constexpr unsigned char kDefaultColour[3] = { 51, 230, 255 };

/// Append closed loops as polylines, colouring each cell when `colours` is given.
void appendLoops(const std::vector<std::vector<Vec2>> &loops, const RegionListOverlay::ToWorld &toWorld,
                 vtkPoints *points, vtkCellArray *lines, vtkUnsignedCharArray *colours,
                 const std::array<unsigned char, 3> &rgb, bool closed = true)
{
    for (const auto &loop : loops) {
        if (loop.size() < 2)
            continue;
        const vtkIdType first = points->GetNumberOfPoints();
        for (const Vec2 &p : loop) {
            const auto w = toWorld(p);
            points->InsertNextPoint(w[0], w[1], w[2]);
        }
        lines->InsertNextCell(static_cast<vtkIdType>(loop.size() + (closed ? 1 : 0)));
        for (vtkIdType i = 0; i < static_cast<vtkIdType>(loop.size()); ++i)
            lines->InsertCellPoint(first + i);
        if (closed)
            lines->InsertCellPoint(first);
        if (colours)
            colours->InsertNextTypedTuple(rgb.data());
    }
}

/// Pull an actor's lines and points towards the camera (the cutting plane).
void applyOffset(vtkPolyDataMapper *mapper, double units)
{
    if (units == 0.0)
        return;
    mapper->SetRelativeCoincidentTopologyLineOffsetParameters(0.0, -units);
    mapper->SetRelativeCoincidentTopologyPointOffsetParameter(-units);
    mapper->SetRelativeCoincidentTopologyPolygonOffsetParameters(0.0, -units);
}

}   // namespace

bool RegionListOverlay::buildFill(vtkPolyData *out, const std::vector<std::vector<Vec2>> &loops,
                                  const ToWorld &toWorld)
{
    out->Initialize();
    const visivo::regions::FillMesh mesh = visivo::regions::triangulateFill(loops);
    if (mesh.triangles.empty())
        return false;
    vtkNew<vtkPoints> points;
    for (const Vec2 &p : mesh.points) {
        const auto w = toWorld ? toWorld(p) : std::array<double, 3>{ p[0], p[1], 0.0 };
        points->InsertNextPoint(w[0], w[1], w[2]);
    }
    vtkNew<vtkCellArray> triangles;
    for (const auto &t : mesh.triangles) {
        const vtkIdType ids[3] = { t[0], t[1], t[2] };
        triangles->InsertNextCell(3, ids);
    }
    out->SetPoints(points);
    out->SetPolys(triangles);
    return true;
}

std::array<unsigned char, 3> RegionListOverlay::colour(const Region &r)
{
    const QColor c(r.color);
    if (r.color.isEmpty() || !c.isValid())
        return { kDefaultColour[0], kDefaultColour[1], kDefaultColour[2] };
    return { static_cast<unsigned char>(c.red()), static_cast<unsigned char>(c.green()),
             static_cast<unsigned char>(c.blue()) };
}

RegionListOverlay::RegionListOverlay()
    : m_fillData(vtkSmartPointer<vtkPolyData>::New())
    , m_fillActor(vtkSmartPointer<vtkActor>::New())
    , m_pointData(vtkSmartPointer<vtkPolyData>::New())
    , m_pointActor(vtkSmartPointer<vtkActor>::New())
    , m_handleData(vtkSmartPointer<vtkPolyData>::New())
    , m_handleActor(vtkSmartPointer<vtkActor>::New())
{
}

RegionListOverlay::~RegionListOverlay()
{
    detach();
}

void RegionListOverlay::attach(vtkRenderer *renderer, const Style &style)
{
    if (!renderer || m_renderer)
        return;
    m_renderer = renderer;
    m_style = style;
    const auto offset = [&style](vtkPolyDataMapper *mapper) {
        applyOffset(mapper, style.lineOffsetUnits);
    };
    const auto lineActor = [&](vtkPolyData *data, vtkActor *actor, double width) {
        vtkNew<vtkPolyDataMapper> mapper;
        mapper->SetInputData(data);
        mapper->SetScalarModeToUseCellData();
        mapper->SetColorModeToDirectScalars();
        offset(mapper);
        actor->SetMapper(mapper);
        actor->GetProperty()->SetLineWidth(width);
        actor->GetProperty()->LightingOff();
        actor->PickableOff();
        renderer->AddActor(actor);
    };
    // The outlines come one actor per width (layerFor).

    vtkNew<vtkPolyDataMapper> fillMapper;
    fillMapper->SetInputData(m_fillData);
    fillMapper->ScalarVisibilityOff();
    offset(fillMapper);
    m_fillActor->SetMapper(fillMapper);
    m_fillActor->GetProperty()->SetOpacity(0.15);
    m_fillActor->GetProperty()->LightingOff();
    m_fillActor->PickableOff();
    m_fillActor->VisibilityOff();
    renderer->AddActor(m_fillActor);

    // Point regions: a marker of fixed size on screen, in the region's colour.
    lineActor(m_pointData, m_pointActor, 1.0);
    m_pointActor->GetProperty()->SetPointSize(style.pointSize);

    // Handles of the selected region: white squares of fixed size on screen.
    vtkNew<vtkPolyDataMapper> handleMapper;
    handleMapper->SetInputData(m_handleData);
    handleMapper->ScalarVisibilityOff();
    offset(handleMapper);
    m_handleActor->SetMapper(handleMapper);
    m_handleActor->GetProperty()->SetColor(1.0, 1.0, 1.0);
    m_handleActor->GetProperty()->SetPointSize(style.handleSize);
    m_handleActor->GetProperty()->LightingOff();
    m_handleActor->PickableOff();
    renderer->AddActor(m_handleActor);
    setVisible(m_visible);
}

void RegionListOverlay::detach()
{
    if (!m_renderer) {
        m_labels.clear();
        m_labelsShown = 0;
        return;
    }
    for (vtkActor *a : { m_fillActor.Get(), m_pointActor.Get(), m_handleActor.Get() })
        m_renderer->RemoveActor(a);
    for (const Layer &l : m_layers)
        m_renderer->RemoveActor(l.actor);
    m_layers.clear();
    for (const auto &t : m_labels)
        m_renderer->RemoveViewProp(t);
    m_labels.clear();
    m_labelsShown = 0;
    m_renderer = nullptr;
}

void RegionListOverlay::setVisible(bool visible)
{
    m_visible = visible;
    for (vtkActor *a : { m_pointActor.Get(), m_handleActor.Get() })
        a->SetVisibility(visible);
    for (const Layer &l : m_layers)
        l.actor->SetVisibility(visible && l.used);
    m_fillActor->SetVisibility(visible && m_haveFill);
    for (int i = 0; i < int(m_labels.size()); ++i)
        m_labels[std::size_t(i)]->SetVisibility(visible && i < m_labelsShown);
}

RegionListOverlay::Layer &RegionListOverlay::layerFor(double width, bool selected)
{
    for (Layer &l : m_layers)
        if (l.width == width && l.selected == selected)
            return l;
    Layer l;
    l.width = width;
    l.selected = selected;
    l.data = vtkSmartPointer<vtkPolyData>::New();
    l.actor = vtkSmartPointer<vtkActor>::New();
    vtkNew<vtkPolyDataMapper> mapper;
    mapper->SetInputData(l.data);
    mapper->SetScalarModeToUseCellData();
    mapper->SetColorModeToDirectScalars();
    applyOffset(mapper, m_style.lineOffsetUnits);
    l.actor->SetMapper(mapper);
    l.actor->GetProperty()->SetLineWidth(width);
    l.actor->GetProperty()->LightingOff();
    l.actor->PickableOff();
    m_renderer->AddActor(l.actor);
    m_layers.push_back(l);
    return m_layers.back();
}

void RegionListOverlay::update(const visivo::regions::RegionList &list, double knobOffset,
                               const ToWorld &toWorldIn, bool withHandles)
{
    const ToWorld toWorld = toWorldIn ? toWorldIn : ToWorld([](const Vec2 &p) {
        return std::array<double, 3>{ p[0], p[1], 0.0 };
    });
    // The outlines, collected per (selected, width): each group is one actor,
    // whose width is the same for all its cells.
    struct Builder
    {
        vtkSmartPointer<vtkPoints> points = vtkSmartPointer<vtkPoints>::New();
        vtkSmartPointer<vtkCellArray> lines = vtkSmartPointer<vtkCellArray>::New();
        vtkSmartPointer<vtkUnsignedCharArray> colours = vtkSmartPointer<vtkUnsignedCharArray>::New();
        Builder() { colours->SetNumberOfComponents(3); }
    };
    std::map<std::pair<bool, double>, Builder> builders;
    const double selectedExtra = std::max(0.0, m_style.selectedLineWidth - m_style.lineWidth);
    const auto widthOf = [&](const Region &r, bool selected) {
        return (r.lineWidth > 0.0 ? r.lineWidth : m_style.lineWidth) + (selected ? selectedExtra : 0.0);
    };
    const auto builderFor = [&](const Region &r, bool selected) -> Builder & {
        return builders[{ selected, widthOf(r, selected) }];
    };
    // List pixels per screen pixel, for the length of the dashes.
    const double listPerScreen = knobOffset > 0.0 ? knobOffset / kKnobPx : 1.0;
    // The loops or open paths of a region as cells of its builder: whole when
    // the line is solid, cut into dashes otherwise.
    const auto addLines = [&](const Region &r, bool isSel, const std::vector<std::vector<Vec2>> &lines,
                              bool closed, const std::array<unsigned char, 3> &rgb) {
        Builder &out = builderFor(r, isSel);
        const auto [on, off] = visivo::regions::dashLengths(visivo::regions::drawnLineStyle(r),
                                                            widthOf(r, isSel));
        for (const auto &line : lines) {
            if (on <= 0.0) {
                appendLoops({ line }, toWorld, out.points, out.lines, out.colours, rgb, closed);
                continue;
            }
            for (const auto &piece : visivo::regions::dashPolyline(line, closed, on * listPerScreen,
                                                                   off * listPerScreen))
                appendLoops({ piece }, toWorld, out.points, out.lines, out.colours, rgb,
                            /*closed=*/false);
        }
    };
    vtkNew<vtkPoints> markerPoints;
    vtkNew<vtkCellArray> markerCells;
    vtkNew<vtkUnsignedCharArray> markerColours;
    markerColours->SetNumberOfComponents(3);
    vtkNew<vtkPoints> handlePoints;
    vtkNew<vtkCellArray> handleCells;

    // A hidden region (#388) is not drawn, selected or not: no outline, no
    // handles, no fill.
    const Region *sel = list.selected();
    if (sel && !sel->visible)
        sel = nullptr;
    const int selectedId = sel ? sel->id : -1;
    // A label: a text region's string at its position, or the name of a
    // region that shows it, just above it (as ds9 places it).
    int labels = 0;
    const auto label = [&](const QString &text, const Vec2 &at, const std::array<unsigned char, 3> &rgb,
                           bool selected, int size) {
        if (text.isEmpty() || !m_renderer)
            return;
        if (labels >= int(m_labels.size())) {
            auto t = vtkSmartPointer<vtkTextActor>::New();
            t->GetPositionCoordinate()->SetCoordinateSystemToWorld();
            t->GetTextProperty()->SetJustificationToCentered();
            t->GetTextProperty()->SetVerticalJustificationToBottom();
            t->GetTextProperty()->ShadowOn();
            CubeWcs::applyOverlayFont(t->GetTextProperty());
            t->PickableOff();
            m_renderer->AddViewProp(t);
            m_labels.push_back(t);
        }
        vtkTextActor *t = m_labels[std::size_t(labels++)];
        t->SetInput(text.toUtf8().constData());
        const auto w = toWorld(at);
        t->GetPositionCoordinate()->SetValue(w[0], w[1], w[2]);
        t->GetTextProperty()->SetFontSize(size > 0 ? size : m_style.labelSize);
        t->GetTextProperty()->SetColor(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
        t->GetTextProperty()->SetBold(selected);
        CubeWcs::applyOverlayFont(t->GetTextProperty());   // the bold weight is a font file
    };
    for (const Region &r : list.regions()) {
        if (!r.visible)
            continue;
        const auto rgb = colour(r);
        const bool isSel = r.id == selectedId;
        if (r.shape == visivo::regions::Shape::Text) {
            label(r.text, r.center, rgb, isSel, r.labelSize);
        } else if (const QString tag = visivo::regions::drawnLabel(r); !tag.isEmpty()) {
            label(tag, visivo::regions::drawnLabelAt(r), rgb, isSel, r.labelSize);
        }
        addLines(r, isSel, visivo::regions::openPaths(r), /*closed=*/false, rgb);
        if (r.shape == visivo::regions::Shape::Point) {
            const auto w = toWorld(r.center);
            const vtkIdType id = markerPoints->InsertNextPoint(w[0], w[1], w[2]);
            markerCells->InsertNextCell(1, &id);
            markerColours->InsertNextTypedTuple(rgb.data());
        }
        addLines(r, isSel, visivo::regions::outlines(r), /*closed=*/true, rgb);
    }

    m_pointData->Initialize();
    m_pointData->SetPoints(markerPoints);
    m_pointData->SetVerts(markerCells);
    m_pointData->GetCellData()->SetScalars(markerColours);

    if (sel && withHandles) {
        // The knob hangs on a short stem from the edge it turns; the stem is
        // solid whatever the outline's style.
        for (const auto &h : visivo::regions::handles(*sel, knobOffset)) {
            const auto w = toWorld(h.pos);
            const vtkIdType id = handlePoints->InsertNextPoint(w[0], w[1], w[2]);
            handleCells->InsertNextCell(1, &id);
            if (h.kind == visivo::regions::HandleKind::Rotate) {
                const Vec2 base = visivo::regions::toWorld(*sel, { 0.0, visivo::regions::knobEdge(*sel) });
                Builder &stem = builderFor(*sel, true);
                appendLoops({ { base, h.pos } }, toWorld, stem.points, stem.lines, stem.colours,
                            colour(*sel), /*closed=*/false);
            }
        }
        if (sel->shape == visivo::regions::Shape::Point || sel->shape == visivo::regions::Shape::Text) {
            const auto w = toWorld(sel->center);
            const vtkIdType id = handlePoints->InsertNextPoint(w[0], w[1], w[2]);
            handleCells->InsertNextCell(1, &id);
        }
    }
    m_handleData->Initialize();
    m_handleData->SetPoints(handlePoints);
    m_handleData->SetVerts(handleCells);

    // Hand each group to the actor of its width.
    const std::size_t layersBefore = m_layers.size();
    for (Layer &l : m_layers)
        l.used = false;
    if (m_renderer) {
        for (auto &[key, b] : builders) {
            if (b.lines->GetNumberOfCells() == 0)
                continue;
            Layer &l = layerFor(key.second, key.first);
            l.used = true;
            l.data->Initialize();
            l.data->SetPoints(b.points);
            l.data->SetLines(b.lines);
            l.data->GetCellData()->SetScalars(b.colours);
            l.data->Modified();
        }
        if (m_layers.size() != layersBefore) {
            // Actors drawn last are on top: the selected region's outline over
            // the others, whatever order the actors were made in.
            for (const Layer &l : m_layers)
                if (l.selected) {
                    m_renderer->RemoveActor(l.actor);
                    m_renderer->AddActor(l.actor);
                }
        }
    }
    for (Layer &l : m_layers) {
        l.actor->SetVisibility(m_visible && l.used);
        if (!l.used) {
            l.data->Initialize();
            l.data->Modified();
        }
    }

    // A light fill says which region is selected; an annulus is filled between
    // its rings (the inner loop is a hole). A concave polygon is filled inside its
    // outline only (#960).
    m_fillData->Initialize();
    m_haveFill = false;
    if (m_style.fill && sel && visivo::regions::hasArea(sel->shape)
        && sel->shape != visivo::regions::Shape::Point) {
        const auto loops = visivo::regions::outlines(*sel);
        m_haveFill = buildFill(m_fillData, loops, toWorld);
        const auto rgb = colour(*sel);
        m_fillActor->GetProperty()->SetColor(rgb[0] / 255.0, rgb[1] / 255.0, rgb[2] / 255.0);
    }
    m_fillData->Modified();
    m_fillActor->SetVisibility(m_visible && m_haveFill);
    m_labelsShown = labels;
    for (int i = 0; i < int(m_labels.size()); ++i)
        m_labels[std::size_t(i)]->SetVisibility(m_visible && i < m_labelsShown);
    m_pointData->Modified();
    m_handleData->Modified();
}

vtkActor *RegionListOverlay::fillActor() const
{
    return m_fillActor;
}
