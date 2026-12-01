#include "RemoteMomentWindow.h"

#include "ColourBarColumn.h"
#include "LutColourBar.h"
#include "WindowCloseShortcut.h"

#include "ColorMaps.h"
#include "DiagnosticsWindow.h"

#include <QApplication>
#include <QKeySequence>
#include <QMetaObject>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkCamera.h>
#include <vtkGenericOpenGLRenderWindow.h>
#include <vtkImageData.h>
#include <vtkImageMapToColors.h>
#include <vtkImageProperty.h>
#include <vtkImageSlice.h>
#include <vtkImageSliceMapper.h>
#include <vtkInteractorStyleImage.h>
#include <vtkLookupTable.h>
#include <vtkRenderer.h>
#include <vtkScalarBarActor.h>
#include <vtkTrivialProducer.h>

#include <QCloseEvent>
#include <QElapsedTimer>
#include <QMenu>
#include <QMenuBar>
#include <QStatusBar>
#include <QVBoxLayout>
#include <QWidget>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

namespace {
vtkSmartPointer<vtkImageData> createPlaceholderImageData()
{
    vtkSmartPointer<vtkImageData> image = vtkSmartPointer<vtkImageData>::New();
    image->SetExtent(0, 0, 0, 0, 0, 0);
    image->AllocateScalars(VTK_FLOAT, 1);
    image->SetScalarComponentFromFloat(0, 0, 0, 0, 0.f);
    return image;
}
}

RemoteMomentWindow::RemoteMomentWindow(const QString &backendUrl, const QString &datasetId,
                                       const QString &datasetPath, const QString &sessionId,
                                       const QString &backendToken,
                                       QWidget *parent)
    : QMainWindow(parent), backendUrl(backendUrl), datasetId(datasetId), datasetPath(datasetPath),
      sessionId(sessionId), backendToken(backendToken)
{
    // Cmd+W closes it, as the title bar's button does (WindowCloseShortcut.h).
    visivo::installCloseWindowShortcut(this);
    this->setAttribute(Qt::WA_DeleteOnClose);
    this->setWindowTitle(u"%1 [remote moment]"_s.arg(datasetPath));

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    this->vtkWidget = new QVTKOpenGLNativeWidget(central);
    layout->addWidget(this->vtkWidget);
    this->setCentralWidget(central);

    this->renderWindow->AddRenderer(this->renderer);
    this->renderer->SetBackground(0.21, 0.23, 0.25);
    this->renderer->GetActiveCamera()->ParallelProjectionOn();
    this->vtkWidget->setRenderWindow(this->renderWindow);
    this->vtkWidget->setEnableTouchEventProcessing(false);

    vtkNew<vtkInteractorStyleImage> style;
    this->renderWindow->GetInteractor()->SetInteractorStyle(style);

    this->lookupTable->SetNanColor(1., 1., 1., 1.);
    ColorMaps::SetColorMap(this->lookupTable);

    auto *initialImage = vtkImageData::SafeDownCast(this->imageSource->GetOutputDataObject(0));
    if (initialImage) {
        this->imageColors->SetInputData(initialImage);
    } else {
        this->imageColors->SetInputData(createPlaceholderImageData());
    }
    this->imageColors->SetLookupTable(this->lookupTable);
    vtkNew<vtkImageSliceMapper> mapper;
    mapper->SetInputConnection(this->imageColors->GetOutputPort());
    vtkNew<vtkImageSlice> actor;
    actor->SetMapper(mapper);
    actor->GetProperty()->SetInterpolationTypeToNearest();
    this->renderer->AddViewProp(actor);

    // In a strip beside the map, never over it (#682).
    auto *column = ColourBarColumn::wrap(this->vtkWidget);
    column->setBackground(QColor::fromRgbF(0.21, 0.23, 0.25));   // the renderer's
    this->colourBar = new LutColourBar(column, this);
    this->colourBar->setLookupTable(this->lookupTable);

    // ── View menu: Diagnostics + Command Palette (replicated across windows) ─
    auto *viewMenu = this->menuBar()->addMenu(u"View"_s);
    auto *actionDiagnostics = new QAction(u"Diagnostics"_s, this);
    actionDiagnostics->setToolTip(u"Open the application-wide diagnostics log window."_s);
    viewMenu->addAction(actionDiagnostics);
    QObject::connect(actionDiagnostics, &QAction::triggered, this,
                     []() { DiagnosticsWindow::showSingleton(); });

    auto *actionCommandPalette = new QAction(u"Command Palette…"_s, this);
    actionCommandPalette->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    actionCommandPalette->setShortcutContext(Qt::ApplicationShortcut);
    viewMenu->addAction(actionCommandPalette);
    QObject::connect(actionCommandPalette, &QAction::triggered, this, [this]() {
        for (QWidget *w : QApplication::topLevelWidgets()) {
            if (w->inherits("MainWindow")) {
                QMetaObject::invokeMethod(w, "openCommandPalette", Qt::QueuedConnection);
                return;
            }
        }
    });

    auto *momentMenu = this->menuBar()->addMenu(u"Moment"_s);
    const QList<QPair<int, QString>> momentOrders = {
        { 0, u"Moment 0 (Integrated intensity)"_s },
        { 1, u"Moment 1 (Mean velocity)"_s },
        { 2, u"Moment 2 (Velocity dispersion σ)"_s },
        { 8, u"Moment 8 (Peak value)"_s },
        { 10, u"Moment 10 (Minimum value)"_s },
    };
    for (const auto &entry : momentOrders) {
        // A plain local, not a structured binding: capturing one is C++20 and
        // MSVC refuses it in C++17.
        const int order = entry.first;
        auto *action = momentMenu->addAction(entry.second);
        QObject::connect(action, &QAction::triggered, this, [this, order]() { this->requestMoment(order); });
    }

    this->statusMessageClearTimer.setSingleShot(true);
    QObject::connect(&this->statusMessageClearTimer, &QTimer::timeout, this, [this]() {
        this->persistentStatusActive = false;
        this->statusBar()->clearMessage();
    });
    QObject::connect(&this->watcher, &QFutureWatcher<MomentMapComputeResult>::finished, this, [this]() {
        const int requestId = this->watcher.property("requestId").toInt();
        if (requestId != this->currentRequestId) {
            return;
        }

        const auto result = this->watcher.result();
        if (!result.valid || !result.imageData) {
            this->persistentStatusActive = false;
            this->statusMessageClearTimer.stop();
            this->statusBar()->showMessage(result.errorMessage.isEmpty()
                                                   ? u"Could not compute remote moment."_s
                                                   : result.errorMessage);
            return;
        }

        this->imageSource->SetOutput(result.imageData);
        auto *img = vtkImageData::SafeDownCast(this->imageSource->GetOutputDataObject(0));
        if (img) {
            this->imageColors->SetInputData(img);
        } else {
            qWarning() << "[vtk] Expected vtkImageData but got null or wrong type";
            return;
        }
        this->lookupTable->SetTableRange(result.imageRange[0], result.imageRange[1]);

        // Update title and colorbar to show the moment order and physical units.
        const int momentOrder = this->watcher.property("momentOrder").toInt();
        const QString unitSuffix = result.momentUnit.isEmpty()
                ? QString()
                : u" [%1]"_s.arg(result.momentUnit);
        this->setWindowTitle(u"%1  M%2%3"_s.arg(this->datasetPath).arg(momentOrder).arg(unitSuffix));
        this->colourBar->setTitle(result.momentUnit.isEmpty()
                                          ? u"M%1"_s.arg(momentOrder)
                                          : u"M%1 (%2)"_s.arg(momentOrder).arg(result.momentUnit));

        this->renderer->ResetCamera();
        this->renderWindow->Render();
        this->clearPersistentStatusMessage();

        // Show a non-blocking WCS warning in the status bar when the server had to sanitize
        // or degrade the WCS (e.g. dropped PC matrix, fell back to CDELT-only).
        if (result.wcsStatus != u"ok"_s) {
            const QString warnText = result.wcsWarningMessage.isEmpty()
                    ? u"WCS: %1"_s.arg(result.wcsStatus)
                    : u"WCS (%1): %2"_s.arg(result.wcsStatus, result.wcsWarningMessage);
            this->statusBar()->showMessage(warnText, 8000);
        }
    });

    this->requestMoment(0);
}

RemoteMomentWindow::~RemoteMomentWindow() = default;

void RemoteMomentWindow::closeEvent(QCloseEvent *event)
{
    if (this->watcher.isRunning()) {
        this->showPersistentStatusMessage(u"Computing moment..."_s);
        event->ignore();
        return;
    }

    QMainWindow::closeEvent(event);
}

void RemoteMomentWindow::requestMoment(int order)
{
    if (this->watcher.isRunning()) {
        return;
    }

    const int requestId = ++this->currentRequestId;
    this->watcher.setProperty("requestId", requestId);
    this->watcher.setProperty("momentOrder", order);
    this->showPersistentStatusMessage(u"Computing moment..."_s);
    // Mask ON with an auto (~3σ) threshold by default, mirroring the main
    // Compute Moment dialog so M1/M2 come out physically clean here too.
    // (channelStart/channelEnd keep their prior 0/0 defaults.)
    this->watcher.setFuture(QtConcurrent::run(
            &computeMomentMap,
            MomentMapComputeRequest { {}, this->datasetId, this->backendUrl, this->sessionId,
                                      this->backendToken, order, 0, 0,
                                      /*maskEnabled=*/true, /*thresholdValue=*/0.0,
                                      /*thresholdAuto=*/true }));
}

void RemoteMomentWindow::showPersistentStatusMessage(const QString &text, int minDurationMs)
{
    this->statusMessageClearTimer.stop();
    this->persistentStatusActive = true;
    this->statusMessageMinDurationMs = minDurationMs;
    this->statusMessageElapsed.restart();
    this->statusBar()->showMessage(text);
}

void RemoteMomentWindow::clearPersistentStatusMessage()
{
    if (!this->persistentStatusActive) {
        this->statusBar()->clearMessage();
        return;
    }

    const int remaining = this->statusMessageMinDurationMs - this->statusMessageElapsed.elapsed();
    if (remaining <= 0) {
        this->persistentStatusActive = false;
        this->statusBar()->clearMessage();
        return;
    }

    this->statusMessageClearTimer.start(remaining);
}
