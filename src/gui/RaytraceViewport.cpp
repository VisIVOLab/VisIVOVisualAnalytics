#include "RaytraceViewport.h"

#include "RemoteCameraPreset.h"

#include "CameraFraming.h"

#include <QShowEvent>

#include "BackendLocality.h"
#include "OrbitPath.h"
#include "ParticleSplatDefaults.h"
#include "RaytraceSettingsPanel.h"
#include "RequestProgressWatch.h"
#include "app/BackendClient.h"
#include "app/BackendHeaders.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QStackedLayout>
#include <QMouseEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;

RaytraceViewport::RaytraceViewport(Source source, QWidget *parent)
    : QWidget(parent), m_source(std::move(source)), m_nam(new QNetworkAccessManager(this))
{
    m_gl = new ParticleGLView(this);
    m_gl->setCursor(Qt::OpenHandCursor);
    m_gl->setFocusPolicy(Qt::StrongFocus);   // "r", as the other 3-D views take it
    m_gl->installEventFilter(this);
    m_image = new QLabel(this);
    m_image->setAlignment(Qt::AlignCenter);
    m_image->setStyleSheet(u"background: black;"_s);
    m_image->setMinimumSize(64, 64);
    m_image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    m_image->setCursor(Qt::OpenHandCursor);
    m_image->setFocusPolicy(Qt::StrongFocus);
    m_image->installEventFilter(this);
    m_pages = new QStackedLayout(this);
    m_pages->setContentsMargins(0, 0, 0, 0);
    m_pages->addWidget(m_gl);
    m_pages->addWidget(m_image);
    // A view the backend draws from the start (the components view, #394): the
    // GPU page is never shown, so it never makes a context.
    if (!m_source.gpu) {
        m_failed = true;
        m_pages->setCurrentWidget(m_image);
    }

    // The data request can take seconds for a large particle set or volume.
    // The GL page is black until its first real frame, which otherwise looks
    // like a failed render: until then a cover says what is happening, until
    // ParticleGLView confirms that it has painted that frame. Later fetches
    // keep the frame on screen and turnable, with a corner badge instead
    // (RaytraceLoadingState).
    m_loadingOverlay = new QWidget(this);
    m_loadingOverlay->setObjectName(u"raytraceLoadingOverlay"_s);
    m_loadingOverlay->setAttribute(Qt::WA_StyledBackground, true);
    m_loadingOverlay->setStyleSheet(
            u"#raytraceLoadingOverlay { background: rgba(2, 6, 23, 232); }"
            u"#raytraceLoadingOverlay QLabel { color: #e2e8f0; }"
            u"#raytraceLoadingOverlay QProgressBar { background: #1e293b; border: none; "
            u"border-radius: 3px; min-height: 6px; max-height: 6px; }"
            u"#raytraceLoadingOverlay QProgressBar::chunk { background: #0891b2; "
            u"border-radius: 3px; }"_s);
    auto *loadingLayout = new QVBoxLayout(m_loadingOverlay);
    loadingLayout->setContentsMargins(32, 32, 32, 32);
    loadingLayout->addStretch(1);
    // Short titles, wrapped all the same: the view can be a few hundred
    // pixels wide in a comparison grid. The long sentences go to the detail.
    m_loadingLabel = new QLabel(m_loadingOverlay);
    m_loadingLabel->setAlignment(Qt::AlignCenter);
    m_loadingLabel->setWordWrap(true);
    m_loadingLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_loadingLabel->setStyleSheet(u"font-size: 17px; font-weight: 600;"_s);
    m_loadingLabel->setAccessibleName(u"Ray-traced view status"_s);
    loadingLayout->addWidget(m_loadingLabel);
    loadingLayout->addSpacing(8);
    m_loadingDetail = new QLabel(m_loadingOverlay);
    m_loadingDetail->setAlignment(Qt::AlignCenter);
    m_loadingDetail->setWordWrap(true);
    m_loadingDetail->setMinimumHeight(54);
    m_loadingDetail->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::MinimumExpanding);
    m_loadingDetail->setStyleSheet(u"font-size: 14px; color: #cbd5e1;"_s);
    m_loadingDetail->setAccessibleName(u"Ray-traced view status detail"_s);
    loadingLayout->addWidget(m_loadingDetail);
    loadingLayout->addSpacing(16);
    m_loadingProgress = new QProgressBar(m_loadingOverlay);
    m_loadingProgress->setRange(0, 0);
    m_loadingProgress->setTextVisible(false);
    m_loadingProgress->setMaximumWidth(260);
    m_loadingProgress->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_loadingProgress->setAccessibleName(u"Preparing ray-traced view"_s);
    loadingLayout->addWidget(m_loadingProgress, 0, Qt::AlignHCenter);
    loadingLayout->addSpacing(12);
    // Preparing 100 M particles takes minutes: it can be given up (issue #723).
    m_loadingCancel = new QPushButton(u"Cancel"_s, m_loadingOverlay);
    // The particles' preparation stops on the backend at its next step; a cube's
    // has no step to stop at: the backend drops what it finishes.
    m_loadingCancel->setToolTip(m_source.grid
                                        ? u"Stop waiting for this view. The backend drops the cube "
                                          u"once it has prepared it."_s
                                        : u"Stop preparing this view, on the backend too."_s);
    loadingLayout->addWidget(m_loadingCancel, 0, Qt::AlignHCenter);
    loadingLayout->addStretch(1);
    m_loadingOverlay->hide();

    // Over a frame already drawn: a corner badge the mouse goes through, so
    // the view can still be turned while new data comes.
    m_loadingBadge = new QWidget(this);
    m_loadingBadge->setObjectName(u"raytraceLoadingBadge"_s);
    m_loadingBadge->setAttribute(Qt::WA_StyledBackground, true);
    m_loadingBadge->setStyleSheet(
            u"#raytraceLoadingBadge { background: rgba(2, 6, 23, 200); border-radius: 6px; }"
            u"#raytraceLoadingBadge QLabel { color: #e2e8f0; font-size: 12px; }"
            u"#raytraceLoadingBadge QProgressBar { background: #1e293b; border: none; "
            u"border-radius: 2px; min-height: 4px; max-height: 4px; }"
            u"#raytraceLoadingBadge QProgressBar::chunk { background: #0891b2; "
            u"border-radius: 2px; }"_s);
    auto *badgeLayout = new QVBoxLayout(m_loadingBadge);
    badgeLayout->setContentsMargins(10, 6, 10, 8);
    badgeLayout->setSpacing(4);
    m_badgeLabel = new QLabel(m_loadingBadge);
    m_badgeLabel->setWordWrap(true);
    m_badgeLabel->setAccessibleName(u"Ray-traced view update status"_s);
    badgeLayout->addWidget(m_badgeLabel);
    m_badgeProgress = new QProgressBar(m_loadingBadge);
    m_badgeProgress->setRange(0, 0);
    m_badgeProgress->setTextVisible(false);
    badgeLayout->addWidget(m_badgeProgress);
    m_badgeCancel = new QPushButton(u"Cancel"_s, m_loadingBadge);
    m_badgeCancel->setFlat(true);
    m_badgeCancel->setCursor(Qt::PointingHandCursor);
    m_badgeCancel->setStyleSheet(u"color: #7dd3fc; text-align: left; padding: 0;"_s);
    badgeLayout->addWidget(m_badgeCancel, 0, Qt::AlignLeft);
    m_loadingBadge->hide();
    // The backend's stage and the time, once a second, from the task record the
    // fetch's id names (issue #723).
    m_watch = new RequestProgressWatch(m_source.backendUrl, m_source.token, m_source.sessionId,
                                       this);
    connect(m_watch, &RequestProgressWatch::progress, this, &RaytraceViewport::showFetchProgress);
    connect(m_loadingCancel, &QPushButton::clicked, this, &RaytraceViewport::cancelFetch);
    connect(m_badgeCancel, &QPushButton::clicked, this, &RaytraceViewport::cancelFetch);

    // What the light left out, so rows do not go missing without a word.
    m_lightNote = new QWidget(this);
    m_lightNote->setObjectName(u"raytraceLightNote"_s);
    m_lightNote->setAttribute(Qt::WA_StyledBackground, true);
    m_lightNote->setStyleSheet(
            u"#raytraceLightNote { background: rgba(2, 6, 23, 200); border-radius: 6px; }"
            u"#raytraceLightNote QLabel { color: #fbbf24; font-size: 12px; }"_s);
    auto *noteLayout = new QVBoxLayout(m_lightNote);
    noteLayout->setContentsMargins(10, 6, 10, 6);
    noteLayout->setSpacing(4);
    m_lightLabel = new QLabel(m_lightNote);
    m_lightLabel->setWordWrap(true);
    m_lightLabel->setAccessibleName(u"Ray-traced light report"_s);
    noteLayout->addWidget(m_lightLabel);
    m_gasOnly = new QPushButton(u"Show type %1 only"_s.arg(visivo::kGasType), m_lightNote);
    m_gasOnly->setToolTip(u"Add the filter %1 = %2 (gas, in Gadget's numbering) and draw "
                          u"the gas on its own."_s.arg(m_source.typeColumn)
                                  .arg(visivo::kGasType));
    noteLayout->addWidget(m_gasOnly, 0, Qt::AlignLeft);
    connect(m_gasOnly, &QPushButton::clicked, this, [this]() {
        m_gasOnly->setEnabled(false);   // until the filtered particles report
        emit typeFilterRequested(m_source.typeColumn, QString::number(visivo::kGasType));
    });
    m_lightNote->hide();

    connect(m_gl, &ParticleGLView::frameReady, this, &RaytraceViewport::frameShown);
    connect(m_gl, &ParticleGLView::overlayChanged, this, &RaytraceViewport::overlayChanged);
    connect(m_gl, &ParticleGLView::failed, this, [this](const QString &reason) {
        m_failed = true;
        m_pages->setCurrentWidget(m_image);
        m_loading.frameLost();   // the image page has no frame yet
        if (m_source.previewPath.isEmpty()) {
            // Nothing the backend draws in its place: said where the view was.
            m_image->setStyleSheet(u"background: black; color: #cbd5e1;"_s);
            m_image->setWordWrap(true);
            m_image->setText(u"No GPU view on this machine (%1). Render Still and Movie… "
                             u"render on the backend."_s.arg(reason));
            loadingError(u"The interactive GPU preview is unavailable. "
                         u"Render Still and Movie… can still render on the backend."_s);
            emit message(u"No GPU for the ray-traced view: %1"_s.arg(reason));
            return;
        }
        beginLoading(u"Rendering on the backend…"_s,
                     u"The local GPU preview is unavailable; the backend draws the view "
                     u"instead. It will appear when its first frame is ready."_s);
        emit message(u"No GPU for the ray-traced view (%1): the backend draws it."_s.arg(reason));
        fallbackFrame();
    });
    // The statistics a picture is graded by, read when the view stops.
    m_settle = new QTimer(this);
    m_settle->setSingleShot(true);
    m_settle->setInterval(250);
    connect(m_settle, &QTimer::timeout, this, [this]() { redraw(true); });
}

void RaytraceViewport::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    showLoadingState();
    placeLightNote();
    // A still on show was fitted to the box it had: fitted again to the one it has, so a pane
    // keeps its picture area when the strip beside it changes width (#738).
    if (m_showingStill && !m_shown.isNull() && m_image->width() > 0 && m_image->height() > 0)
        showImage(QImage(m_shown), false);
    // The picture is made for this size: the aspect now, at once (the preview was letterboxed
    // or stretched at the old one), and a new frame when the view stops changing. A sibling
    // changing width (the caption strip beside the view) resizes it too (#734).
    if (visivo::pictureNeedsRedraw(event->oldSize().width(), event->oldSize().height(),
                                   event->size().width(), event->size().height())
        && isVisible()) {
        if (!m_failed && m_gl->hasParticles())
            m_gl->setImageAspect(double(std::max(1, width())) / std::max(1, height()));
        m_settle->start();
    }
}

void RaytraceViewport::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (m_redrawPending) {
        m_redrawPending = false;
        redraw(true);
    }
}

void RaytraceViewport::showLightReport(const visivo::ParticleLightReport &report)
{
    if (!m_lightNote)
        return;
    const QString text = visivo::lightReportText(report);
    const bool suggest = visivo::suggestTypeFilter(report, m_source.typeColumn);
    m_lightLabel->setText(
            suggest ? u"%1\nTwo populations share the light: show type %2 (gas) only?"_s
                              .arg(text)
                              .arg(visivo::kGasType)
                    : text);
    m_lightNote->setToolTip(visivo::lightReportTooltip(report));
    m_gasOnly->setVisible(suggest);
    m_gasOnly->setEnabled(true);
    m_lightNote->setVisible(!text.isEmpty());
    placeLightNote();
}

void RaytraceViewport::placeLightNote()
{
    if (!m_lightNote || m_lightNote->isHidden())
        return;
    const int margin = 10;
    const int width = std::min(std::max(120, std::min(300, this->width() / 3)),
                               std::max(1, this->width() - 2 * margin));
    const int forWidth = m_lightNote->heightForWidth(width);
    const int height = forWidth > 0 ? forWidth : m_lightNote->sizeHint().height();
    // Bottom left: the loading badge is top right, the colour bar right.
    m_lightNote->setGeometry(margin, std::max(margin, this->height() - height - margin), width,
                             height);
    m_lightNote->raise();
    if (m_loadingOverlay && m_loadingOverlay->isVisible())
        m_loadingOverlay->raise();   // the cover stays over everything
}

void RaytraceViewport::beginLoading(const QString &what, const QString &detail)
{
    m_loadingLabel->setText(what);
    m_loadingDetail->setText(
            detail.isEmpty()
                    ? u"The view will appear automatically when the first frame is ready."_s
                    : detail);
    m_badgeLabel->setText(what);
    m_loading.begin();
    showLoadingState();
}

void RaytraceViewport::finishLoading()
{
    m_loading.finish();
    showLoadingState();
}

void RaytraceViewport::frameShown()
{
    // A frame of the data before a fetch still in flight (or a still shown
    // meanwhile) does not end that fetch's wait.
    m_loading.frameShown(!m_reply.isNull());
    showLoadingState();
    emit overlayChanged();
}

void RaytraceViewport::showFetchProgress(const visivo::RequestProgress &state, qint64 elapsedMs)
{
    if (!m_loading.busy())
        return;
    const QString text = visivo::describeRequestProgress(m_loadingWhat, elapsedMs, state);
    const QStringList lines = text.split(u'\n');
    // The cover: the title, then the stage and the time; the corner badge: all in one.
    m_loadingLabel->setText(lines.value(0));
    m_loadingDetail->setText(lines.mid(1).join(u'\n'));
    m_badgeLabel->setText(lines.join(u" · "_s));
    // A bar that measures when the backend says how far it is, else the spinner.
    for (QProgressBar *bar : { m_loadingProgress, m_badgeProgress }) {
        if (state.known && state.fraction >= 0.0) {
            bar->setRange(0, 100);
            bar->setValue(static_cast<int>(state.fraction * 100.0));
        } else if (bar->maximum() != 0) {
            bar->setRange(0, 0);
        }
    }
}

void RaytraceViewport::cancelFetch()
{
    if (!m_reply)
        return;
    // The reply ends as cancelled (nothing is said for that); the backend is told
    // to stop reading and sizing the particles.
    m_loadingKey.clear();
    QPointer<QNetworkReply> reply = m_reply;
    m_reply.clear();
    m_watch->cancelOnBackend();
    reply->abort();
    m_loadingLabel->setText(u"Preparation cancelled."_s);
    m_loadingDetail->setText(u"Change a setting to prepare the view again."_s);
    m_badgeLabel->setText(u"Preparation cancelled."_s);
    m_loading.fail();
    showLoadingState();
    emit message(u"Ray-traced view: preparation cancelled."_s);
}

void RaytraceViewport::loadingError(const QString &detail)
{
    m_loadingLabel->setText(m_source.gpu ? u"Ray-traced view could not be prepared."_s
                                         : u"The components could not be drawn."_s);
    m_loadingDetail->setText(detail);
    // Over a frame: it stays, but no longer matches the settings.
    m_badgeLabel->setText(u"Not updated: %1"_s.arg(detail));
    m_loading.fail();
    showLoadingState();
}

void RaytraceViewport::showLoadingState()
{
    if (!m_loadingBadge)   // a resize before the constructor made it
        return;
    const auto show = m_loading.show();
    m_loadingProgress->setVisible(m_loading.busy());
    m_badgeProgress->setVisible(m_loading.busy());
    m_loadingCancel->setVisible(m_loading.busy() && !m_reply.isNull());
    m_badgeCancel->setVisible(m_loading.busy() && !m_reply.isNull());
    m_loadingOverlay->setVisible(show == visivo::RaytraceLoadingState::Show::Cover);
    m_loadingBadge->setVisible(show == visivo::RaytraceLoadingState::Show::Badge);
    if (show == visivo::RaytraceLoadingState::Show::Cover) {
        m_loadingOverlay->setGeometry(rect());
        m_loadingOverlay->raise();
    } else if (show == visivo::RaytraceLoadingState::Show::Badge) {
        // Top left (the colour-bar plate stands over the right edge of a view, #1054), at most
        // a third of the view wide (and never wider than it).
        const int margin = 10;
        const int width = std::min(std::max(80, std::min(280, this->width() / 3)),
                                   std::max(1, this->width() - 2 * margin));
        // As tall as the wrapped text needs at that width.
        const int forWidth = m_loadingBadge->heightForWidth(width);
        const int height = forWidth > 0 ? forWidth : m_loadingBadge->sizeHint().height();
        m_loadingBadge->setGeometry(margin, margin, width, height);
        m_loadingBadge->raise();
    }
}

double RaytraceViewport::autoExposure() const
{
    return m_gl->autoExposure();
}

void RaytraceViewport::setOverlayShown(bool box, bool colourbar)
{
    m_showBox = box;
    m_showBar = colourbar;
    m_gl->setOverlayShown(box, colourbar);
    if (m_failed && !m_showingStill && !m_fallbackImage.isNull())
        showFallback();
    emit overlayChanged();
}

void RaytraceViewport::setBottomInset(int logicalPx)
{
    m_bottomInset = std::max(0, logicalPx);
    m_gl->setBottomInset(m_bottomInset);
}

visivo::RaytraceOverlay RaytraceViewport::overlay() const
{
    if (!m_failed || !m_source.grid)
        return m_gl->overlay();
    // The backend's last frame's, shown or hidden as now.
    visivo::RaytraceOverlay o = m_fallbackOverlay;
    o.box = m_showBox;
    o.colourbar = m_showBar;
    o.barOutside = true;   // in the strip beside the view (#682)
    o.font = VolumeColorbar::barFont();   // the one bar font, on screen and in a file
    return o;
}

void RaytraceViewport::setAxesMarker(bool on)
{
    m_gl->setAxesMarker(on);
}

void RaytraceViewport::showFallback()
{
    QImage image = m_fallbackImage.convertToFormat(QImage::Format_RGB32);
    if (m_source.grid && m_image->height() > 0) {
        visivo::RaytraceOverlay o = overlay();
        // The bar as large, on screen, as over the GPU view.
        o.scale = double(image.height()) / m_image->height();
        o.axisFromBottom = m_fallbackAxis;
        o.axes = m_gl->axesMarker();
        QPainter painter(&image);
        visivo::paintRaytraceOverlay(painter, QRectF(image.rect()), m_fallbackCamera, o);
    }
    showImage(image);
}

void RaytraceViewport::showImage(const QImage &image, bool newFrame)
{
    m_shown = image;
    // Fitted to the screen's pixels, shown at its points.
    const double dpr = devicePixelRatioF();
    QPixmap pix = QPixmap::fromImage(image).scaled(m_image->size() * dpr, Qt::KeepAspectRatio,
                                                   Qt::SmoothTransformation);
    pix.setDevicePixelRatio(dpr);
    m_image->setPixmap(pix);
    m_pages->setCurrentWidget(m_image);
    if (newFrame)
        frameShown();
}

void RaytraceViewport::showStill(const QImage &image)
{
    m_showingStill = true;
    showImage(image);
}

void RaytraceViewport::showGl()
{
    if (m_showingStill) {
        m_showingStill = false;
        emit stillDismissed();
    }
    if (!m_failed)
        m_pages->setCurrentWidget(m_gl);
}

void RaytraceViewport::fallbackFrame(bool settled)
{
    if (!m_failed || m_camera.isEmpty() || !(m_source.request || m_source.previewRequest)
        || m_showingStill || m_source.previewPath.isEmpty())
        return;
    // The components view that is not on screen (a hidden pane) asks nothing: it
    // draws once when it is shown.
    if (m_source.previewRequest && !isVisible()) {
        m_redrawPending = true;
        return;
    }
    // Nothing left in the picture: the frame on screen, and any on its way,
    // would show what was taken out.
    if (m_source.previewRequest && m_source.previewEmpty && m_source.previewEmpty()) {
        ++m_fallbackGeneration;
        m_fallbackPending = false;
        if (m_fallbackReply)
            m_fallbackReply->abort();
        m_fallbackImage = QImage();
        m_shown = QImage();
        m_image->setPixmap(QPixmap());
        m_image->setStyleSheet(u"background: black; color: #cbd5e1;"_s);
        m_image->setText(u"No component in the picture. Add one from the list."_s);
        m_pages->setCurrentWidget(m_image);
        m_loading.frameLost();
        finishLoading();
        return;
    }
    if (m_fallbackReply) {   // one at a time, the latest next
        m_fallbackPending = true;
        m_fallbackPendingSettled = settled;
        // A picture of every particle can take long: the view moving again
        // does not wait for one it no longer matches.
        if (m_fallbackWhole && !settled)
            m_fallbackReply->abort();
        return;
    }
    const bool layered = bool(m_source.previewRequest);
    QJsonObject req = layered ? m_source.previewRequest(settled) : m_source.request();
    if (layered && req.isEmpty())
        return;   // nothing in the picture: the view keeps what it shows
    const int width = std::clamp(int(m_image->width() * devicePixelRatioF()), 160, 1280);
    const int height = std::clamp(width * std::max(1, m_image->height())
                                          / std::max(1, m_image->width()), 90, 2048);
    // Framed above the strip as the GPU view is (setBottomInset): the backend renders centred,
    // so a taller frame is asked for and its top cut off. 2048 is the most it takes.
    const double axis = visivo::framing::axisFromBottom(
            visivo::framing::shapeOf(m_image->width(), m_image->height(), m_bottomInset));
    const int over = std::min(2 * qRound((axis - 0.5) * height), 2048 - height);
    QJsonObject asked = m_camera;
    if (over > 0) {
        const double factor = double(height + over) / height;
        asked.insert(u"view_angle"_s,
                     visivo::framing::tallerViewAngleDeg(
                             m_camera.value(u"view_angle"_s).toDouble(30.0), factor));
        if (const QJsonValue half = m_camera.value(u"parallel_scale"_s); half.isDouble())
            asked.insert(u"parallel_scale"_s, half.toDouble() * factor);
    }
    req.insert(u"width"_s, width);
    req.insert(u"height"_s, height + over);
    req.insert(u"cameras"_s, QJsonArray{ asked });
    if (m_source.toneJson && !layered)
        req.insert(u"tone"_s, m_source.toneJson(0.0));
    // Nothing on screen yet: the cover says what is coming (the first frame
    // prepares each layer's particles, which later frames reuse).
    const bool whole = layered && !req.contains(u"max_particles"_s);
    if (layered && !m_loading.busy() && (m_fallbackImage.isNull() || whole))
        beginLoading(whole ? u"Drawing every particle…"_s : u"Drawing the components…"_s,
                     u"The backend prepares each component's particles once; moving the "
                     u"view afterwards draws from them."_s);
    QUrl url(m_source.backendUrl);
    url.setPath(m_source.previewPath);
    QNetworkRequest nreq(url);
    BackendClient::applySessionHeaders(nreq, m_source.backendUrl,
                                       BackendClient(m_source.backendUrl, m_source.token).token(),
                                       m_source.sessionId);
    nreq.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    // The first frame reads every component's particles (two minutes for a
    // 130-million-particle snapshot) before it answers: no transfer timeout.
    if (layered)
        nreq.setTransferTimeout(0);
    QNetworkReply *reply = m_nam->post(nreq, QJsonDocument(req).toJson(QJsonDocument::Compact));
    m_fallbackReply = reply;
    m_fallbackWhole = whole;
    const quint64 generation = m_fallbackGeneration;
    // The frame is read as it was asked for, whatever changes before it is back.
    const QJsonObject camera = m_camera;
    const bool projected = req.value(u"mode"_s).toString() == u"projected"_s;
    const ParticleGLView::Tone tone = m_source.tone ? m_source.tone() : ParticleGLView::Tone();
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, camera, projected, tone, layered, generation, axis, height, over]() {
        reply->deleteLater();
        m_fallbackReply.clear();
        // A later frame asked for meanwhile: it reports for itself.
        const bool next = std::exchange(m_fallbackPending, false);
        const bool nextSettled = std::exchange(m_fallbackPendingSettled, true);
        m_fallbackWhole = false;
        if (generation != m_fallbackGeneration) {   // of a picture since emptied
            if (next)
                fallbackFrame(nextSettled);
            return;
        }
        if (reply->error() != QNetworkReply::NoError
            && reply->error() != QNetworkReply::OperationCanceledError) {
            const QByteArray body = reply->readAll();
            if (routeMissing(reply, body))
                return;   // the next frame would be refused too
            if (!next)
                loadingError(replyError(reply, body));
        } else if (reply->error() == QNetworkReply::NoError && !m_showingStill) {
            QImage image;
            image.loadFromData(reply->readAll());
            if (!image.isNull()) {
                if (layered)
                    emit previewFrame(reply->rawHeader(VisivoHeaders::LAYER_WINDOWS),
                                      reply->rawHeader(VisivoHeaders::RENDER_MS).isEmpty()
                                              ? -1
                                              : reply->rawHeader(VisivoHeaders::RENDER_MS)
                                                        .toLongLong());
                if (!m_source.grid && !layered)
                    showLightReport(visivo::lightReportFromHeaders(
                            reply->rawHeader(VisivoHeaders::PARTICLE_DROPPED),
                            reply->rawHeader(VisivoHeaders::PARTICLE_CLIPPED),
                            reply->rawHeader(VisivoHeaders::PARTICLE_COUNT).toLongLong()));
                takeFallbackGrid(reply, projected, tone);
                if (over > 0) {
                    const int cut = qRound(double(image.height()) * over / (height + over));
                    image = image.copy(0, cut, image.width(), image.height() - cut);
                }
                m_fallbackImage = image;
                m_fallbackCamera = camera;
                m_fallbackAxis = axis;
                showFallback();
            } else if (!next) {
                loadingError(u"The backend returned a frame that could not be read."_s);
            }
        }
        if (next)
            fallbackFrame(nextSettled);
    });
}

void RaytraceViewport::setCamera(const QJsonObject &camera)
{
    m_camera = camera;
    // The components view takes a pushed camera (a linked peer's drag) as a
    // move: a sample now, the picture when it stops.
    if (m_failed && m_source.previewRequest) {
        redraw(false);
        m_settle->start();
        return;
    }
    redraw(true);
}

void RaytraceViewport::resetCamera()
{
    if (m_camera.isEmpty() || !m_source.frameBox)
        return;
    showGl();   // a still on show is of the camera left behind
    setCamera(visivo::remote::fittedCamera(
            m_camera, m_source.frameBox(),
            visivo::framing::shapeOf(width(), height(), m_bottomInset)));
    emit cameraChanged(m_camera);
}

void RaytraceViewport::setCameraPreset(double azimuth, double elevation)
{
    if (m_camera.isEmpty())
        return;
    const auto vector = [this](const QString &key) {
        const QJsonArray a = m_camera.value(key).toArray();
        if (a.size() != 3)
            return QVector3D();
        return QVector3D(float(a.at(0).toDouble()), float(a.at(1).toDouble()),
                         float(a.at(2).toDouble()));
    };
    const QVector3D focal = vector(u"focal_point"_s);
    const double oldDistance = double((vector(u"position"_s) - focal).length());
    const double distance = std::isfinite(oldDistance) && oldDistance > 0.0 ? oldDistance : 1.0;
    const double a = qDegreesToRadians(azimuth);
    const double e = qDegreesToRadians(elevation);
    const QVector3D back(float(std::sin(a)), 0.0f, float(std::cos(a)));
    const QVector3D direction = float(std::cos(e)) * back + QVector3D(0.0f, float(std::sin(e)), 0.0f);
    const QVector3D up = QVector3D(0.0f, float(std::cos(e)), 0.0f) - float(std::sin(e)) * back;
    const QVector3D position = focal + float(distance) * direction;
    const auto array = [](const QVector3D &v) {
        return QJsonArray{ v.x(), v.y(), v.z() };
    };
    m_camera.insert(u"position"_s, array(position));
    m_camera.insert(u"view_up"_s, array(up));
    // A preset is a move like a drag: linked views follow it (issue #446).
    emit cameraChanged(m_camera);
    redraw(true);
}

void RaytraceViewport::refresh()
{
    if (!m_source.request)
        return;
    if (m_failed) {
        fallbackFrame();
        return;
    }
    const QJsonObject request = m_source.request();
    QString key = m_source.key ? m_source.key(request)
                               : RaytraceSettingsPanel::particlesKey(request);
    if (!m_source.grid && !m_scalarColourRows
        && request.value(u"mode"_s).toString() != u"projected"_s) {
        // A backend from before scalar colour rows returns baked RGB. Preserve
        // its former behaviour: range/palette changes must fetch new rows.
        key += u"|colour="_s
                + QString::fromUtf8(QJsonDocument(
                                            request.value(u"colour"_s).toObject())
                                            .toJson(QJsonDocument::Compact));
    }
    if (key == m_key && m_gl->hasParticles()) {
        // Back to the settings on the GPU: a fetch for others is not wanted.
        if (m_reply) {
            m_watch->cancelOnBackend();   // its preparation is not wanted either
            m_reply->abort();
            m_loadingKey.clear();
        }
        redraw(true);
        // The already drawn data remains a valid view; do not leave the
        // loading badge behind when an in-flight replacement is superseded
        // by settings that use it again.
        finishLoading();
        return;
    }
    if (key != m_loadingKey)
        fetch(key, request);
}

void RaytraceViewport::retone()
{
    redraw(true);
}

void RaytraceViewport::redraw(bool settle)
{
    if (m_failed) {
        // The components view draws a sample for every move; the others a frame
        // once the view stops.
        if (settle || m_source.previewRequest)
            fallbackFrame(settle);
        return;
    }
    if (!m_gl->hasParticles() || m_camera.isEmpty())
        return;
    // A ray-traced view that is not on screen (a pane the layout hides, a window not
    // shown) has nothing to draw: the camera is kept and drawn when it is shown.
    if (!isVisible()) {
        m_redrawPending = true;
        return;
    }
    const double aspect = double(std::max(1, width())) / std::max(1, height());
    m_gl->setImageAspect(aspect);
    if (m_source.tone) {
        ParticleGLView::Tone tone = m_source.tone();
        // The panel's own kernel is known now; the backend's answer says the automatic one.
        tone.barNote = QString::fromStdString(ParticleSplatDefaults::captionWithKernel(
                ParticleSplatDefaults::unitsCaption(tone.barNote.toStdString(), !m_relativeUnits),
                ParticleSplatDefaults::kernelHeaderFor(tone.kernel.toStdString(),
                                                       m_sphKernel.toStdString())));
        m_gl->setTone(tone);
    }
    m_gl->setCamera(m_camera);
    if (settle)
        m_gl->settle();
}

void RaytraceViewport::fetch(const QString &key, const QJsonObject &request)
{
    // A still of what was drawn before is not of these settings: put away.
    showGl();
    if (m_reply) {
        m_watch->cancelOnBackend();   // the backend stops preparing what is replaced
        m_reply->abort();
    }
    m_loadingKey = key;
    m_loadingWhat = m_source.grid ? u"Preparing the ray-traced cube"_s
                                  : u"Preparing ray-traced particle light"_s;
    beginLoading(m_loadingWhat + u"…"_s);
    QUrl url(m_source.backendUrl);
    url.setPath(m_source.dataPath);
    QNetworkRequest req(url);
    // The token BackendClient resolves: with the local backend the window may
    // hold none, and it is in ~/.visivo_token.
    BackendClient::applySessionHeaders(req, m_source.backendUrl,
                                       BackendClient(m_source.backendUrl, m_source.token).token(),
                                       m_source.sessionId);
    req.setHeader(QNetworkRequest::ContentTypeHeader, u"application/json"_s);
    // The backend keeps a task record under this id while it prepares the answer:
    // its stage and rows read come back through m_watch, and Cancel stops it.
    req.setRawHeader(VisivoHeaders::TASK_ID, m_watch->start().toUtf8());
    // A grid comes gzipped (volume_render_grid), and what lies below the
    // floor packs a hundredfold: more than Qt lets through by default, which
    // guards against unknown servers, not this one.
    req.setDecompressedSafetyCheckThreshold(-1);
    QJsonObject body = request;
    // Particles as float32 offsets from an origin (X-Visivo-Particle-Origin),
    // so a table far from 0 keeps them apart (issue #208); a backend that
    // predates it ignores the field and sends the table's coordinates.
    if (!m_source.grid)
        body.insert(u"local_frame"_s, true);
    if (!m_source.grid)
        body.insert(u"colour_values"_s, true);
    QNetworkReply *reply = m_nam->post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_reply = reply;
    showLoadingState();   // the Cancel buttons need the reply to be there
    emit message(m_source.grid ? u"Ray-traced view: preparing the cube…"_s
                               : u"Ray-traced view: preparing the particles…"_s);
    connect(reply, &QNetworkReply::finished, this, [this, reply, key, request]() {
        reply->deleteLater();
        if (m_reply == reply) {
            m_reply.clear();
            m_watch->stop();   // a newer fetch has its own id and keeps the watch
        }
        if (m_loadingKey == key)
            m_loadingKey.clear();
        if (reply->error() != QNetworkReply::NoError) {
            if (reply->error() != QNetworkReply::OperationCanceledError) {
                const QByteArray body = reply->readAll();
                if (routeMissing(reply, body))
                    return;
                const QString reason = replyError(reply, body);
                loadingError(reason);
                emit message(u"Ray-traced view: "_s + reason);
            }
            return;
        }
        if (m_source.grid) {
            if (!takeGrid(reply)) {
                loadingError(u"The backend returned an invalid volume grid."_s);
                return;
            }
            m_key = key;
            if (!m_showingStill)
                m_pages->setCurrentWidget(m_gl);
            redraw(true);
            return;
        }
        const QByteArray rows = reply->readAll();
        const int count = reply->rawHeader(VisivoHeaders::PARTICLE_COUNT).toInt();
        const QByteArray fields = reply->rawHeader(VisivoHeaders::PARTICLE_FIELDS);
        const bool map = fields == "x,y,z,r,w,v";
        const bool scalarLight = fields == "x,y,z,r,e,v";
        const int rowFields = (map || scalarLight) ? 6 : 8;
        const int step = std::max(1, reply->rawHeader(VisivoHeaders::PARTICLE_STEP).toInt());
        if (count <= 0 || rows.size() != qsizetype(count) * rowFields * 4) {
            loadingError(u"The backend returned invalid particle data."_s);
            return;
        }
        const visivo::ParticleLightReport light = visivo::lightReportFromHeaders(
                reply->rawHeader(VisivoHeaders::PARTICLE_DROPPED),
                reply->rawHeader(VisivoHeaders::PARTICLE_CLIPPED),
                qint64(count) * std::max(1, reply->rawHeader(VisivoHeaders::PARTICLE_STEP).toInt()));
        showLightReport(light);
        m_relativeUnits = reply->rawHeader(VisivoHeaders::PROJECTED_UNIT) == "relative";
        m_sphKernel = QString::fromLatin1(reply->rawHeader(VisivoHeaders::SPH_KERNEL));
        m_gl->setParticles(rows, count,
                           map ? ParticleGLView::Mode::Projected
                               : scalarLight ? ParticleGLView::Mode::LightScalar
                                             : ParticleGLView::Mode::Light,
                           visivo::ParticleFrame::fromHeaders(
                                   reply->rawHeader(VisivoHeaders::PARTICLE_ORIGIN),
                                   reply->rawHeader(VisivoHeaders::PARTICLE_SCALE)));
        m_scalarColourRows = scalarLight;
        // Once scalar rows are known, range/palette are no longer data keys:
        // the same GPU buffer is recoloured immediately.
        m_key = scalarLight
                ? (m_source.key ? m_source.key(request)
                                : RaytraceSettingsPanel::particlesKey(request))
                : key;
        if (!m_showingStill)
            m_pages->setCurrentWidget(m_gl);
        redraw(true);
        QString note = u"Ray-traced view: %1 particles on the GPU"_s.arg(QLocale().toString(count));
        if (step > 1)
            note += u", one in %1 of the table carrying their light"_s.arg(step);
        const QString left = visivo::lightReportText(light);
        if (!left.isEmpty())
            note += u"; "_s + left;
        emit message(note);
    });
}

bool RaytraceViewport::routeMissing(QNetworkReply *reply, const QByteArray &body)
{
    const QString text =
            visivo::missingRouteMessage(m_source.backendUrl, reply, body,
                                    m_source.gpu ? u"ray-traced views"_s
                                                 : u"the several-components view"_s);
    if (text.isEmpty())
        return false;
    // Said over the view too: nothing more is coming, so no spinner stays.
    loadingError(text);
    emit message(text);
    emit unavailable(text);
    return true;
}

QString RaytraceViewport::replyError(QNetworkReply *reply, const QByteArray &body)
{
    // The backend's own reason (FastAPI's "detail") when it gave one.
    const QString detail = QJsonDocument::fromJson(body).object().value(u"detail"_s).toString();
    return detail.isEmpty() ? reply->errorString() : detail;
}

void RaytraceViewport::takeFallbackGrid(QNetworkReply *reply, bool projected,
                                        const ParticleGLView::Tone &tone)
{
    // What a grid's frame is read by (volume_render_preview's headers), as
    // the GPU view's overlay is (ParticleGLView::overlay), with the settings
    // the frame was asked with. The table and range are kept as a grid
    // fetched for the GPU gives them, for the tone of the next frames.
    const QList<QByteArray> box = reply->rawHeader(VisivoHeaders::VOLUME_BOX).split(',');
    const QList<QByteArray> range = reply->rawHeader(VisivoHeaders::COLOUR_RANGE).split(',');
    const QByteArray table = QByteArray::fromHex(reply->rawHeader(VisivoHeaders::COLOUR_TABLE));
    visivo::RaytraceOverlay o;
    o.parallel = projected;
    o.title = tone.barTitle;
    o.hasBounds = box.size() == 6;
    for (int i = 0; o.hasBounds && i < 6; ++i)
        o.bounds[size_t(i)] = box[i].toDouble();
    if (range.size() == 3 && table.size() == 256 * 3) {
        m_gridLut.clear();
        const auto *rgb = reinterpret_cast<const uchar *>(table.constData());
        for (int i = 0; i < 256; ++i)
            m_gridLut.emplace_back(rgb[3 * i] / 255.0f, rgb[3 * i + 1] / 255.0f,
                                   rgb[3 * i + 2] / 255.0f);
        m_gridRange = { range[0].toDouble(), range[1].toDouble() };
        m_gridLog = range[2] == "1";
        // A map's column is graded on the GPU, relative to its own: no scale
        // here.
        if (!(projected && tone.hue == ParticleGLView::Hue::Density)) {
            o.lut = m_gridLut;
            o.lo = m_gridRange.first;
            o.hi = m_gridRange.second;
            o.log = m_gridLog;
            o.constant = tone.hueConstant;
            o.hasBar = o.hi > o.lo;
        }
    }
    m_fallbackOverlay = o;
}

bool RaytraceViewport::takeGrid(QNetworkReply *reply)
{
    // The emissivity (float32), the colour index (float16), the table (256
    // float32 RGB): app/routers/volume_render.py, volume_render_grid.
    const QList<QByteArray> shape = reply->rawHeader(VisivoHeaders::VOLUME_SHAPE).split(',');
    const QList<QByteArray> box = reply->rawHeader(VisivoHeaders::VOLUME_BOX).split(',');
    const QList<QByteArray> range = reply->rawHeader(VisivoHeaders::COLOUR_RANGE).split(',');
    if (shape.size() != 3 || box.size() != 6)
        return false;
    ParticleGLView::Grid grid;
    grid.nz = shape[0].toInt();
    grid.ny = shape[1].toInt();
    grid.nx = shape[2].toInt();
    for (int i = 0; i < 6; ++i)
        grid.box[size_t(i)] = box[i].toDouble();
    const qsizetype n = qsizetype(grid.nx) * grid.ny * grid.nz;
    const QByteArray body = reply->readAll();
    const qsizetype lutBytes = 256 * 3 * 4;
    if (n <= 0 || body.size() != n * 4 + n * 2 + lutBytes)
        return false;
    grid.emission = body.left(n * 4);
    grid.index = body.mid(n * 4, n * 2);
    const auto *lut = reinterpret_cast<const float *>(body.constData() + n * 6);
    m_gridLut.clear();
    for (int i = 0; i < 256; ++i)
        m_gridLut.emplace_back(lut[3 * i], lut[3 * i + 1], lut[3 * i + 2]);
    m_gridRange = { range.value(0).toDouble(), range.value(1).toDouble() };
    m_gridLog = range.value(2) == "1";
    const bool map = m_source.request
            && m_source.request().value(u"mode"_s).toString() == u"projected"_s;
    m_gl->setGrid(std::move(grid), map ? ParticleGLView::Mode::Projected
                                       : ParticleGLView::Mode::Light);
    emit message(u"Ray-traced view: a %1 × %2 × %3 grid on the GPU"_s.arg(shape[2].toInt())
                         .arg(shape[1].toInt()).arg(shape[0].toInt()));
    emit gridReady();
    return true;
}

bool RaytraceViewport::eventFilter(QObject *watched, QEvent *event)
{
    if ((watched != m_gl && watched != m_image) || m_camera.isEmpty())
        return QWidget::eventFilter(watched, event);
    if (event->type() == QEvent::Resize && watched == m_image && !m_shown.isNull())
    {
        showImage(m_shown, false);   // fitted again, not a new frame
        // The components view draws at the new size once the resize stops.
        if (m_failed && m_source.previewRequest && !m_showingStill)
            m_settle->start();
    }
    switch (event->type()) {
    case QEvent::MouseButtonPress:
        // A still on show: put away, the view comes back to be turned.
        showGl();
        m_dragFrom = static_cast<QMouseEvent *>(event)->position().toPoint();
        m_gl->setCursor(Qt::ClosedHandCursor);
        m_image->setCursor(Qt::ClosedHandCursor);
        return true;
    case QEvent::MouseMove: {
        auto *e = static_cast<QMouseEvent *>(event);
        if (e->buttons() == Qt::NoButton)
            return true;
        const QPoint d = e->position().toPoint() - m_dragFrom;
        m_dragFrom = e->position().toPoint();
        const double h = std::max(1, m_failed ? m_image->height() : m_gl->height());
        if ((e->buttons() & Qt::LeftButton) && !(e->modifiers() & Qt::ShiftModifier))
            m_camera = visivo::turnCamera(m_camera, -d.x() * 0.4, d.y() * 0.4);
        else
            m_camera = visivo::panCamera(m_camera, d.x() / h, d.y() / h);
        emit cameraChanged(m_camera);
        redraw(false);
        m_settle->start();
        return true;
    }
    case QEvent::MouseButtonRelease:
        m_gl->setCursor(Qt::OpenHandCursor);
        m_image->setCursor(Qt::OpenHandCursor);
        m_settle->start();
        return true;
    case QEvent::KeyPress: {
        const auto *key = static_cast<QKeyEvent *>(event);
        if (!visivo::remote::isCameraResetKeyPress(key->text(), key->modifiers()))
            return QWidget::eventFilter(watched, event);
        resetCamera();
        return true;
    }
    case QEvent::Wheel: {
        showGl();
        // The zoom of the raster views, so a change of view mode does not change the wheel.
        const double factor = visivo::framing::wheelZoomFactor(
                static_cast<QWheelEvent *>(event)->angleDelta().y());
        m_camera = visivo::dollyCamera(m_camera, factor);
        emit cameraChanged(m_camera);
        redraw(false);
        m_settle->start();
        return true;
    }
    default:
        return QWidget::eventFilter(watched, event);
    }
}
