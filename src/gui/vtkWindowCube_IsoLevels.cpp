// Isosurfaces at several levels (issue #526).
//
// The 3-D view's isosurface was one surface at the threshold. With levels it is
// one surface per level, each with its own colour and opacity, nested: the
// backend extracts them in one request (POST /v1/products/isosurface), the
// viewer draws them with depth peeling so the inner ones show through the outer
// ones, and a legend names each level.
//
// The first (lowest) level's actor is currentIsosurfaceActor, so every place
// that knows "the isosurface" still finds one; the others are in
// m_isoExtraActors. The editor is IsoLevelsPanel (a block of the Inspector), the numbers IsoLevels.h.

#include "ToolRowText.h"
#include "vtkWindowCube.h"

#include "IsoLegend.h"
#include "IsoLevelsPanel.h"
#include "ui_vtkWindowCube.h"
#include "vtk/IsoSurfaceLook.h"

#include <QStatusBar>

#include <vtkActor.h>
#include <vtkColorTransferFunction.h>
#include <vtkProperty.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
using namespace visivo::isolevels;


QVector<vtkActor *> vtkWindowCube::isoSurfaceActors() const
{
    QVector<vtkActor *> out;
    if (this->currentIsosurfaceActor)
        out << this->currentIsosurfaceActor.GetPointer();
    for (const auto &extra : this->m_isoExtraActors)
        out << extra.GetPointer();
    return out;
}

void vtkWindowCube::removeIsoExtraActors()
{
    auto *renderer = (ui->vtkCube && ui->vtkCube->renderWindow())
            ? ui->vtkCube->renderWindow()->GetRenderers()->GetFirstRenderer()
            : nullptr;
    for (const auto &extra : this->m_isoExtraActors) {
        if (renderer && renderer->HasViewProp(extra))
            renderer->RemoveActor(extra);
    }
    this->m_isoExtraActors.clear();
}

QColor vtkWindowCube::isoColourAt(double value) const
{
    // The single surface's colour, with no map yet.
    double rgb[3] = { visivo::isolook::kColour[0], visivo::isolook::kColour[1],
                      visivo::isolook::kColour[2] };
    if (this->volumeColorTransferFunction)
        this->volumeColorTransferFunction->GetColor(value, rgb);
    return QColor::fromRgbF(std::clamp(rgb[0], 0.0, 1.0), std::clamp(rgb[1], 0.0, 1.0),
                            std::clamp(rgb[2], 0.0, 1.0));
}

void vtkWindowCube::applyIsoLevelStyle()
{
    auto *window = ui->vtkCube ? ui->vtkCube->renderWindow() : nullptr;
    auto *renderer = window ? window->GetRenderers()->GetFirstRenderer() : nullptr;
    bool translucent = false;
    if (this->isoLevelsActive()) {
        const QVector<vtkActor *> actors = this->isoSurfaceActors();
        for (int i = 0; i < actors.size() && i < this->m_isoDrawnValues.size(); ++i) {
            const Level *level = levelNearest(this->m_isoLevels, this->m_isoDrawnValues[i]);
            if (!level)
                continue;
            actors[i]->GetProperty()->SetColor(level->colour.redF(), level->colour.greenF(),
                                               level->colour.blueF());
            actors[i]->GetProperty()->SetOpacity(level->opacity);
            translucent = translucent || level->opacity < 1.0;
        }
    }
    // Translucent surfaces drawn in the order of the scene would hide the inner
    // ones behind the outer ones' blending: depth peeling sorts them per pixel.
    // Only while there are some, as it costs a pass per peel; the peels are the
    // levels (at most kMaxLevels), the occlusion ratio zero for an exact result.
    if (renderer) {
        const bool peel = translucent && this->m_isosurfaceDrawn;
        const bool wasPeeling = renderer->GetUseDepthPeeling() != 0;
        renderer->SetUseDepthPeeling(peel ? 1 : 0);
        if (peel && !wasPeeling) {
            m_isoSavedMultiSamples = window->GetMultiSamples();
            window->SetAlphaBitPlanes(1);
            window->SetMultiSamples(0);
        } else if (!peel && wasPeeling) {
            window->SetAlphaBitPlanes(0);
            window->SetMultiSamples(m_isoSavedMultiSamples);
        }
        if (peel) {
            renderer->SetMaximumNumberOfPeels(2 * kMaxLevels);
            renderer->SetOcclusionRatio(0.0);
        }
    }
    this->refreshIsoLegend();
}

void vtkWindowCube::refreshIsoLegend()
{
    if (!this->m_isoLegend)
        return;
    const bool show = this->isoLevelsActive() && this->m_isosurfaceDrawn && this->m_show3dRendering
            && !this->m_isoDrawnValues.isEmpty();
    if (!show) {
        this->m_isoLegend->hide();
        return;
    }
    // The levels that have a surface; one that cut no voxels is not listed.
    const QVector<Level> listed = levelsDrawn(this->m_isoLevels, this->m_isoDrawnValues);
    this->m_isoLegend->setLevels(listed, this->volumeBarTitle());
    this->m_isoLegend->show();
}

void vtkWindowCube::setIsoLevels(const QVector<Level> &levels)
{
    const bool valuesChanged = visivo::isolevels::values(levels)
            != visivo::isolevels::values(this->m_isoLevels);
    if (!this->isoLevelsActive() && this->currentIsosurfaceActor) {
        // The single surface's colour, for when the levels are given up.
        double rgb[3];
        this->currentIsosurfaceActor->GetProperty()->GetColor(rgb);
        this->m_isoSingleColour = QColor::fromRgbF(rgb[0], rgb[1], rgb[2]);
    }
    this->m_isoLevels = levels;
    if (levels.isEmpty() || valuesChanged || !this->m_isosurfaceDrawn) {
        // New values: the backend extracts them; the surfaces and the legend
        // follow when it answers. Switching to the isosurface does the same.
        if (ui->actionIsosurface && !ui->actionIsosurface->isChecked())
            ui->actionIsosurface->setChecked(true);
        this->startAsyncIsosurface(ui->lineThreshold->value());
        return;
    }
    // The same surfaces, other colours or opacities: nothing to extract.
    this->applyIsoLevelStyle();
    if (ui->vtkCube && ui->vtkCube->renderWindow())
        ui->vtkCube->renderWindow()->Render();
}

void vtkWindowCube::clearIsoLevels()
{
    if (!this->isoLevelsActive())
        return;
    this->m_isoLevels.clear();
    this->m_isoDrawnValues.clear();
    this->removeIsoExtraActors();
    // The one surface at the threshold again, in the colour the user chose.
    if (this->currentIsosurfaceActor) {
        this->currentIsosurfaceActor->GetProperty()->SetOpacity(1.0);
        this->currentIsosurfaceActor->GetProperty()->SetColor(this->m_isoSingleColour.redF(),
                                                              this->m_isoSingleColour.greenF(),
                                                              this->m_isoSingleColour.blueF());
    }
    this->applyIsoLevelStyle();
    if (ui->actionIsosurface && ui->actionIsosurface->isChecked())
        this->startAsyncIsosurface(ui->lineThreshold->value());
}

IsoLevelsPanel *vtkWindowCube::buildIsoLevelsPanel()
{
    const auto range = this->volumeDataRange();
    const double threshold = ui->lineThreshold->value();
    IsoLevelsPanel::Setup setup;
    setup.current = this->m_isoLevels;
    setup.range = startingRange(threshold, range ? range->second : std::nan(""));
    setup.unit = this->m_brightnessUnit;
    setup.colourAt = [this](double v) { return this->isoColourAt(v); };
    setup.ramp = this->m_isoRamp;
    setup.opacityRange = this->m_isoOpacityRange;
    auto *panel = new IsoLevelsPanel(setup, this);
    panel->hide();   // the tool mounts it in the Inspector
    // The surfaces are the result, and the panel is rebuilt from them when the tool comes
    // back: once they are drawn the button is not left lit for a block with nothing to ask.
    QObject::connect(panel, &IsoLevelsPanel::applied, this,
                     [this](const QVector<Level> &levels) {
                         this->setIsoLevels(levels);
                         ToolRowText::releasePanelTool(this->m_actIsoLevels);
                     });
    QObject::connect(panel, &IsoLevelsPanel::rampChanged, this,
                     [this](Ramp ramp, OpacityRange range) {
                         this->m_isoRamp = ramp;
                         this->m_isoOpacityRange = range;
                     });
    QObject::connect(panel, &IsoLevelsPanel::singleSurfaceRequested, this,
                     [this]() {
                         this->clearIsoLevels();
                         ToolRowText::releasePanelTool(this->m_actIsoLevels);
                     });
    return panel;
}
