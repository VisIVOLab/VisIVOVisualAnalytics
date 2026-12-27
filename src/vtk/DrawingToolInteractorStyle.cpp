#include "DrawingToolInteractorStyle.h"

#include <vtkCommand.h>
#include <vtkObjectFactory.h>
#include <vtkRenderWindowInteractor.h>

#include <QGuiApplication>

#include <utility>

vtkStandardNewMacro(DrawingToolInteractorStyle);

namespace {
/// Above every tool observer on the interactors (the highest is the region editor's, 10).
constexpr float kGatePriority = 100.0f;
}

DrawingToolInteractorStyle::DrawingToolInteractorStyle()
    : heldButtons([] { return QGuiApplication::mouseButtons(); })
{
}

void DrawingToolInteractorStyle::SetInteractor(vtkRenderWindowInteractor *iren)
{
    if (iren == this->Interactor)
        return;
    if (this->Interactor)
        for (unsigned long tag : m_gateTags)
            this->Interactor->RemoveObserver(tag);
    m_gateTags.clear();
    m_pressIgnored = false;
    this->Superclass::SetInteractor(iren);
    if (!iren)
        return;
    for (unsigned long event :
         { vtkCommand::LeftButtonPressEvent, vtkCommand::LeftButtonDoubleClickEvent })
        m_gateTags.push_back(iren->AddObserver(
                event, this, &DrawingToolInteractorStyle::gateLeftPress, kGatePriority));
    m_gateTags.push_back(iren->AddObserver(vtkCommand::LeftButtonReleaseEvent, this,
                                           &DrawingToolInteractorStyle::gateLeftRelease,
                                           kGatePriority));
}

bool DrawingToolInteractorStyle::gateLeftPress(vtkObject *, unsigned long, void *)
{
    m_pressIgnored = heldButtons() & ~Qt::LeftButton;
    return m_pressIgnored;
}

bool DrawingToolInteractorStyle::gateLeftRelease(vtkObject *, unsigned long, void *)
{
    // The release of an ignored press: no tool saw the press it would end.
    return std::exchange(m_pressIgnored, false);
}

void DrawingToolInteractorStyle::OnMiddleButtonDown()
{
    if (!this->GetInteractor())
        return;
    const int *p = this->GetInteractor()->GetEventPosition();
    this->FindPokedRenderer(p[0], p[1]);
    if (this->CurrentRenderer)
        this->StartPan();   // the base class's middle release ends it
}
