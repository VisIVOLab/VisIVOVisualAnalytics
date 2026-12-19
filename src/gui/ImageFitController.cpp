// ImageFitController.cpp
// See ImageFitController.h.

#include "ImageFitController.h"

#include "CommandGate.h"
#include "ImageFitRegions.h"
#include "ToolResultDialog.h"
#include "app/CosmologyReplay.h"
#include "app/ImageFitReplay.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>

#include <cmath>

using namespace Qt::StringLiterals;
namespace imf = visivo::imagefit;

namespace {
QString num(double v, int digits = 6)
{
    return std::isfinite(v) ? QLocale::c().toString(v, 'g', digits) : u"-"_s;
}

QString withErr(const imf::Measured &m, int digits = 5)
{
    if (!std::isfinite(m.value))
        return u"-"_s;
    return m.hasError() ? u"%1 ± %2"_s.arg(num(m.value, digits), num(m.err, 2)) : num(m.value, digits);
}
}   // namespace

ImageFitController::ImageFitController(QObject *parent) : QObject(parent)
{
    // Built once and kept: the Inspector re-homes the block, it never deletes it.
    m_settings = new ImageFitSettings;
    m_settings->hide();
    QObject::connect(m_settings, &ImageFitSettings::runRequested, this, &ImageFitController::fit);
    QObject::connect(m_settings, &ImageFitSettings::keepRegionsRequested, this,
                     &ImageFitController::keepRegions);
    QObject::connect(m_settings, &ImageFitSettings::addPointRegionsRequested, this,
                     &ImageFitController::addPointRegions);
    QObject::connect(m_settings, &ImageFitSettings::showTableRequested, this, [this]() {
        if (!m_lastProductId.isEmpty())
            showTable(m_lastProductId);
    });
}

void ImageFitController::setHost(Host host)
{
    m_host = std::move(host);
    // Owned by the window until the Inspector takes the block over.
    if (m_settings && m_host.parentWidget && !m_settings->parentWidget())
        m_settings->setParent(m_host.parentWidget());
}

void ImageFitController::refreshSource()
{
    if (!m_settings)
        return;
    Target target;
    QString why;
    const bool have = m_host.target && m_host.target(&target, &why);
    m_settings->setSourceText(have ? u"Fits %1."_s.arg(target.sourceLabel) : QString());
    QString regionText = u"No region selected: select one with an area (box, circle, "
                         u"ellipse, polygon) to fit inside it."_s;
    bool haveRegion = false;
    if (m_host.regions) {
        if (const auto *r = imf::fitRegionOf(*m_host.regions)) {
            regionText = u"Fits inside %1."_s.arg(r->name);
            haveRegion = true;
        }
    }
    m_settings->setRegionText(regionText);
    // Fit is greyed, with the reason, until there is an area region to fit inside (#863).
    const CommandGate::Gate gate = CommandGate::imageFitRun(have, why, haveRegion);
    m_settings->setAvailable(gate.enabled, gate.reason);
}

imf::Request ImageFitController::buildRequest(const ImageFitSettings &settings, const Target &target,
                                              const QJsonObject &region)
{
    imf::Request r;
    r.useChannel = target.useChannel;
    r.channel = target.channel;
    r.originX = target.originX;
    r.originY = target.originY;
    r.region = region;
    r.guesses = settings.guesses();
    r.autoComponents = settings.autoComponents();
    r.background = settings.background();
    r.errorMethod = settings.errorMethod();
    return r;
}

void ImageFitController::fit()
{
    if (m_busy || !m_settings)
        return;
    Target target;
    QString why;
    if (!m_host.target || !m_host.target(&target, &why)) {
        if (m_host.status)
            m_host.status(why.isEmpty() ? u"There is no map to fit."_s : why, 6000);
        return;
    }
    QJsonObject region;
    if (m_host.regions)
        if (const auto *r = imf::fitRegionOf(*m_host.regions))
            region = visivo::regions::toCanonical(*r, 0.0);
    // The button is greyed without one; this answers a fit asked for another way.
    if (region.isEmpty()) {
        if (m_host.status)
            m_host.status(CommandGate::imageFitRun(true, {}, false).reason, 6000);
        return;
    }
    const imf::Request request = buildRequest(*m_settings, target, region);
    int n = 0;
    for (const imf::Guess &g : request.guesses) {
        ++n;
        if (!std::isfinite(g.x) || !std::isfinite(g.y)) {
            if (m_host.status)
                m_host.status(u"Component %1 needs an x and a y (pixels)."_s.arg(n), 6000);
            return;
        }
    }
    m_busy = true;
    m_settings->setBusy(true);
    if (m_host.status)
        m_host.status(u"Fitting Gaussian components on the backend…"_s, 0);
    // The recipe records the request that is sent, in the unit it is sent in: Show as may
    // change while the fit runs (#920).
    const imf::Request recorded = m_host.fileRequest ? m_host.fileRequest(request) : request;
    QPointer<ImageFitController> self(this);
    m_host.run(target, request, [self, request, recorded, target](const imf::Result &result,
                                                                 const Extras &extras,
                                                                 const QString &error) {
        if (self)
            self->onDone(request, recorded, target, result, extras, error);
    });
}

void ImageFitController::onDone(const imf::Request &request, const imf::Request &recorded,
                                const Target &target, const imf::Result &result, const Extras &extras, const QString &error)
{
    m_busy = false;
    if (m_settings)
        m_settings->setBusy(false);
    if (m_host.status)
        m_host.status(QString(), 1);
    // Cancelled by the user, or the map removed meanwhile: nothing to say.
    if (error.isEmpty() && !result.valid && result.error.isEmpty())
        return;
    if (!error.isEmpty() || !result.valid) {
        const QPointer<ImageFitController> alive(this);   // the dialog runs an event loop
        QMessageBox::warning(m_host.parentWidget ? m_host.parentWidget() : nullptr,
                             u"Image Fit"_s,
                             u"The fit could not be done:\n\n%1"_s.arg(error.isEmpty() ? result.error
                                                                                        : error));
        // After the dialog closes: a failed fit has nothing left to ask either (#947).
        if (alive && m_host.finished)
            m_host.finished();
        return;
    }
    const int run = ++m_runCount;
    const QString finished = visivo::cosmology::runFinishedAt();
    const QString productId = m_host.scopedId(u"imagefit-%1"_s.arg(run));
    const QString label = u"Gaussian fit of %1: %2 (%3)"_s.arg(
            target.mapName, imf::summary(result), finished);

    // What the table, the CSV and Provenance all say about the run.
    QVariantMap params = target.params;
    for (auto it = extras.params.cbegin(); it != extras.params.cend(); ++it)
        params.insert(it.key(), it.value());
    const QString region = request.region.isEmpty()
            ? u"the whole image"_s
            : QString::fromUtf8(QJsonDocument(request.region).toJson(QJsonDocument::Compact));
    params.insert(u"Region"_s, region);
    params.insert(u"Components"_s, QString::number(result.components.size()));
    params.insert(u"Background"_s, result.background.kind);
    params.insert(u"Errors"_s, result.errorMethod == u"empirical"_s
                                       ? u"measured on the image's noise (%1 refits)"_s.arg(result.errorTrials)
                                       : u"fit covariance (assumes independent pixels)"_s);
    params.insert(u"Residual rms"_s, u"%1 %2"_s.arg(num(result.residualRms, 4), result.bunit));
    params.insert(u"Converged"_s, result.converged ? u"yes"_s : u"no"_s);
    params.insert(u"Finished"_s, finished);

    QList<QPair<QString, QString>> provenance;
    provenance.append({ u"VisIVO Visual Analytics"_s, u"2-D Gaussian component fit"_s });
    provenance.append({ u"map"_s, target.mapName });
    provenance.append({ u"source"_s, target.sourceLabel });
    provenance.append({ u"region (image pixels)"_s, region });
    provenance.append({ u"fitted"_s, QDateTime::currentDateTime().toString(Qt::ISODate) });
    if (result.channel >= 0)
        provenance.append({ u"channel"_s, QString::number(result.channel) });
    for (auto it = target.params.cbegin(); it != target.params.cend(); ++it)
        provenance.append({ it.key(), it.value().toString() });

    // The record the Session Data row replays, one section per component.
    QList<QPair<QString, QList<QPair<QString, QString>>>> sections;
    int idx = 0;
    for (const imf::Component &c : result.components) {
        ++idx;
        QList<QPair<QString, QString>> rows{
            { u"Position (px)"_s, u"%1, %2"_s.arg(withErr(c.x), withErr(c.y)) },
            { u"Peak (%1)"_s.arg(result.bunit), withErr(c.peak) },
            { u"Flux (%1)"_s.arg(result.fluxUnit), withErr(c.flux) },
            { u"Major FWHM (arcsec)"_s, withErr(c.major) },
            { u"Minor FWHM (arcsec)"_s, withErr(c.minor) },
            { u"PA (deg, E of N)"_s, withErr(c.pa) } };
        if (c.deconvolved.known)
            rows.append({ u"Deconvolved major (arcsec)"_s,
                          c.deconvolved.resolved ? withErr(c.deconvolved.major)
                                                 : u"unresolved, < %1 (95%)"_s.arg(num(c.deconvolved.majorUpper, 3)) });
        sections.append({ u"Component %1"_s.arg(idx), rows });
    }
    const QVariantMap record = ToolResultDialog::makeRecord(
            u"Gaussian Components"_s, target.mapName, sections);

    // A replay names the components the fit started from, as the request had them.
    QList<ReplayStep> replay = extras.leadingSteps;
    replay.append(imf::step(recorded, u"dataset_id: the one the open step returned."_s));

    auto stored = std::make_shared<StoredRun>();
    stored->id = run;
    stored->result = result;
    stored->result.model.clear();
    stored->result.residual.clear();
    stored->title = label;
    stored->provenance = provenance;
    m_runs.insert(productId, stored);
    m_lastProductId = productId;

    // The ellipses, in the window's own region list.
    if (m_host.regions) {
        imf::drawRun(*m_host.regions, result, run);
        if (m_host.regionsChanged)
            m_host.regionsChanged();
    }
    // Fit again from here: the table holds the fitted values, flags kept.
    if (m_settings) {
        m_settings->setGuesses(imf::guessesFromResult(result));
        m_settings->setBackground(imf::backgroundFromResult(result));
        m_settings->setHasRun(true);
        m_settings->setResultText(imf::summary(result));
    }
    if (m_host.registerRun)
        m_host.registerRun(productId, label, params, record, replay);
    if (m_host.showMap) {
        const QVariantMap mapParams{ { u"Fit"_s, label }, { u"Window"_s,
                                     u"%1 x %2 px at (%3, %4)"_s.arg(result.windowW)
                                             .arg(result.windowH)
                                             .arg(result.windowX)
                                             .arg(result.windowY) } };
        // Short names: they are layer and pane titles.
        m_host.showMap(u"Model of fit %1"_s.arg(run), result.model, result.windowX, result.windowY,
                       result.windowW, result.windowH, false, result.bunit, mapParams);
        m_host.showMap(u"Residual of fit %1"_s.arg(run), result.residual, result.windowX,
                       result.windowY, result.windowW, result.windowH, true, result.bunit, mapParams);
    }
    showTable(productId);
    if (m_host.status)
        m_host.status(imf::summary(result), 8000);
    if (m_host.finished)
        m_host.finished();
}

void ImageFitController::showTable(const QString &productId)
{
    const auto it = m_runs.constFind(productId);
    if (it == m_runs.cend())
        return;
    // Hosted in a row, the new table replaces the old one under the same key; a window is closed.
    if (auto old = m_tables.value(productId); old && !m_host.hostTable)
        old->close();
    auto *window = new ImageFitResultsWindow((*it)->result, (*it)->title, (*it)->provenance,
                                             m_host.parentWidget ? m_host.parentWidget() : nullptr);
    QObject::connect(window, &ImageFitResultsWindow::keepRegionsRequested, this,
                     &ImageFitController::keepRegions);
    m_tables.insert(productId, window);
    if (m_host.hostTable) {
        m_host.hostTable(productId, window, (*it)->title);
        return;
    }
    window->show();
    window->raise();
}

bool ImageFitController::openProduct(const QString &productId)
{
    const auto it = m_runs.constFind(productId);
    if (it == m_runs.cend())
        return false;
    // The ellipses of this run, in place of another's, so the table and the
    // image say the same thing.
    if (m_host.regions) {
        bool drawn = false;
        for (const auto &r : m_host.regions->regions())
            if (imf::runOf(r) == (*it)->id)
                drawn = true;
        if (!drawn) {
            imf::drawRun(*m_host.regions, (*it)->result, (*it)->id);
            if (m_host.regionsChanged)
                m_host.regionsChanged();
        }
    }
    m_lastProductId = productId;
    showTable(productId);
    return true;
}

void ImageFitController::forgetRun(const QString &productId)
{
    const auto it = m_runs.constFind(productId);
    if (it == m_runs.cend())
        return;
    const int run = (*it)->id;
    if (auto table = m_tables.take(productId))
        table->close();
    m_runs.erase(it);
    if (m_host.regions && imf::eraseRun(*m_host.regions, run) && m_host.regionsChanged)
        m_host.regionsChanged();
    if (m_lastProductId == productId)
        m_lastProductId.clear();
    if (m_settings && m_runs.isEmpty())
        m_settings->setHasRun(false);
}

void ImageFitController::keepRegions()
{
    if (!m_host.regions)
        return;
    const int kept = imf::keepRun(*m_host.regions);
    if (kept > 0 && m_host.regionsChanged)
        m_host.regionsChanged();
    if (m_host.status)
        m_host.status(kept > 0 ? u"%1 fitted ellipse%2 kept as regions."_s.arg(kept).arg(kept == 1 ? u""_s : u"s"_s)
                               : u"No fitted ellipses are on the image."_s,
                      5000);
}

void ImageFitController::addPointRegions()
{
    if (!m_host.regions || !m_settings)
        return;
    const QList<imf::Guess> guesses = imf::guessesFromPointRegions(*m_host.regions);
    if (guesses.isEmpty()) {
        if (m_host.status)
            m_host.status(u"No point regions on the image: draw some with Tools ▸ Regions ▸ "
                          u"Point, one on each source."_s,
                          6000);
        return;
    }
    m_settings->appendGuesses(guesses);
}
