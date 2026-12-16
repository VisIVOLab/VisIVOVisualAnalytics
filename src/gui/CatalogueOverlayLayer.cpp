#include "CatalogueOverlayLayer.h"
#include "CatalogueOverlayPolicy.h"

#include <vtkActor.h>
#include <vtkCellArray.h>
#include <vtkCellData.h>
#include <vtkPlaneCollection.h>
#include <vtkPoints.h>
#include <vtkPolyData.h>
#include <vtkPolyDataMapper.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkTextActor.h>

#include <algorithm>

namespace {
/// An actor of lines over the image that does not frame it: filaments or sources reach
/// well past the picture, and a camera reset taking them into its bounds left the image
/// small in the middle of the view (#855).
void makeLineActor(vtkSmartPointer<vtkPoints> &points, vtkSmartPointer<vtkCellArray> &cells,
                   vtkSmartPointer<vtkPolyData> &data, vtkSmartPointer<vtkActor> &actor,
                   const double colour[3], double width)
{
    points = vtkSmartPointer<vtkPoints>::New();
    cells = vtkSmartPointer<vtkCellArray>::New();
    data = vtkSmartPointer<vtkPolyData>::New();
    data->SetPoints(points);
    data->SetLines(cells);
    auto mapper = vtkSmartPointer<vtkPolyDataMapper>::New();
    mapper->SetInputData(data);
    actor = vtkSmartPointer<vtkActor>::New();
    actor->SetMapper(mapper);
    actor->GetProperty()->SetColor(colour[0], colour[1], colour[2]);
    actor->GetProperty()->SetLineWidth(width);
    actor->VisibilityOff();
    actor->UseBoundsOff();
}
}   // namespace

std::unique_ptr<CatalogueOverlayLayer> CatalogueOverlayLayer::create()
{
    auto layer = std::make_unique<CatalogueOverlayLayer>();
    const double orange[3] = { 1.0, 0.45, 0.15 };
    const double hover[3] = { 1.0, 0.95, 0.45 };
    const double ring[3] = { 0.15, 0.95, 1.0 };   // the selection ring's colour
    makeLineActor(layer->points, layer->cells, layer->data, layer->actor, orange, 1.5);
    makeLineActor(layer->hoverPoints, layer->hoverCells, layer->hoverData, layer->hoverActor, hover,
                  2.5);
    makeLineActor(layer->selectionPoints, layer->selectionCells, layer->selectionData,
                  layer->selectionActor, ring, 3.2);
    return layer;
}

bool CatalogueOverlayLayer::perBand() const
{
    return std::any_of(polylineBand.cbegin(), polylineBand.cend(),
                       [](const QString &b) { return !b.isEmpty(); });
}

void CatalogueOverlayLayer::computeBounds()
{
    bool first = true;
    for (const auto &poly : polylines) {
        for (const auto &p : poly) {
            if (first) {
                bounds = { p[0], p[0], p[1], p[1] };
                first = false;
                continue;
            }
            bounds[0] = std::min(bounds[0], p[0]);
            bounds[1] = std::max(bounds[1], p[0]);
            bounds[2] = std::min(bounds[2], p[1]);
            bounds[3] = std::max(bounds[3], p[1]);
        }
    }
    if (first)
        bounds = { 0.0, -1.0, 0.0, -1.0 };   // empty
}

QString CatalogueOverlayLayer::bandOfSource(std::size_t source) const
{
    if (source >= sourceFirstPolyline.size())
        return QString();
    const int first = sourceFirstPolyline[source];
    if (first < 0 || first >= static_cast<int>(polylineBand.size()))
        return QString();
    return polylineBand[static_cast<std::size_t>(first)];
}

bool CatalogueOverlayLayer::sourceHiddenByBand(std::size_t source) const
{
    const QString band = bandOfSource(source);
    return !band.isEmpty() && hiddenBands.contains(band);
}

bool CatalogueOverlayLayer::sourceHidden(std::size_t source) const
{
    return sourceHiddenByBand(source) || hiddenEntries.contains(static_cast<int>(source));
}

int CatalogueOverlayLayer::hiddenCount() const
{
    int n = 0;
    for (const int i : hiddenEntries)
        if (i >= 0 && i < sourceCount())
            ++n;
    return n;
}

int CatalogueOverlayLayer::sourceTotal() const
{
    return visivo::overlays::distinctSources(entries);
}

int CatalogueOverlayLayer::hiddenSources() const
{
    // Hidden by the user or by a band switched off: what the export and the figure leave out.
    std::vector<char> hidden(entries.size(), 0);
    for (std::size_t i = 0; i < entries.size(); ++i)
        hidden[i] = sourceHidden(i) ? 1 : 0;
    return visivo::overlays::hiddenSourceCount(entries, hidden);
}

QColor CatalogueOverlayLayer::effectiveColour() const
{
    return colour.isValid() ? colour : QColor(255, 115, 38);
}

void CatalogueOverlayLayer::addTo(vtkRenderer *renderer)
{
    if (!renderer)
        return;
    renderer->AddActor(actor);
    renderer->AddActor(hoverActor);
    renderer->AddActor(selectionActor);
}

void CatalogueOverlayLayer::setClippingPlanes(vtkPlaneCollection *planes)
{
    for (auto *a : { actor.Get(), hoverActor.Get(), selectionActor.Get() })
        if (a && a->GetMapper())
            a->GetMapper()->SetClippingPlanes(planes);
}

void CatalogueOverlayLayer::removeFrom(vtkRenderer *renderer)
{
    if (!renderer)
        return;
    for (const auto &label : labelActors)
        renderer->RemoveViewProp(label);
    renderer->RemoveActor(actor);
    renderer->RemoveActor(hoverActor);
    renderer->RemoveActor(selectionActor);
}

void CatalogueOverlayLayer::release()
{
    labelActors.clear();
    for (auto *a : { actor.Get(), hoverActor.Get(), selectionActor.Get() })
        if (a)
            a->VisibilityOff();
    if (data) {
        data->GetCellData()->SetScalars(nullptr);
        data->Modified();
    }
    // Initialize(), not Reset(): Reset keeps the allocated buffers, and removing the
    // overlay is meant to give them back (#861).
    for (auto *p : { points.Get(), hoverPoints.Get(), selectionPoints.Get() })
        if (p)
            p->Initialize();
    for (auto *c : { cells.Get(), hoverCells.Get(), selectionCells.Get() })
        if (c)
            c->Initialize();
    entries = {};
    pixels = {};
    polylines = {};
    polylineColors = {};
    polylineBand = {};
    sourceFirstPolyline = {};
    sourcePolylineCount = {};
    labelIndices = {};
    labelTexts = {};
    hiddenBands.clear();
    hiddenEntries.clear();
    marked.clear();
    summary.clear();
    hovered = selected = -1;
}
