// What an armed pointer tool's interactor style passes on to the view (issue #1102):
// wheel zoom and middle-drag pan, and nothing of the left and right buttons. A left
// press with another button held reaches no tool (#1108). No frame is drawn: the
// events go through the interactor and the camera is read back.
#include <QtTest/QtTest>

#include "CameraFraming.h"
#include "DrawingToolInteractorStyle.h"
#include "LutWindowLevelStyle.h"

#include <vtkCallbackCommand.h>
#include <vtkCamera.h>
#include <vtkCommand.h>
#include <vtkNew.h>
#include <vtkRenderWindow.h>
#include <vtkRenderWindowInteractor.h>
#include <vtkRenderer.h>

#include <cmath>

namespace {

struct View
{
    vtkNew<vtkRenderWindow> window;
    vtkNew<vtkRenderer> renderer;
    vtkNew<vtkRenderWindowInteractor> interactor;
    vtkNew<DrawingToolInteractorStyle> style;
    Qt::MouseButtons held{ Qt::LeftButton };   // what Qt would report at a left press

    View()
    {
        style->heldButtons = [this] { return held; };
        window->SetOffScreenRendering(1);
        window->SetSize(400, 300);
        window->AddRenderer(renderer);
        interactor->SetRenderWindow(window);
        interactor->SetEnableRender(false);
        interactor->SetInteractorStyle(style);
        auto *camera = renderer->GetActiveCamera();
        camera->ParallelProjectionOn();
        camera->SetPosition(0, 0, 10);
        camera->SetFocalPoint(0, 0, 0);
        camera->SetParallelScale(100.0);
    }

    vtkCamera *camera() { return renderer->GetActiveCamera(); }

    void send(unsigned long event, int x, int y)
    {
        interactor->SetEventInformation(x, y);
        interactor->InvokeEvent(event);
    }

    void drag(unsigned long press, unsigned long release)
    {
        send(press, 200, 150);
        send(vtkCommand::MouseMoveEvent, 240, 180);
        send(release, 240, 180);
    }

    bool cameraUntouched()
    {
        const double *fp = camera()->GetFocalPoint();
        return fp[0] == 0. && fp[1] == 0. && camera()->GetParallelScale() == 100.0;
    }
};

void countEvent(vtkObject *, unsigned long, void *clientData, void *)
{
    ++*static_cast<int *>(clientData);
}

} // namespace

class TestDrawingToolStyle : public QObject
{
    Q_OBJECT
private slots:
    void wheelZoomsWithTheSharedFactor()
    {
        View v;
        const double notch = visivo::framing::wheelZoomFactor(120.0);
        v.send(vtkCommand::MouseWheelForwardEvent, 200, 150);
        QVERIFY(std::abs(v.camera()->GetParallelScale() - 100.0 / notch) < 1e-9);
        v.send(vtkCommand::MouseWheelBackwardEvent, 200, 150);
        QVERIFY(std::abs(v.camera()->GetParallelScale() - 100.0) < 1e-9);
    }

    void middleDragPans()
    {
        View v;
        v.drag(vtkCommand::MiddleButtonPressEvent, vtkCommand::MiddleButtonReleaseEvent);
        const double *fp = v.camera()->GetFocalPoint();
        // The image follows the pointer: the camera goes the other way.
        QVERIFY(fp[0] < 0.);
        QVERIFY(fp[1] < 0.);
        QCOMPARE(v.camera()->GetParallelScale(), 100.0);
        QCOMPARE(v.style->GetState(), VTKIS_NONE);
    }

    void leftAndRightDragAreTheTools()
    {
        View v;
        v.drag(vtkCommand::LeftButtonPressEvent, vtkCommand::LeftButtonReleaseEvent);
        QVERIFY(v.cameraUntouched());
        v.drag(vtkCommand::RightButtonPressEvent, vtkCommand::RightButtonReleaseEvent);
        QVERIFY(v.cameraUntouched());
        QCOMPARE(v.style->GetState(), VTKIS_NONE);
    }

    void theToolsObserversStillSeeTheLeftButton()
    {
        View v;
        int presses = 0;
        vtkNew<vtkCallbackCommand> tool;
        tool->SetClientData(&presses);
        tool->SetCallback(&countEvent);
        v.interactor->AddObserver(vtkCommand::LeftButtonPressEvent, tool);
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        v.send(vtkCommand::LeftButtonReleaseEvent, 200, 150);
        QCOMPARE(presses, 1);
    }

    // A box being drawn when the middle button goes down: its release and the moves
    // must reach the tool while the pan runs.
    void theToolKeepsItsEventsDuringAPan()
    {
        View v;
        int releases = 0;
        int moves = 0;
        vtkNew<vtkCallbackCommand> release;
        release->SetClientData(&releases);
        release->SetCallback(&countEvent);
        v.interactor->AddObserver(vtkCommand::LeftButtonReleaseEvent, release);
        vtkNew<vtkCallbackCommand> move;
        move->SetClientData(&moves);
        move->SetCallback(&countEvent);
        v.interactor->AddObserver(vtkCommand::MouseMoveEvent, move);

        v.send(vtkCommand::LeftButtonPressEvent, 100, 100);
        v.send(vtkCommand::MiddleButtonPressEvent, 200, 150);
        v.send(vtkCommand::MouseMoveEvent, 240, 180);
        v.send(vtkCommand::LeftButtonReleaseEvent, 240, 180);
        QCOMPARE(releases, 1);
        QCOMPARE(moves, 1);
        QVERIFY(v.camera()->GetFocalPoint()[0] < 0.);
        v.send(vtkCommand::MiddleButtonReleaseEvent, 240, 180);
        QCOMPARE(v.style->GetState(), VTKIS_NONE);
    }

    // A region tool listens at its own priority, above the style's.
    void aLeftPressDuringAPanReachesNoTool()
    {
        View v;
        int seen = 0;
        vtkNew<vtkCallbackCommand> tool;
        tool->SetClientData(&seen);
        tool->SetCallback(&countEvent);
        v.interactor->AddObserver(vtkCommand::LeftButtonPressEvent, tool, 10.0f);
        v.interactor->AddObserver(vtkCommand::LeftButtonDoubleClickEvent, tool, 10.0f);
        v.interactor->AddObserver(vtkCommand::LeftButtonReleaseEvent, tool, 10.0f);

        v.send(vtkCommand::MiddleButtonPressEvent, 200, 150);
        v.held = Qt::MiddleButton | Qt::LeftButton;
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        v.send(vtkCommand::LeftButtonDoubleClickEvent, 200, 150);
        v.send(vtkCommand::MouseMoveEvent, 240, 180);
        QVERIFY(v.camera()->GetFocalPoint()[0] < 0.);   // the pan goes on
        v.send(vtkCommand::MiddleButtonReleaseEvent, 240, 180);
        v.held = Qt::NoButton;
        v.send(vtkCommand::LeftButtonReleaseEvent, 240, 180);
        QCOMPARE(seen, 0);

        // The next left click is the tool's again.
        v.held = Qt::LeftButton;
        v.send(vtkCommand::LeftButtonPressEvent, 100, 100);
        v.send(vtkCommand::LeftButtonReleaseEvent, 100, 100);
        QCOMPARE(seen, 2);
    }

    // The tools restore another style when they are put down: the gate goes with this one.
    void theGateLeavesWithTheStyle()
    {
        View v;
        int presses = 0;
        vtkNew<vtkCallbackCommand> tool;
        tool->SetClientData(&presses);
        tool->SetCallback(&countEvent);
        v.interactor->AddObserver(vtkCommand::LeftButtonPressEvent, tool);
        v.held = Qt::MiddleButton | Qt::LeftButton;
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        QCOMPARE(presses, 0);
        v.interactor->SetInteractorStyle(nullptr);
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        QCOMPARE(presses, 1);
        v.interactor->SetInteractorStyle(v.style);
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        QCOMPARE(presses, 1);
    }

    // A cube's map panes and an annotation being placed keep the image style, whose pan
    // takes the interactor's focus: the left press reaches the style alone.
    void theImageStyleStartsNoColourDragDuringAPan()
    {
        View v;
        vtkNew<LutWindowLevelStyle> image;
        int ranges = 0;
        image->setRange = [&ranges](double, double) { ++ranges; };
        v.interactor->SetInteractorStyle(image);
        v.send(vtkCommand::MiddleButtonPressEvent, 200, 150);
        v.send(vtkCommand::LeftButtonPressEvent, 200, 150);
        v.send(vtkCommand::MouseMoveEvent, 240, 180);
        QCOMPARE(ranges, 0);
        QVERIFY(v.camera()->GetFocalPoint()[0] < 0.);   // the pan goes on
        v.send(vtkCommand::LeftButtonReleaseEvent, 240, 180);
        v.send(vtkCommand::MiddleButtonReleaseEvent, 240, 180);
        QCOMPARE(image->GetState(), VTKIS_NONE);
    }

    void charKeysDoNothing()
    {
        View v;
        v.camera()->SetFocalPoint(5, 5, 0);
        v.interactor->SetKeyCode('r');
        v.send(vtkCommand::CharEvent, 200, 150);
        QCOMPARE(v.camera()->GetFocalPoint()[0], 5.0);
        QCOMPARE(v.camera()->GetParallelScale(), 100.0);
    }
};

QTEST_GUILESS_MAIN(TestDrawingToolStyle)
#include "test_drawing_tool_style.moc"
