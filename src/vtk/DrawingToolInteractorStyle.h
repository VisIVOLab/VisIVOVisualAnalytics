#ifndef DrawingToolInteractorStyle_h
#define DrawingToolInteractorStyle_h

#include <vtkInteractorStyleImage.h>

#include <Qt>

#include <functional>
#include <vector>

/**
 * Interactor style of a 2-D image while a pointer tool (region, ruler, PV path,
 * box pick) is armed, in every viewer.
 *
 * The left and right buttons belong to the tool — its observers on the
 * interactor read them — so the style must not change the colour range or zoom
 * with them. The wheel (and the trackpad scroll it arrives as) still zooms and
 * the middle button still pans: drawing on a small source needs both.
 *
 * While another button is held (a pan among them) a left press is not the
 * tool's: the style stops it, and its release, ahead of every tool observer.
 */
class DrawingToolInteractorStyle : public vtkInteractorStyleImage
{
public:
    static DrawingToolInteractorStyle *New();
    vtkTypeMacro(DrawingToolInteractorStyle, vtkInteractorStyleImage);

    void OnLeftButtonDown() override {}
    void OnLeftButtonUp() override {}
    void OnRightButtonDown() override {}
    void OnRightButtonUp() override {}
    void OnChar() override {}   // no 'r'/'w'/… shortcuts while drawing
    /// Pan without grabbing the focus, as the base class does: the tool's observers
    /// would miss every event until the middle button is up, a left release among
    /// them, and the box being drawn would stay on the pointer.
    void OnMiddleButtonDown() override;
    /// The gate on the left button stays on the interactor as long as the style does.
    void SetInteractor(vtkRenderWindowInteractor *iren) override;

    /// The buttons down now: Qt's own state, so that a release lost to a menu or a
    /// dialog cannot leave the tool locked. A test sets its own.
    std::function<Qt::MouseButtons()> heldButtons;

protected:
    DrawingToolInteractorStyle();

private:
    // Observers: true stops the event.
    bool gateLeftPress(vtkObject *, unsigned long, void *);
    bool gateLeftRelease(vtkObject *, unsigned long, void *);

    std::vector<unsigned long> m_gateTags;
    bool m_pressIgnored{ false };
};

#endif
