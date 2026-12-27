// Movie export (F3, #54) — partial class of vtkWindowCube.
//
// Record an animation of the cube as a video. Two modes:
//   * Channel scan — step through the velocity channels, rendering each 2-D
//     channel map (with any kinematic-model contour overlaid), the classic HI
//     "data movie".
//   * Camera orbit — rotate the 3-D camera a full turn around the volume.
//
// The frames are rendered at a size chosen in the dialog, not the window's:
// the view is read back from its own render window in tiles (renderFrame), so
// the window is never resized, and a frame of another shape than the window's
// shows the same scene, not a stretched one. The export is driven by a
// MovieExporter: one frame per turn of the event loop, PNGs written and the MP4
// encoded on other threads, a progress window that does not block the viewer and
// can cancel. The orbit uses a camera of its own (a copy of the one the view had
// at the start) that is put on the view's camera only while a frame is drawn and
// taken off again before the user's next event, so the view can be turned
// meanwhile; the frames are not a move for the refinement or for linked windows
// to follow (m_movieFrameActive).

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "app/BackendClient.h"
#include "FileSheet.h"
#include "MovieEncoder.h"
#include "LutColourBar.h"
#include "MovieExporter.h"
#include "MoviePlan.h"
#include "MovieSizeChooser.h"
#include "RaytraceViewport.h"
#include "RemoteRenderWidget.h"
#include "SaveViewDialog.h"
#include "SliceDetailPlan.h"
#include "ColourBarColumn.h"
#include "VolumeColorbar.h"

#include <vtkCamera.h>
#include <vtkCubeAxesActor.h>
#include <vtkOrientationMarkerWidget.h>
#include <QFontInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QStatusBar>
#include <QStackedWidget>
#include <vtkImageData.h>
#include <vtkRenderWindow.h>
#include <vtkRenderer.h>
#include <vtkRendererCollection.h>
#include <vtkSmartPointer.h>

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QImage>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QProgressDialog>
#include <QScopeGuard>
#include <QScopedValueRollback>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QtConcurrent>

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>

using namespace Qt::StringLiterals;

namespace {

// What an orbit's frames need: the camera the view had when the export began,
// the movie's own camera, and the slot the user's is saved in while a frame is
// drawn.
struct OrbitRun
{
    vtkSmartPointer<vtkCamera> base = vtkSmartPointer<vtkCamera>::New();
    vtkSmartPointer<vtkCamera> pose = vtkSmartPointer<vtkCamera>::New();
    vtkSmartPointer<vtkCamera> saved = vtkSmartPointer<vtkCamera>::New();
    double step = 0.0;                      ///< degrees between frames
    std::optional<ColourBarColumn::Snapshot> bar;   ///< the strip added to the frames, when asked
};

// What a scan needs: the channel the view showed, to put back, and the last failure.
struct ScanRun
{
    int firstChannel = 0;
    int originalChannel = -1;
    bool active = true;   ///< false once the frames are over: a fetch still on its way is dropped
};
}  // namespace

bool vtkWindowCube::movieRunning() const
{
    return (this->m_movieExporter && this->m_movieExporter->running()) || this->seriesMovieRunning()
            || this->seriesMovieEncoding();
}

void vtkWindowCube::cancelMovieExport()
{
    // A movie over the run's outputs goes on in the window that replaces this one: only
    // a window closed by the user, with no step taken, ends it.
    this->cancelSeriesMovie();
    if (this->m_movieExporter)
        this->m_movieExporter->cancel();
    if (this->m_movieProgress)
        this->m_movieProgress->close();
}

// The 3-D view as a picture of @p frameSize, drawn here: the scene read back in tiles
// (renderFrame), and the colour bars in a strip beside it, as in the view: the scene
// takes the frame less the strip, so the frame keeps its size. The orbit and the movie
// of a run's outputs record the view with this. @p streamed is the picture the server
// drew, for a view rendered there (it is not drawn here).
QImage vtkWindowCube::renderView3dFrame(const QSize &frameSize,
                                        const std::optional<ColourBarColumn::Snapshot> &bar,
                                        const std::function<void(bool)> &camera, QString *error,
                                        const QImage &streamed)
{
    auto *rw = this->ui->vtkCube->renderWindow();
    auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
    if (!ren && streamed.isNull()) {
        if (error)
            *error = u"The 3-D view is not available."_s;
        return QImage();
    }
    // The bars were laid out beside the view the user sees: the server's when it draws it.
    const QSize view = (!streamed.isNull() && this->m_remoteRenderWidget)
            ? this->m_remoteRenderWidget->size() : this->ui->vtkCube->size();
    const double scale = view.height() > 0 ? double(frameSize.height()) / view.height() : 1.0;
    int strip = bar ? int(std::lround(bar->width * scale)) : 0;
    if (strip > frameSize.width() / 3)
        strip = 0;   // a frame too narrow for its bars has none rather than a sliver of scene
    const QSize sceneSize(std::max(16, frameSize.width() - strip), frameSize.height());
    // A view drawn on the server is the picture it streamed, fitted into the scene's room.
    const QImage image = streamed.isNull()
            ? visivo::renderexport::renderFrame(rw, ren, sceneSize, camera, error)
            : visivo::seriesmovie::letterbox(streamed, sceneSize,
                                             bar ? bar->background : QColor(Qt::black));
    if (image.isNull() || !bar || strip <= 0)
        return image;
    return this->withBarStrip(image, frameSize, *bar, view.height(), scale);
}

// @p scene with the strip of colour bars to its right, in a frame of @p frameSize.
QImage vtkWindowCube::withBarStrip(const QImage &scene, const QSize &frameSize,
                                   const ColourBarColumn::Snapshot &bar, int viewHeight,
                                   double scale)
{
    QImage framed(frameSize, QImage::Format_RGB32);
    framed.fill(bar.background);
    QPainter painter(&framed);
    painter.drawImage(0, 0, scene);
    painter.translate(scene.width(), 0);
    painter.scale(scale, scale);
    ColourBarColumn::paint(painter, QSize(bar.width, viewHeight), bar);
    painter.end();
    return framed;
}

// A frame of the 2-D Slice, for the channel scan and the movie of a run's outputs: the pane
// as it stands on screen, its colour bars with it (#1080, #1086).
QImage vtkWindowCube::renderSliceFrame(const QSize &frameSize, QString *error)
{
    auto *rw = this->ui->vtkImage->renderWindow();
    auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
    // The bar follows its table on the next turn of the loop: the frame is taken now.
    this->m_sliceBar->ensureCurrent();
    // So do the contours, on a worker.
    this->finishContours();
    return LutColourBar::frameWithBars(rw, ren, this->ui->vtkImage, frameSize, error,
                                       [this](double scale) { m_sliceExportScale = scale; });
}

// The progress window of a movie: it does not block, the viewer stays in use, and its
// Cancel stops the exporter. Shared by every mode.
// It is a tool window of the cube window that never takes the keyboard. An ordinary dialog
// does: while it is shown the cube window is not the key one, and when it closes macOS hands
// the key to another window of the application (the Data Hub) and raises it over the cube.
QProgressDialog *vtkWindowCube::makeMovieProgress(visivo::MovieExporter *exporter)
{
    auto *progress = new QProgressDialog(u"Starting…"_s, u"Cancel"_s, 0, 1000, this);
    progress->setWindowTitle(u"Export Movie"_s);
    progress->setWindowModality(Qt::NonModal);
    progress->setWindowFlags((progress->windowFlags() & ~Qt::WindowType_Mask) | Qt::Tool
                             | Qt::WindowDoesNotAcceptFocus);
    progress->setAttribute(Qt::WA_ShowWithoutActivating);
    progress->setAutoClose(false);
    progress->setAutoReset(false);
    progress->setMinimumDuration(0);
    progress->setMinimumWidth(380);
    progress->setAttribute(Qt::WA_DeleteOnClose);
    QObject::connect(progress, &QProgressDialog::canceled, exporter,
                     &visivo::MovieExporter::cancel);
    // When the last tool window of the cube goes (the movie ended, was cancelled or failed:
    // every mode ends here), macOS makes the application's main window, the Data Hub, the
    // key one and raises it over the cube. The cube is put back in front once that is done,
    // while the application is the one the user is in. The window it stands on at that moment:
    // a time series moves it from window to window.
    const auto cubeBack = [progress]() {
        if (auto *cube = qobject_cast<vtkWindowCube *>(progress->parentWidget()))
            cube->keepInFront();
    };
    QObject::connect(progress, &QDialog::finished, progress, cubeBack);   // closed
    QObject::connect(progress, &QProgressDialog::canceled, progress, cubeBack);   // Cancel hides it
    QObject::connect(exporter, &visivo::MovieExporter::progressed, progress,
                     [progress](double fraction, const QString &text) {
        progress->setLabelText(text);
        progress->setValue(int(fraction * 1000.0));
    });
    return progress;
}

void vtkWindowCube::keepInFront()
{
    // The system's hand-over comes some moments after the window or dialog closes (the Data
    // Hub was seen in front for up to a second): at once, and again as it settles. Each time
    // only if the cube is still shown, nothing modal stands over it and the application is
    // the one the user is in.
    const QPointer<vtkWindowCube> self(this);
    const auto front = [self]() {
        if (self && self->isVisible() && !QApplication::activeModalWidget()
            && QGuiApplication::applicationState() == Qt::ApplicationActive) {
            self->raise();
            self->activateWindow();
        }
    };
    front();
    for (const int ms : { 0, 250, 700 })
        QTimer::singleShot(ms, this, front);
}

void vtkWindowCube::showExportMovieDialog()
{
    // The form and the pickers after it are sheets of this window: the rest of the application
    // stays in use while they are open, and the Data Hub can close this window meanwhile.
    // After each of them, `self` says whether this window is still there. The form is on the
    // heap, a child of this window, so that closing the window cannot delete it twice.
    const QPointer<vtkWindowCube> self(this);
    // A second request for the same window (its menu from the global menu bar) waits for the
    // first: one form, one picker at a time.
    if (this->property("exportMovieOpen").toBool())
        return;
    this->setProperty("exportMovieOpen", true);
    const auto released = qScopeGuard([self]() {
        if (self)
            self->setProperty("exportMovieOpen", false);
    });
    if (this->movieRunning()) {
        QMessageBox::information(this, u"Export Movie"_s,
                                 u"A movie is being exported. Cancel it from its progress window "
                                 u"to start another."_s);
        return;
    }
    const int nz = this->remoteDatasetDepth;
    if (nz <= 0) {
        QMessageBox::warning(this, u"Export Movie"_s, u"Cube geometry is not available yet."_s);
        return;
    }

    auto *dlgPtr = new QDialog(this);
    QDialog &dlg = *dlgPtr;
    dlg.setWindowTitle(u"Export Movie"_s);
    auto *form = new QFormLayout(&dlg);

    // A run's outputs (#826): the timeline's series, when this volume has one.
    const bool hasSeries = visivo::volseries::hasTimeline(m_series);
    const int nOut = hasSeries ? static_cast<int>(m_series.paths.size()) : 0;
    // Only the modes that apply here: a scan needs a spectral axis (a simulation volume has a
    // slice axis, not channels), a time series needs outputs. The last mode used is kept for
    // the next movie, as the frame size is.
    using visivo::seriesmovie::ExportMode;
    static ExportMode lastMode = ExportMode::ChannelScan;
    const QVector<ExportMode> offered =
            visivo::seriesmovie::offeredModes(!m_simulationVolume, nz, hasSeries);
    auto *mode = new QComboBox(&dlg);
    for (ExportMode m : offered)
        mode->addItem(visivo::seriesmovie::modeLabel(m), int(m));
    mode->setCurrentIndex(visivo::seriesmovie::startModeIndex(offered, lastMode));
    form->addRow(u"Mode"_s, mode);
    const auto modeNow = [mode]() { return ExportMode(mode->currentData().toInt()); };

    auto *chStart = new QSpinBox(&dlg);
    chStart->setRange(1, nz);
    chStart->setValue(1);
    auto *chEnd = new QSpinBox(&dlg);
    chEnd->setRange(1, nz);
    chEnd->setValue(nz);
    form->addRow(u"First channel"_s, chStart);
    form->addRow(u"Last channel"_s, chEnd);

    auto *orbitFrames = new QSpinBox(&dlg);
    orbitFrames->setRange(8, 1440);
    orbitFrames->setValue(120);
    form->addRow(u"Orbit frames (360°)"_s, orbitFrames);

    // The time series' own rows: which outputs, what is drawn, what stays fixed.
    auto *outFirst = new QSpinBox(&dlg);
    auto *outLast = new QSpinBox(&dlg);
    auto *outStride = new QSpinBox(&dlg);
    auto *source = new QComboBox(&dlg);
    auto *ownRange = new QCheckBox(u"Each output's own colour range"_s, &dlg);
    auto *stamp = new QCheckBox(u"Stamp the time and the output"_s, &dlg);
    if (hasSeries) {
        outFirst->setRange(1, nOut);
        outFirst->setValue(1);
        outLast->setRange(1, nOut);
        outLast->setValue(nOut);
        outStride->setRange(1, std::max(1, nOut));
        outStride->setValue(1);
        outFirst->setToolTip(u"Position in the run's outputs (1 to %1)."_s.arg(nOut));
        outLast->setToolTip(outFirst->toolTip());
        outStride->setToolTip(u"Every n-th output: 2 takes every other one."_s);
        // The panes on screen, by their titles, and all of them as laid out: nothing has to
        // be rearranged before the export.
        const auto panes = this->seriesMoviePanes();
        for (const auto &p : panes)
            source->addItem(p.second, p.first);
        const bool rayTraced = m_renderStack && m_renderStack->currentWidget() == m_rtView;
        bool allSupported = false;
        this->seriesMovieScreenKeys(&allSupported);
        if (panes.size() > 1 && !rayTraced && allSupported)
            source->addItem(u"All panes as laid out"_s, visivo::seriesmovie::kAllPanes);
        // The pane the user is on.
        const int onActive = source->findData(m_activePane);
        source->setCurrentIndex(onActive >= 0 ? onActive : 0);
        ownRange->setToolTip(u"Off: the colour range shown now holds for every frame, so the "
                             u"frames compare. On: each output is coloured over its own data."_s);
        stamp->setChecked(true);
        form->addRow(u"First output"_s, outFirst);
        form->addRow(u"Last output"_s, outLast);
        form->addRow(u"Every n-th output"_s, outStride);
        form->addRow(u"View to record"_s, source);
        form->addRow(QString(), ownRange);
        form->addRow(QString(), stamp);
    } else {
        // Not in the form: they would stand over it.
        for (QWidget *w : std::initializer_list<QWidget *>{ outFirst, outLast, outStride, source,
                                                             ownRange, stamp })
            w->hide();
    }

    // Last choice kept for the next movie of this session.
    static QSize lastSize(1920, 1080);
    auto *size = new visivo::MovieSizeChooser(lastSize, &dlg);
    form->addRow(u"Frame size"_s, size);

    auto *fps = new QSpinBox(&dlg);
    fps->setRange(1, 60);
    fps->setValue(15);
    form->addRow(u"Frames per second"_s, fps);

    // The colour bar of the 3-D view, drawn onto the orbit's frames.
    const bool haveBar = this->m_barColumn3d && !this->m_barColumn3d->snapshot().bars.isEmpty();
    auto *bar = new QCheckBox(u"Colour bar"_s, &dlg);   // in a strip beside the picture
    bar->setChecked(haveBar);
    bar->setEnabled(haveBar);
    bar->setToolTip(haveBar ? u"Draw the colour bar of the 3-D view on the frames."_s
                            : u"The 3-D view shows no colour bar."_s);
    form->addRow(QString(), bar);

    auto *note = new QLabel(&dlg);
    note->setWordWrap(true);
    form->addRow(note);

    auto syncRows = [&]() {
        const bool scan = (modeNow() == ExportMode::ChannelScan);
        const bool run = (modeNow() == ExportMode::TimeSeries);
        // Only the rows of the mode chosen are in the dialog.
        form->setRowVisible(chStart, scan);
        form->setRowVisible(chEnd, scan);
        form->setRowVisible(orbitFrames, modeNow() == ExportMode::CameraOrbit);
        if (hasSeries) {
            for (QWidget *w : std::initializer_list<QWidget *>{ outFirst, outLast, outStride,
                                                                 source, ownRange, stamp })
                form->setRowVisible(w, run);
        }
        // The colour bars stand beside the 3-D view's picture: an orbit's, or a 3-D pane's.
        const int pane = source->currentIndex() >= 0 ? source->currentData().toInt()
                                                     : visivo::seriesmovie::kAllPanes;
        const bool pane3d = pane >= 0 && pane < 4 && m_slots[pane].view.kind == ViewId::View3D;
        form->setRowVisible(bar, modeNow() == ExportMode::CameraOrbit || (run && pane3d));
        const int frames = scan ? std::abs(chEnd->value() - chStart->value()) + 1
                : run ? static_cast<int>(visivo::seriesmovie::outputs(
                                                 nOut, m_seriesAvailable, outFirst->value() - 1,
                                                 outLast->value() - 1, outStride->value()).size())
                      : orbitFrames->value();
        const QSize px = size->size();
        note->setText(u"%1 frames of %2 × %3, %4 s at %5 fps. %6"_s
                              .arg(frames).arg(px.width()).arg(px.height())
                              .arg(double(frames) / fps->value(), 0, 'f', 1).arg(fps->value())
                              .arg(visivo::MovieEncoder::outputNote()));
        // Resized where it stands: adjustSize() on a window that is open puts it back in the
        // middle of the screen (choosing Custom size moved it).
        const QPoint at = dlg.pos();
        dlg.resize(dlg.sizeHint().expandedTo(dlg.minimumSizeHint()));
        if (dlg.isVisible())
            dlg.move(at);
    };
    QObject::connect(mode, &QComboBox::currentIndexChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(chStart, &QSpinBox::valueChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(chEnd, &QSpinBox::valueChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(orbitFrames, &QSpinBox::valueChanged, &dlg, [syncRows](int) { syncRows(); });
    for (QSpinBox *spin : { outFirst, outLast, outStride })
        QObject::connect(spin, &QSpinBox::valueChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(source, &QComboBox::currentIndexChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(fps, &QSpinBox::valueChanged, &dlg, [syncRows](int) { syncRows(); });
    QObject::connect(size, &visivo::MovieSizeChooser::sizeChanged, &dlg,
                     [syncRows](const QSize &) { syncRows(); });
    syncRows();
    dlg.adjustSize();   // before it is open: it has no place yet

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    buttons->button(QDialogButtonBox::Ok)->setText(u"Export…"_s);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    form->addRow(buttons);

    // A sheet of this window, like the save panel that follows: the key stays with the cube
    // window all through, so the Data Hub is never handed it in between (#836).
    dlg.setWindowModality(Qt::WindowModal);
    const int formResult = dlg.exec();
    if (!self)
        return;   // the window went while the form was open, and the form with it
    dlgPtr->deleteLater();
    if (formResult != QDialog::Accepted)
        return;

    // Everything the form says is read now, before anything else can run.
    const ExportMode chosen = modeNow();
    lastMode = chosen;
    const bool scan = (chosen == ExportMode::ChannelScan);
    fps->interpretText();   // a rate typed and not yet confirmed still counts
    const int fpsVal = fps->value();
    const QSize frameSize = visivo::movie::evenSize(size->size());
    lastSize = size->size();
    const int firstChannel = std::min(chStart->value(), chEnd->value()) - 1;   // 0-based
    const int lastChannel = std::max(chStart->value(), chEnd->value()) - 1;
    const int orbitCount = orbitFrames->value();
    const bool drawBar = bar->isChecked() && haveBar;
    const int firstOutput = outFirst->value(), lastOutput = outLast->value(),
              outputStride = outStride->value();
    const int sourceIndex = source->currentIndex();
    const int sourcePane = source->currentData().toInt();
    const bool perOutputRange = ownRange->isChecked(), stampOutputs = stamp->isChecked();
    if (const QString problem = visivo::movie::sizeProblem(frameSize); !problem.isEmpty()) {
        QMessageBox::warning(this, u"Export Movie"_s, problem);
        return;
    }

    // Pick the output: MP4 if ffmpeg is available, else a folder for the frames.
    const auto chooseOutput = [this](const QString &kind) {
        QString output;
        if (!visivo::MovieEncoder::ffmpegPath().isEmpty()) {
            const QString base = QFileInfo(this->filepath).completeBaseName();
            // A full path: a bare name opened the picker in the process's working
            // directory (the source tree, when launched from a build).
            const QString dir = visivo::MovieEncoder::defaultFolder();
            // A sheet of this window: when it closes the key goes straight back here, not
            // to the Data Hub (#836).
            output = visivo::runFileSheet(
                    this, visivo::FileSheetKind::SaveFile, u"Export movie as"_s,
                    QDir(dir).filePath(QStringLiteral("%1_%2.mp4").arg(base, kind)),
                    u"MP4 video (*.mp4)"_s);
            if (!output.isEmpty() && !visivo::MovieEncoder::isMovieFile(output))
                output += u".mp4"_s;
        } else {
            output = visivo::runFileSheet(this, visivo::FileSheetKind::Folder,
                                          u"Save PNG frames to folder"_s,
                                          visivo::MovieEncoder::defaultFolder());
        }
        return output;
    };

    if (chosen == ExportMode::TimeSeries) {
        // The outputs of the run (#826): the window steps through them itself.
        visivo::seriesmovie::Options opt;
        opt.outputs = visivo::seriesmovie::outputs(nOut, m_seriesAvailable, firstOutput - 1,
                                                   lastOutput - 1, outputStride);
        if (sourceIndex < 0) {
            QMessageBox::information(this, u"Export Movie"_s,
                                     u"No pane is on screen to record: show one, then export again."_s);
            return;
        }
        opt.pane = sourcePane;
        opt.paneKey = opt.pane == visivo::seriesmovie::kAllPanes ? QString()
                                                                 : this->seriesMoviePaneKey(opt.pane);
        if (opt.pane == visivo::seriesmovie::kAllPanes)
            opt.allKeys = this->seriesMovieScreenKeys(nullptr);
        opt.range = perOutputRange ? visivo::seriesmovie::RangePolicy::PerOutput
                                   : visivo::seriesmovie::RangePolicy::Fixed;
        opt.stampTime = opt.stampOutput = stampOutputs;
        opt.barStrip = drawBar;
        opt.frameSize = frameSize;
        opt.fps = fpsVal;
        if (opt.outputs.isEmpty()) {
            QMessageBox::information(this, u"Export Movie"_s,
                                     u"None of the chosen outputs can be opened."_s);
            return;
        }
        if (const QString problem = this->seriesMovieSourceProblem(opt.pane); !problem.isEmpty()) {
            QMessageBox::information(this, u"Export Movie"_s, problem);
            return;
        }
        opt.output = chooseOutput(u"outputs"_s);
        if (!self || opt.output.isEmpty())
            return;
        QString why;
        if (!this->startSeriesMovie(opt, &why))
            QMessageBox::warning(this, u"Export Movie"_s, why);
        return;
    }

    // Frames are read from the view AS SHOWN: the 2-D Slice for a scan, the 3-D
    // view for an orbit. It has to be on screen (off screen its widget keeps a
    // placeholder size), and the slice wearing a map would record the map at
    // every "channel".
    if (scan && !m_sliceBackdropProductId.isEmpty()) {
        QMessageBox::information(this, u"Export Movie"_s,
                u"The 2-D Slice is showing a map, not the channels. Choose 2D Slice in its "
                u"pane menu, then export the channel scan."_s);
        return;
    }
    const ViewId needed = scan ? ViewId::Slice2D : ViewId::View3D;
    bool neededOnScreen = false;
    for (int i = 0; i < 4; ++i)
        if (m_slots[i].view.kind == needed && m_slots[i].frame && m_slots[i].frame->isVisible())
            neededOnScreen = true;
    if (!neededOnScreen) {
        QMessageBox::information(this, u"Export Movie"_s,
                scan ? u"The channel scan records the 2-D Slice as it is on screen: show it in "
                       u"a pane, then export again."_s
                     : u"The orbit records the 3-D view as it is on screen: show it in a pane, "
                       u"then export again."_s);
        return;
    }
    if (!scan) {
        // The server's picture and the ray-traced one are not this window's: the
        // first has no frames to read back here, the second has its own Movie.
        const bool remote = this->m_renderStack && this->m_renderStack->currentIndex() == 1
                && this->m_remoteRenderWidget;
        if (remote || (this->m_renderStack && this->m_renderStack->currentWidget() == this->m_rtView)) {
            QMessageBox::information(this, u"Export Movie"_s,
                    remote ? u"The orbit records the 3-D view rendered on this machine. Switch "
                             u"the render mode to Local, then export again."_s
                           : u"The ray-traced view makes its movies from its own Movie… "
                             u"button, which renders them on the backend."_s);
            return;
        }
    }
    const int c0 = firstChannel;
    const int c1 = lastChannel;
    const int nFrames = scan ? (c1 - c0 + 1) : orbitCount;
    if (nFrames < 1)
        return;

    const QString output = chooseOutput(scan ? u"channels"_s : u"orbit"_s);
    if (!self || output.isEmpty())
        return;

    visivo::MovieExporter::Job job;
    job.frames = nFrames;
    job.fps = fpsVal;
    job.size = frameSize;
    job.output = output;

    // The exporter and its progress window outlive this call: the movie goes on
    // in the event loop while the viewer is used.
    if (!this->m_movieExporter)
        this->m_movieExporter = new visivo::MovieExporter(this);
    visivo::MovieExporter *exporter = this->m_movieExporter;

    // Why the last frame that failed did; said with the movie's own message.
    auto lastError = std::make_shared<QString>();
    if (scan) {
        auto run = std::make_shared<ScanRun>();
        run->firstChannel = c0;
        job.begin = [self, run](QString *why) {
            if (!self || !self->ui->vtkImage->renderWindow()) {
                if (why)
                    *why = u"The 2-D view is not available."_s;
                return false;
            }
            run->originalChannel = self->ui->spinSlice ? self->ui->spinSlice->value() - 1 : -1;
            self->m_movieSliceCamera = self->sliceCameraPose();
            self->m_movieSliceCameraArmed = false;
            self->m_movieSliceCameraIndex = -1;
            self->hideSliceDetail();
            self->m_sliceDetailSuspended = true;
            return true;
        };
        job.frame = [self, run, lastError, frameSize](int i, visivo::MovieExporter::FrameDone done) {
            if (!self) {
                done(QImage());
                return;
            }
            // The channel is fetched on a worker: the viewer is not held up by the
            // backend, and the frame is drawn when it has arrived.
            if (!self->ui->vtkImage->isVisible()) {
                *lastError = u"The 2-D Slice is no longer on screen."_s;
                done(QImage());
                return;
            }
            const int ch = run->firstChannel + i;
            const QString url = self->remoteBackendUrl, dataset = self->remoteDatasetId,
                          session = self->remoteSessionId, token = self->remoteBackendToken;
            auto *watcher = new QFutureWatcher<RemoteCubeSliceResult>(self.data());
            QObject::connect(watcher, &QFutureWatcher<RemoteCubeSliceResult>::finished, self.data(),
                             [self, run, lastError, watcher, done, frameSize]() {
                const RemoteCubeSliceResult r = watcher->result();
                watcher->deleteLater();
                if (!self || !run->active)
                    return;   // the movie ended meanwhile (cancelled): nothing to draw
                if (!r.valid || !r.imageData) {
                    *lastError = r.errorMessage;
                    done(QImage());   // skip a bad channel rather than abort the whole movie
                    return;
                }
                const QScopedValueRollback<bool> frame(self->m_movieFrameActive, true);
                self->applyRemoteSliceResult(r);   // draws the slice (+ 2-D model contour)
                QString error;
                const QImage image = self->renderSliceFrame(frameSize, &error);
                if (image.isNull())
                    *lastError = error;
                done(image);
            });
            watcher->setFuture(QtConcurrent::run([url, dataset, ch, session, token]() {
                return fetchRemoteFieldSlice(url, dataset, ch, session, token, u"z"_s);
            }));
        };
        job.end = [self, run]() {
            run->active = false;
            if (!self || self->m_movieTeardown)
                return;
            self->m_sliceDetailSuspended = false;
            if (self->m_lodSettleTimer)
                self->m_lodSettleTimer->start();
            // Put back the channel the user was viewing before the scan.
            // The pan and zoom come back now, so a reload that fails leaves them; and
            // again when the reload of the channel is drawn (it refits).
            if (self->m_movieSliceCamera)
                self->applySliceCameraPose(*self->m_movieSliceCamera);
            if (run->originalChannel >= 0 && self->m_movieSliceCamera) {
                self->m_movieSliceCameraArmed = true;
                self->m_movieSliceCameraIndex = run->originalChannel;
                self->requestRemoteSlice(run->originalChannel);
            } else {
                self->m_movieSliceCamera.reset();
            }
        };
    } else {
        auto run = std::make_shared<OrbitRun>();
        run->step = 360.0 / nFrames;
        if (drawBar)
            run->bar = this->m_barColumn3d->snapshot();
        job.begin = [self, run](QString *why) {
            auto *rw = self ? self->ui->vtkCube->renderWindow() : nullptr;
            auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
            if (!ren || !ren->GetActiveCamera()) {
                if (why)
                    *why = u"The 3-D view is not available."_s;
                return false;
            }
            // The orbit starts from the view as it is now; the user may turn the
            // view meanwhile, the movie goes on from its own copy.
            run->base->DeepCopy(ren->GetActiveCamera());
            // A refine landing mid-movie would change the detail between frames.
            if (self->m_lodSettleTimer)
                self->m_lodSettleTimer->stop();
            return true;
        };
        job.frame = [self, run, lastError, frameSize](int i, visivo::MovieExporter::FrameDone done) {
            auto *rw = self ? self->ui->vtkCube->renderWindow() : nullptr;
            auto *ren = rw ? rw->GetRenderers()->GetFirstRenderer() : nullptr;
            if (!ren || !self->ui->vtkCube->isVisible()) {
                *lastError = u"The 3-D view is no longer on screen."_s;
                done(QImage());
                return;
            }
            run->pose->DeepCopy(run->base);
            run->pose->Azimuth(run->step * i);
            const QScopedValueRollback<bool> frame(self->m_movieFrameActive, true);
            QString error;
            const QImage image = self->renderView3dFrame(
                    frameSize, run->bar,
                    [&](bool on) {
                        vtkCamera *camera = ren->GetActiveCamera();
                        if (on) {
                            run->saved->DeepCopy(camera);   // the user's, put back below
                            camera->DeepCopy(run->pose);
                            ren->ResetCameraClippingRange();
                        } else {
                            camera->DeepCopy(run->saved);
                        }
                    },
                    &error);
            if (image.isNull())
                *lastError = error;
            done(image);
        };
        job.end = [self]() {
            if (!self || self->m_movieTeardown)
                return;
            // The refinement is the user's again; the view was never moved.
            if (self->m_lodSettleTimer)
                self->m_lodSettleTimer->start();
        };
    }

    QString why;
    if (!exporter->start(std::move(job), &why)) {
        QMessageBox::warning(this, u"Export Movie"_s, why);
        return;
    }

    // A progress window that does not block: the viewer stays in use.
    QProgressDialog *progress = this->makeMovieProgress(exporter);
    this->m_movieProgress = progress;
    const QPointer<QProgressDialog> shown(progress);
    QObject::connect(exporter, &visivo::MovieExporter::finished, this,
                     [self, shown, lastError](bool ok, bool cancelled, const QString &message) {
        if (shown)
            shown->close();
        if (!self)
            return;
        QString text = message;
        if (!ok && !cancelled && !lastError->isEmpty())
            text += u"\n\n"_s + *lastError;
        if (ok || cancelled)
            self->statusBar()->showMessage(text, 8000);
        else
            QMessageBox::warning(self, u"Export Movie"_s, text);
    }, Qt::SingleShotConnection);
    progress->show();
    this->keepInFront();   // the dialogs that led here are gone: the Data Hub is not to come over the cube
    this->statusBar()->showMessage(
            u"Exporting a movie in the background: %1 frames of %2 × %3."_s
                    .arg(nFrames).arg(frameSize.width()).arg(frameSize.height()),
            5000);
}

// Save View As… (#528). What the 3-D view shows, as a figure: the render is read back
// at the size asked for, with a transparent background if wanted; a PDF or SVG gets
// the axes box, the colour bar and the title as vectors over it. Remote: the frame
// the server last streamed, as it is.
void vtkWindowCube::saveViewAs3d()
{
    if (!this->view3dVisible()) {
        QMessageBox::information(this, u"Save View As"_s,
                                 u"The 3-D view is not shown. Show it in the pane layout first."_s);
        return;
    }
    const bool remote = this->m_renderStack && this->m_renderStack->currentIndex() == 1
            && this->m_remoteRenderWidget;
    if (this->m_renderStack && this->m_renderStack->currentWidget() == this->m_rtView) {
        QMessageBox::information(this, u"Save View As"_s,
                                 u"The ray-traced view saves its pictures from its own "
                                 u"output controls, at up to 8K."_s);
        return;
    }

    visivo::SaveViewSource source;
    source.name = QFileInfo(this->filepath).completeBaseName();
    if (remote) {
        source.view = this->m_remoteRenderWidget;
        source.frame = this->m_remoteRenderWidget->currentFrame();
    } else {
        source.view = ui->vtkCube;
        source.window = ui->vtkCube->renderWindow();
        source.renderer = source.window ? source.window->GetRenderers()->GetFirstRenderer()
                                        : nullptr;
        // Turning the axes off removes the actor from the renderer and leaves it
        // "visible", so only an actor that is in the scene is a box to draw.
        if (source.renderer && this->wcs3dAxesActor
            && source.renderer->HasViewProp(this->wcs3dAxesActor))
            source.axes = this->wcs3dAxesActor;
        // The box prints the labels of its axes, not the range it was given.
        source.axesBoxLabels = [this](visivo::renderexport::AxesBox &box) {
            for (std::size_t a = 0; a < 3; ++a) {
                for (std::size_t side = 0; side < 2; ++side) {
                    const QStringList &labels = this->m_wcs3dAxisLabels[a][side];
                    if (labels.isEmpty())
                        continue;
                    // A corner off the projection has no label: not the actor's 0 or 4.
                    // An axis of one value (one channel) prints it at both corners.
                    QString only;
                    qsizetype printed = 0;
                    for (const QString &text : labels)
                        if (!text.isEmpty()) {
                            only = text;
                            ++printed;
                        }
                    const bool single = printed == 1 && labels.first().isEmpty()
                            && labels.last().isEmpty();
                    box.loText[a][side] = single ? only
                            : (labels.first().isEmpty() ? u"-"_s : labels.first());
                    box.hiText[a][side] = single ? only
                            : (labels.last().isEmpty() ? u"-"_s : labels.last());
                }
            }
        };
        std::vector<vtkProp *> props;
        if (this->wcs3dAxesActor)
            props.push_back(this->wcs3dAxesActor);
        source.hideInScene = visivo::renderexport::sceneHider(std::move(props),
                                                              this->axesWidget.Get());
    }
    // The colour bars stand in a strip beside the view; a saved picture adds the same
    // strip (#682).
    if (this->m_barColumn3d) {
        const ColourBarColumn::Snapshot strip = this->m_barColumn3d->snapshot();
        if (!strip.bars.isEmpty()) {
            source.colourbar = [strip](QPainter &painter, const QSize &size) {
                ColourBarColumn::paint(painter, size, strip);
            };
            source.colourbarColumn = strip.width;
            source.colourbarBackground = strip.background;
        }
    }
    const QString saved = visivo::saveViewAs(source);
    if (!saved.isEmpty())
        this->statusBar()->showMessage(u"Saved %1"_s.arg(QDir::toNativeSeparators(saved)), 8000);
}
