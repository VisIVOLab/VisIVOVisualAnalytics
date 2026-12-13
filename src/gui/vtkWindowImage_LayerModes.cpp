// Step through the layers of an image window (issue #577), partial class of
// vtkWindowImage.
//
// A window with several images can show one at a time and step through them
// with Previous / Next (or PgUp / PgDn), the way CARTA does, while the contours,
// regions and annotations of the other layers stay on the sky: those are
// separate actors drawn by WCS, and only the layers' own images are switched.
//
// Step and Blink both drive the layers' visibility. What the user had is kept
// by layer (the actor, which a removal or a drag does not change) and put back
// when the mode ends, so leaving a mode never leaves a layer hidden that was
// shown. Which layers a mode acts on is decided by app/LayerSelection.h.

#include "vtkWindowImage.h"

#include "LayerListModel.h"   // src/, not src/gui/
#include "CommandGate.h"
#include "app/LayerSelection.h"
#include "theme/DockWidgets.h"
#include "theme/SegmentedToggle.h"
#include "ui_vtkWindowImage.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QScopeGuard>
#include <QLabel>
#include <QListView>
#include <QStatusBar>
#include <QToolButton>

#include <vtkImageSlice.h>

using namespace Qt::StringLiterals;

void vtkWindowImage::setupLayerSteps()
{
    if (this->m_actStepLayers || !this->layers)
        return;

    this->m_actStepLayers = new QAction(u"Step Through Layers"_s, this);
    this->m_actStepLayers->setCheckable(true);
    this->m_actStepLayers->setToolTip(
            u"Show one layer at a time and step through them with Previous and Next (PgUp and "
            u"PgDn over the image or the layer list). The contours, regions and annotations of "
            u"the other layers stay drawn. Turning it off puts back the layers you had on."_s);
    this->m_actStepPrev = new QAction(u"Previous Layer"_s, this);
    this->m_actStepPrev->setToolTip(u"Show the previous layer (PgUp)."_s);
    this->m_actStepNext = new QAction(u"Next Layer"_s, this);
    this->m_actStepNext->setToolTip(u"Show the next layer (PgDn)."_s);
    this->m_actStepPrev->setEnabled(false);
    this->m_actStepNext->setEnabled(false);

    // In the View menu, next to Blink Layers, the other way to compare layers.
    if (ui->menuView) {
        const QList<QAction *> viewActions = ui->menuView->actions();
        const qsizetype blinkAt = viewActions.indexOf(this->m_actBlink.data());
        QAction *before = blinkAt >= 0 ? viewActions.value(blinkAt + 1) : nullptr;
        ui->menuView->insertAction(before, this->m_actStepLayers);
    }

    QObject::connect(this->m_actStepLayers, &QAction::toggled, this, &vtkWindowImage::setStepMode);
    QObject::connect(this->m_actStepPrev, &QAction::triggered, this,
                     [this]() { this->stepLayer(-1); });
    QObject::connect(this->m_actStepNext, &QAction::triggered, this,
                     [this]() { this->stepLayer(+1); });

    // The list can change under a mode: a layer added, removed or dragged.
    const auto refresh = [this]() {
        this->forgetGoneLayers();
        if (this->m_stepActive)
            this->applyStep(/*reveal=*/false);
        this->updateStepRow();
        this->syncCompareStrip();   // the modes need two layers
    };
    QObject::connect(this->layers, &QAbstractItemModel::rowsInserted, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::rowsRemoved, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::rowsMoved, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::modelReset, this, refresh);
    QObject::connect(this->layers, &QAbstractItemModel::dataChanged, this,
                     &vtkWindowImage::onVisibilityEdited);

    // PgUp / PgDn over the image and the layer list (the list's own filter is
    // installed with its removal menu).
    if (ui->vtk)
        ui->vtk->installEventFilter(this);
    if (ui->listLayer)
        ui->listLayer->installEventFilter(this);
}

QWidget *vtkWindowImage::buildStepRow(QWidget *parent)
{
    this->setupLayerSteps();
    if (!this->m_actStepLayers)
        return nullptr;

    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    const auto arrow = [row](Qt::ArrowType type, QAction *action) {
        auto *button = new QToolButton(row);
        button->setArrowType(type);
        button->setAutoRaise(true);
        button->setToolTip(action->toolTip());
        QObject::connect(button, &QToolButton::clicked, action, &QAction::trigger);
        QObject::connect(action, &QAction::enabledChanged, button, &QToolButton::setEnabled);
        button->setEnabled(action->isEnabled());
        return button;
    };
    layout->addWidget(arrow(Qt::LeftArrow, this->m_actStepPrev));
    layout->addWidget(arrow(Qt::RightArrow, this->m_actStepNext));

    this->m_stepLabel = new QLabel(row);
    this->m_stepLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    layout->addWidget(this->m_stepLabel, 1);
    this->updateStepRow();
    return row;
}

QWidget *vtkWindowImage::buildCompareRow(QWidget *parent)
{
    using visivo::layersel::CompareMode;
    auto *column = new QWidget(parent);
    auto *layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    // One control for the ways of showing several layers at once. Each mode keeps its own
    // switch (the View menu entries, which undo the others as they start); this only
    // drives them and shows which one is on. Overlay is "none": the layers painted over
    // one another.
    this->m_compareStrip = new SegmentedToggle(column);
    this->m_compareStrip->addItem(u"Overlay"_s, u"Each layer is painted over the one below."_s);
    this->m_compareStrip->addItem(
            u"Blend"_s,
            u"Add the colours of the visible layers, as in an RGB composite (hide a layer to take "
            u"it out). A layer's opacity is its weight."_s);
    this->m_compareStrip->addItem(
            u"Swipe"_s, u"Two layers split by a line you drag: one on each side."_s);
    this->m_compareStrip->addItem(
            u"Step"_s, u"One layer at a time, with Previous and Next (PgUp and PgDn)."_s);
    QObject::connect(this->m_compareStrip, &SegmentedToggle::currentIndexChanged, this,
                     [this](int index) {
                         if (this->m_syncingCompare)
                             return;
                         this->requestCompareMode(static_cast<CompareMode>(index));
                     });
    layout->addWidget(visivo::dock::makeKeyValueRow(u"Compare"_s, this->m_compareStrip, column));

    // The controls of the mode that is on, under the strip.
    this->m_compareBlendRow = this->buildBlendRow(column);
    if (this->m_compareBlendRow)
        layout->addWidget(this->m_compareBlendRow);
    this->m_compareStepRow = this->buildStepRow(column);
    if (this->m_compareStepRow)
        layout->addWidget(this->m_compareStepRow);
    this->m_swipeRow = this->buildSwipeRow(column);
    if (this->m_swipeRow)
        layout->addWidget(this->m_swipeRow);
    this->syncCompareStrip();
    return column;
}

void vtkWindowImage::requestCompareMode(visivo::layersel::CompareMode mode)
{
    // Through the actions, the one switch of each mode: starting one undoes the
    // others, and a refused start (fewer than two layers) unchecks itself.
    const visivo::layersel::CompareSwitches want = visivo::layersel::compareSwitchesFor(mode);
    const auto set = [](QAction *action, bool on) {
        if (action && action->isChecked() != on)
            action->setChecked(on);
    };
    // The modes that end go first, then the one that starts.
    if (!want.blend)
        set(this->m_actBlend, false);
    if (!want.swipe)
        set(this->m_actSwipe, false);
    if (!want.step)
        set(this->m_actStepLayers, false);
    if (want.blend)
        set(this->m_actBlend, true);
    if (want.swipe)
        set(this->m_actSwipe, true);
    if (want.step)
        set(this->m_actStepLayers, true);
    this->syncCompareStrip();
}

void vtkWindowImage::syncCompareStrip()
{
    if (!this->m_compareStrip)
        return;
    using visivo::layersel::CompareMode;
    const CompareMode mode = visivo::layersel::compareModeOf(this->m_blendOn,
                                                             this->m_swipeActive,
                                                             this->m_stepActive);
    const int layerCount = this->layers ? this->layers->rowCount() : 0;
    const QString tips[] = {
        {},
        u"Add the colours of the visible layers, as in an RGB composite (hide a layer to take "
        u"it out). A layer's opacity is its weight."_s,
        u"Two layers split by a line you drag: one on each side."_s,
        u"One layer at a time, with Previous and Next (PgUp and PgDn)."_s,
    };
    const QString names[] = { {}, u"Blend"_s, u"Swipe"_s, u"Step"_s };
    m_syncingCompare = true;
    this->m_compareStrip->setCurrentIndex(static_cast<int>(mode));
    for (int i = 1; i <= 3; ++i) {
        // The mode that is on stays clickable, so it can always be left.
        const CommandGate::Gate gate = CommandGate::needsTwoLayers(layerCount, names[i]);
        const bool on = static_cast<int>(mode) == i;
        this->m_compareStrip->setItemEnabled(i, gate.enabled || on, gate.reason, tips[i]);
    }
    m_syncingCompare = false;
    if (this->m_compareStepRow)
        this->m_compareStepRow->setVisible(mode == CompareMode::Step);
    if (this->m_swipeRow)
        this->m_swipeRow->setVisible(mode == CompareMode::Swipe);
    if (this->m_compareBlendRow)
        this->m_compareBlendRow->setVisible(mode == CompareMode::Blend);
}

void vtkWindowImage::forgetGoneLayers()
{
    if (!this->layers)
        return;
    // A removed layer's address can be handed to the next layer added: its
    // remembered visibility, or a place in the blink cycle, must not pass to it.
    QSet<const vtkImageSlice *> live;
    for (int row = 0; row < this->layers->rowCount(); ++row)
        live.insert(this->layers->getLayerActor(row));
    for (auto it = this->m_visibilitySaved.begin(); it != this->m_visibilitySaved.end();) {
        if (live.contains(it.key()))
            ++it;
        else
            it = this->m_visibilitySaved.erase(it);
    }
    for (auto it = this->m_hueMarks.begin(); it != this->m_hueMarks.end();) {
        if (live.contains(it.key()))
            ++it;
        else
            it = this->m_hueMarks.erase(it);
    }
    this->m_blinkActors.removeIf(
            [&live](const vtkImageSlice *actor) { return !live.contains(actor); });
    if (this->m_blinkShown && !live.contains(this->m_blinkShown))
        this->m_blinkShown = nullptr;
}

void vtkWindowImage::rememberVisibility()
{
    this->m_visibilitySaved.clear();
    if (!this->layers)
        return;
    const QList<bool> visible = this->layers->visibility();
    for (int row = 0; row < visible.size(); ++row)
        this->m_visibilitySaved.insert(this->layers->getLayerActor(row), visible.at(row));
}

void vtkWindowImage::driveVisibility(const QList<bool> &visible)
{
    if (!this->layers)
        return;
    // The change renders at once, and a render can drive again (the blend
    // composite hiding the layers): the inner call must not end our guard early.
    const bool outer = this->m_driveVisibility;
    this->m_driveVisibility = true;
    this->layers->applyVisibility(visible);
    this->m_driveVisibility = outer;
}

QList<bool> vtkWindowImage::savedVisibilityByRow() const
{
    QList<const vtkImageSlice *> actors;
    for (int row = 0; row < this->layers->rowCount(); ++row)
        actors.append(this->layers->getLayerActor(row));
    return visivo::layersel::visibilityFromSaved(actors, this->m_visibilitySaved);
}

void vtkWindowImage::restoreVisibility()
{
    // Nothing remembered: no mode was driving, so there is nothing to put back.
    if (!this->layers || this->m_visibilitySaved.isEmpty())
        return;
    const QList<bool> visible = this->savedVisibilityByRow();
    this->m_visibilitySaved.clear();
    this->driveVisibility(visible);
}

void vtkWindowImage::onVisibilityEdited(const QModelIndex &first, const QModelIndex &last,
                                        const QList<int> &roles)
{
    // Only the user's own tick on a visibility box, while a mode drives it.
    if (this->m_driveVisibility || !roles.contains(Qt::CheckStateRole)
        || (!this->m_stepActive && this->m_visibilitySaved.isEmpty()))
        return;
    // What they chose is what they will have back when the mode ends.
    for (int row = first.row(); row <= last.row(); ++row)
        this->m_visibilitySaved.insert(this->layers->getLayerActor(row),
                                       this->layers->visibility().value(row, true));
    if (this->m_stepActive)
        this->applyStep(/*reveal=*/false);
    if (this->m_swipeActive)
        this->applySwipe();
    if (this->panelsActive())
        this->applyPanels();
    // The composite stands in for the layers: a tick on one is what the sum
    // will use (when nothing is ticked for Blend), not a layer drawn again.
    if (this->m_blendHidesLayers) {
        this->hideLayersUnderBlend();
        this->vtkRender();
    }
}

void vtkWindowImage::setStepMode(bool on)
{
    const QScopeGuard syncCompare([this]() { this->syncCompareStrip(); });
    if (!this->layers || on == this->m_stepActive)
        return;
    if (on) {
        if (this->layers->rowCount() < 2) {
            this->statusBar()->showMessage(u"Step needs at least two layers."_s, 3000);
            if (this->m_actStepLayers)
                this->m_actStepLayers->setChecked(false);
            return;
        }
        // One layer at a time excludes the other ways of showing several.
        if (this->m_actBlink && this->m_actBlink->isChecked())
            this->m_actBlink->setChecked(false);
        if (this->m_blendOn)
            this->setBlendOn(false);
        if (this->m_swipeActive && this->m_actSwipe)
            this->m_actSwipe->setChecked(false);
        if (this->panelsActive() && this->m_actPanels)
            this->m_actPanels->setChecked(false);
        this->rememberVisibility();
        this->m_stepActive = true;
        this->m_stepActor = this->layers->getLayerActor(this->currentLayerIndex());
        this->m_stepRowHint = std::max(0, this->currentLayerIndex());
        this->applyStep(/*reveal=*/true);
        return;
    }
    this->m_stepActive = false;
    this->m_stepActor = nullptr;
    this->restoreVisibility();
    this->updateStepRow();
    this->statusBar()->showMessage(u"Step mode off: the layers you had on are back."_s, 4000);
}

void vtkWindowImage::stepLayer(int delta)
{
    if (!this->m_stepActive || !this->layers)
        return;
    const int count = this->layers->rowCount();
    const int current = this->layerRowOfActor(this->m_stepActor);
    const int next = visivo::layersel::steppedPosition(
            current >= 0 ? current : this->m_stepRowHint, delta, count);
    if (next < 0)
        return;
    this->m_stepActor = this->layers->getLayerActor(next);
    this->applyStep(/*reveal=*/true);
}

void vtkWindowImage::applyStep(bool reveal)
{
    if (!this->layers)
        return;
    const int count = this->layers->rowCount();
    if (count < 2) {
        // Nothing left to step through (layers were removed): the mode ends.
        if (this->m_actStepLayers)
            this->m_actStepLayers->setChecked(false);
        return;
    }
    int row = this->layerRowOfActor(this->m_stepActor);
    if (row < 0)   // the shown layer was removed: the one that took its place
        row = std::min(this->m_stepRowHint, count - 1);
    this->m_stepActor = this->layers->getLayerActor(row);
    this->m_stepRowHint = row;
    // A layer that joined while stepping is not one the user had on yet.
    for (int r = 0; r < count; ++r)
        if (!this->m_visibilitySaved.contains(this->layers->getLayerActor(r)))
            this->m_visibilitySaved.insert(this->layers->getLayerActor(r), true);
    this->driveVisibility(visivo::layersel::onlyShown(count, row));
    this->updateStepRow();
    if (reveal) {
        // The layer settings follow the layer on screen.
        if (ui->listLayer && ui->listLayer->currentIndex().row() != row)
            ui->listLayer->setCurrentIndex(this->layers->index(row, 0));
        this->statusBar()->showMessage(
                u"Layer %1 of %2: %3"_s.arg(row + 1).arg(count).arg(
                        this->layers->data(this->layers->index(row, 0), Qt::DisplayRole)
                                .toString()),
                0);
    }
}

void vtkWindowImage::updateStepRow()
{
    const bool active = this->m_stepActive && this->layers;
    if (this->m_actStepPrev)
        this->m_actStepPrev->setEnabled(active);
    if (this->m_actStepNext)
        this->m_actStepNext->setEnabled(active);
    if (!this->m_stepLabel)
        return;
    if (!active) {
        this->m_stepLabel->clear();
        return;
    }
    const int row = this->layerRowOfActor(this->m_stepActor);
    const QString name = row >= 0
            ? this->layers->data(this->layers->index(row, 0), Qt::DisplayRole).toString()
            : QString();
    this->m_stepLabel->setText(u"%1/%2 %3"_s.arg(row + 1).arg(this->layers->rowCount()).arg(name));
    this->m_stepLabel->setToolTip(name);
}
