// PathProfileTool.cpp
// See PathProfileTool.h.

#include "PathProfileTool.h"

#include "ProductOrigin.h"
#include "ProfileWidget.h"
#include "PvPathGeometry.h"
#include "RegionMeasure.h"
#include "ViewerModeState.h"
#include "ToolResultDialog.h"
#include "theme/SegmentedToggle.h"
#include "theme/VisivoTheme.h"

#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;

// ── Settings ─────────────────────────────────────────────────────────────────

PathProfileSettings::PathProfileSettings(bool cube, QWidget *parent) : QWidget(parent), m_cube(cube)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);

    m_path = new QLabel(this);
    m_path->setWordWrap(true);
    m_path->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    layout->addWidget(m_path);

    auto *form = new QFormLayout;
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    if (m_cube) {
        m_channel = new QLabel(this);
        form->addRow(u"Plane"_s, m_channel);
    }
    if (!m_cube) {
        // One Profile tool for lines and polylines: what it draws is a setting of it.
        m_draw = new SegmentedToggle(this);
        m_draw->addItem(u"Line"_s, u"Drag a straight line across the image."_s);
        m_draw->addItem(u"Polyline"_s, u"Click each vertex of a path, double-click to finish."_s);
        QObject::connect(m_draw, &SegmentedToggle::currentIndexChanged, this,
                         [this](int index) {
                             refreshPathLabel();
                             emit drawShapeChanged(index == 1);
                         });
        form->addRow(u"Draw"_s, m_draw);
    }
    m_width = new QSpinBox(this);
    m_width->setRange(1, 255);
    m_width->setSuffix(u" px"_s);
    m_width->setToolTip(u"How many parallel cuts, one pixel apart and centred on the path, are "
                        u"averaged at each sample. 1 reads the pixels on the path itself."_s);
    m_widthText = new QLabel(this);
    m_widthText->setStyleSheet(VisivoTheme::infoKeyStyleSheet());
    auto *widthRow = new QHBoxLayout;
    widthRow->setContentsMargins(0, 0, 0, 0);
    widthRow->addWidget(m_width);
    widthRow->addWidget(m_widthText, 1);
    form->addRow(u"Sampling width"_s, widthRow);
    layout->addLayout(form);

    auto *buttons = new QHBoxLayout;
    m_measure = new QPushButton(u"Measure"_s, this);
    buttons->addWidget(m_measure, 1);
    // The same path feeds the PV tool: in a cube window directly, in an image
    // window in the cubes of its Link Views group.
    m_pv = new QPushButton(m_cube ? u"PV along path"_s : u"PV in linked cube"_s, this);
    buttons->addWidget(m_pv);
    layout->addLayout(buttons);

    QObject::connect(m_width, &QSpinBox::valueChanged, this, [this](int w) {
        refreshWidthText();
        emit widthChanged(w);
    });
    QObject::connect(m_measure, &QPushButton::clicked, this, &PathProfileSettings::measureRequested);
    QObject::connect(m_pv, &QPushButton::clicked, this, &PathProfileSettings::pvRequested);
    refreshWidthText();
    refreshPathLabel();
    setAvailable(false, u"Select a line or polyline region first."_s);
    setPvAvailable(false, {});
}

bool PathProfileSettings::drawsPolyline() const
{
    return m_draw && m_draw->currentIndex() == 1;
}

void PathProfileSettings::setDrawsPolyline(bool polyline)
{
    if (!m_draw)
        return;
    const QSignalBlocker block(m_draw);
    m_draw->setCurrentIndex(polyline ? 1 : 0);
    refreshPathLabel();
}

int PathProfileSettings::widthPixels() const
{
    return m_width ? m_width->value() : 1;
}

void PathProfileSettings::setPathText(const QString &text)
{
    m_pathText = text;
    refreshPathLabel();
}

void PathProfileSettings::refreshPathLabel()
{
    if (!m_path)
        return;
    // No path yet: say how to make one, in the words of the armed Draw mode (the same table as
    // the prompt over the image), not both gestures (#963).
    if (m_pathText.isEmpty() && m_draw) {
        const visivo::PointerTool tool = drawsPolyline() ? visivo::PointerTool::ProfilePath
                                                         : visivo::PointerTool::ProfileLine;
        m_path->setText(visivo::pointerToolHint(tool)
                        + u", or select one in the region list."_s);
        return;
    }
    m_path->setText(m_pathText);
}

void PathProfileSettings::setChannelText(const QString &text)
{
    if (m_channel)
        m_channel->setText(text);
}

void PathProfileSettings::setPixelScale(double arcsecPerPixel)
{
    m_scale = arcsecPerPixel;
    refreshWidthText();
}

void PathProfileSettings::refreshWidthText()
{
    if (m_widthText)
        m_widthText->setText(m_scale > 0.0 ? pvpath::widthText(widthPixels(), m_scale) : QString());
}

void PathProfileSettings::setAvailable(bool available, const QString &reason)
{
    m_available = available;
    m_reason = reason;
    refreshButtons();
}

void PathProfileSettings::setBusy(bool busy)
{
    m_busy = busy;
    if (m_measure)
        m_measure->setText(busy ? u"Measuring…"_s : u"Measure"_s);
    refreshButtons();
}

void PathProfileSettings::setPvAvailable(bool available, const QString &reason)
{
    m_pvAvailable = available;
    m_pvReason = reason;
    refreshButtons();
}

void PathProfileSettings::refreshButtons()
{
    if (m_measure) {
        m_measure->setEnabled(m_available && !m_busy);
        m_measure->setToolTip(m_available ? u"Read the values along the path from the file."_s
                                          : m_reason);
    }
    if (m_pv) {
        m_pv->setEnabled(m_available && m_pvAvailable);
        m_pv->setToolTip(m_pvAvailable ? (m_cube ? u"Cut a position-velocity diagram along this path."_s
                                                 : u"Cut a position-velocity diagram along this path "
                                                   u"in the cube windows of this Link Views group."_s)
                                       : m_pvReason);
    }
}

// ── The run ──────────────────────────────────────────────────────────────────

PathProfileTool::PathProfileTool(bool cube, QWidget *parent)
    : QObject(parent), m_plotParent(parent)
{
    m_settings = new PathProfileSettings(cube, parent);
    m_settings->hide();
}

void PathProfileTool::measure(const Request &request)
{
    if (request.backend.dataset.isEmpty()) {
        if (m_plotParent)
            QMessageBox::information(m_plotParent, u"Profile along the path"_s,
                                     u"The profile is read from the file by the backend: this "
                                     u"data is not open on one."_s);
        return;
    }
    if (!visivo::measure::isProfilePath(request.path))
        return;
    m_plots.asked(request.path);
    m_requests.insert(request.path.id, request);
    QJsonObject canonical = visivo::regions::toCanonical(request.path, 0.0);
    canonical.remove(u"props"_s);
    const int width = m_settings ? m_settings->widthPixels() : 1;
    const int pathId = request.path.id;
    const int generation = m_plots.ticket(pathId);
    ++m_running;
    if (m_settings)
        m_settings->setBusy(true);

    using Result = BackendRegionProfileResult;
    auto *watcher = new QFutureWatcher<Result>(this);
    QObject::connect(watcher, &QFutureWatcher<Result>::finished, this,
                     [this, watcher, request, generation, pathId]() {
        watcher->deleteLater();
        const Result p = watcher->result();
        // Busy until every run is answered (several paths can be read at once).
        if (--m_running <= 0 && m_settings)
            m_settings->setBusy(false);
        if (!m_plots.current(pathId, generation))
            return;   // asked again, deleted or its row removed meanwhile
        if (request.stillCurrent && !request.stillCurrent(request.path))
            return;   // deleted or moved meanwhile: these numbers are not its
        if (!p.valid) {
            if (request.refresh)
                return;   // an edit the file cannot answer: the older plot stays, no box per drag
            QMessageBox::warning(m_plotParent, u"Profile along the path"_s,
                                 p.error.isEmpty() ? u"The backend could not read the profile."_s
                                                   : p.error);
            return;
        }
        show(request, p);
    });
    const Backend b = request.backend;
    const int channel = request.channel;
    watcher->setFuture(QtConcurrent::run([b, canonical, channel, width]() {
        BackendClient client(b.url, b.token);
        client.setSessionId(b.session);
        return client.regionProfile(b.dataset, canonical, channel, width);
    }));
}

void PathProfileTool::show(const Request &request, const BackendRegionProfileResult &p)
{
    const visivo::regions::Region &path = request.path;
    const bool arcsec = p.offsetUnit == QLatin1String("arcsec");
    if (m_settings)
        m_settings->setPixelScale(visivo::measure::pixelScaleArcsec(p));

    QString title = path.name;
    if (!request.channelText.isEmpty())
        title += u"  ·  %1"_s.arg(request.channelText);
    title += u"  ·  %1 px wide"_s.arg(p.widthPix);

    // One plot per path: asking again replaces it instead of piling windows up.
    auto *plot = new ProfileWidget(m_plotParent);
    plot->setAttribute(Qt::WA_DeleteOnClose);
    plot->setWindowTitle(u"Profile Along Path"_s);
    plot->setUsageMode(ProfileWidget::UsageMode::RegionStatic, title);
    const QString unit = p.bunit.trimmed();
    plot->setupSpectrumPlot(arcsec ? u"Distance along the path (arcsec)"_s
                                   : u"Distance along the path (pixels)"_s,
                            unit.isEmpty() ? u"Value"_s : u"Value (%1)"_s.arg(unit));
    plot->setSpatialProfileTitle(u"Profile along %1"_s.arg(path.name));
    plot->updateSpectrumPlot(p.offsets, p.values, title, /*live=*/false);
    const auto world = [&request](double x, double y) {
        return request.worldLabel ? request.worldLabel(x, y) : QString();
    };
    plot->setSpectrumMeta(
            u"Profile along the path  ·  %1 valid samples of %2"_s.arg(p.validSamples).arg(p.values.size()),
            u"from %1 to %2"_s.arg(world(p.x.first(), p.y.first()), world(p.x.last(), p.y.last())));
    m_plots.adopt(path.id, plot);
    if (m_plotHost)
        m_plotHost(plot, u"Profile: %1"_s.arg(path.name), u"path-profile:%1"_s.arg(path.id));
    else
        plot->show();
    // The path was edited: the rows of the older reading describe a path that
    // is not there, so they go (the plot was just adopted: they do not close it).
    if (request.refresh && m_removeRows)
        m_removeRows(m_plots.takeRows(path.id));

    if (!request.keep)
        return;
    const QVariantMap record = ToolResultDialog::makeRecord(
            u"Profile Along Path"_s, title,
            { { u"Profile"_s, visivo::measure::profileRows(p) } });
    QVariantMap params;
    params.insert(u"Region"_s, path.name);
    params.insert(u"Vertices"_s, QString::number(path.points.size()));
    params.insert(u"Samples"_s, QString::number(p.values.size()));
    params.insert(u"Width"_s, u"%1 px"_s.arg(p.widthPix));
    // What was measured goes with the product, whichever way the window keeps it.
    for (const auto &row : visivo::measure::profileRows(p))
        if (row.first != QLatin1String("Samples"))
            params.insert(row.first, row.second);
    if (!request.channelText.isEmpty())
        params.insert(u"Plane"_s, request.channelText);
    const QVariantMap origin = visivo::encodeListRegionOrigin(
            visivo::regions::toCanonical(path, 0.0).toVariantMap());
    params.insert(u"Measured on"_s, visivo::describeOrigin(origin));
    const QString productId = request.keep(u"%1 profile"_s.arg(path.name), params, record, origin);
    m_plots.keptAs(path.id, productId);
}

void PathProfileTool::closePlotsExcept(const std::set<int> &liveRegionIds)
{
    const QStringList rows = m_plots.closeExcept(liveRegionIds);
    for (auto it = m_requests.begin(); it != m_requests.end();) {
        if (liveRegionIds.count(it.key()) != 0)
            ++it;
        else
            it = m_requests.erase(it);
    }
    if (!rows.isEmpty() && m_removeRows)
        m_removeRows(rows);
}

void PathProfileTool::remeasureMoved(
        const std::function<const visivo::regions::Region *(int)> &find)
{
    // Collected first: measure() writes the request table.
    const QList<visivo::regions::Region> moved = m_plots.movedPaths(find);
    for (const visivo::regions::Region &path : moved) {
        Request request = m_requests.value(path.id);
        request.path = path;
        request.refresh = true;
        measure(request);
    }
}

void PathProfileTool::forgetProduct(const QString &productId)
{
    m_plots.forgetProduct(productId);
}

void PathProfileTool::closeAllPlots()
{
    closePlotsExcept({});
}
