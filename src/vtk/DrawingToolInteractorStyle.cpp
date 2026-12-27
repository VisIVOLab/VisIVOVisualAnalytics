#include "DrawingToolInteractorStyle.h"

#include <vtkObjectFactory.h>
#include <vtkRenderWindowInteractor.h>

vtkStandardNewMacro(DrawingToolInteractorStyle);

void DrawingToolInteractorStyle::OnMiddleButtonDown()
{
    if (!this->GetInteractor())
        return;
    const int *p = this->GetInteractor()->GetEventPosition();
    this->FindPokedRenderer(p[0], p[1]);
    if (this->CurrentRenderer)
        this->StartPan();   // the base class's middle release ends it
}
