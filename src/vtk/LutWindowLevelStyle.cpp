#include "LutWindowLevelStyle.h"

#include "WindowLevelDrag.h"

#include <QGuiApplication>

#include <vtkObjectFactory.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>

vtkStandardNewMacro(LutWindowLevelStyle);

// The left button is NOT passed to the base class: its OnLeftButtonDown starts
// the image-property window/level this style exists to replace. (The macOS
// trackpad's phantom presses are dealt with by the widget, which turns touch
// processing off, so a drag here is a deliberate one.)
//
// Shift+left-drag pans (the base class's shift-drag), for a trackpad or a Magic
// Mouse that has no middle button. Only the plain shift counts: ctrl and
// ctrl+shift would be the base class's spin and dolly, which an image has no use for.
void LutWindowLevelStyle::OnLeftButtonDown()
{
    if (!setRange || !this->GetInteractor())
        return;
    // The tool's drag (an arrow from its tip to its label) is not the display's.
    if (toolOwnsPress && toolOwnsPress())
        return;
    // A pan whose release was never seen: end it, or the base class stays in its pan state.
    if (m_panning) {
        m_panning = false;
        Superclass::OnLeftButtonUp();
    }
    // A middle pan or a right zoom is running and holds the interactor's focus, so this
    // press comes here and to no tool (#1108): it starts no colour-range drag either.
    if (this->GetState() != VTKIS_NONE)
        return;
    const bool toolArmed = panWithShift && !panWithShift();
    if (WindowLevelDrag::shiftPansPress(this->GetInteractor()->GetShiftKey() != 0,
                                        this->GetInteractor()->GetControlKey() != 0, toolArmed)) {
        m_panning = true;
        Superclass::OnLeftButtonDown();
        return;
    }
    const int *p = this->GetInteractor()->GetEventPosition();
    m_x0 = p[0];
    m_y0 = p[1];
    m_lo0 = getLo ? getLo() : 0.;
    m_hi0 = getHi ? getHi() : 1.;
    m_dragging = true;
    m_moved = false;
}

void LutWindowLevelStyle::OnLeftButtonUp()
{
    if (m_panning) {
        // The release ends the base class's pan whatever the keys are by now.
        m_panning = false;
        Superclass::OnLeftButtonUp();
        return;
    }
    const bool changed = m_dragging && m_moved;
    m_dragging = false;
    m_moved = false;
    // A plain click (a ruler point, a probe) is not a drag: nothing to refresh.
    if (changed && dragFinished)
        dragFinished();
}

void LutWindowLevelStyle::OnMouseMove()
{
    if (m_panning && !(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
        // A release the widget never saw: end the pan, as the drag below is.
        m_panning = false;
        Superclass::OnLeftButtonUp();
    }
    if (!m_dragging) {
        Superclass::OnMouseMove();   // pan/zoom in progress, hover: the base class's
        return;
    }
    // A release the widget never saw (the pointer left the window, a dialog took
    // the grab) would leave the drag running on plain hovering.
    if (!(QGuiApplication::mouseButtons() & Qt::LeftButton)) {
        m_dragging = false;
        m_moved = false;
        Superclass::OnMouseMove();
        return;
    }
    const int *p = this->GetInteractor()->GetEventPosition();
    int size[2] = { 1, 1 };
    if (auto *rw = this->GetInteractor()->GetRenderWindow())
        if (const int *s = rw->GetSize()) {
            size[0] = s[0];
            size[1] = s[1];
        }
    const auto range = WindowLevelDrag::rangeAfterDrag(m_lo0, m_hi0, p[0] - m_x0, p[1] - m_y0,
                                                       size[0], size[1]);
    m_moved = true;
    setRange(range[0], range[1]);
}

void LutWindowLevelStyle::OnChar()
{
    const char key = this->GetInteractor() ? this->GetInteractor()->GetKeyCode() : 0;
    if ((key == 'r' || key == 'R') && resetDisplay) {
        resetDisplay();
        return;
    }
    // An undo with nothing to undo comes down here, and the image style turns the camera on
    // "z" or "y" whatever the modifiers: the slice seen edge on.
    if (this->GetInteractor()
        && (this->GetInteractor()->GetControlKey() || this->GetInteractor()->GetAltKey()))
        return;
    Superclass::OnChar();
}
