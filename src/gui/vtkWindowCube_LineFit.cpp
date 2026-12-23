// vtkWindowCube_LineFit.cpp
// The cube viewer's spectral line fit (issue #492): several Gaussian or
// Lorentzian components and a baseline, fitted to the spectrum in the active
// pane.
//
// It is an analysis tool like the others: switched on from Tools (or the
// SPECTRUM panel's Fit Lines button), its parameters in Inspector ▸
// Parameters through the window's tool-settings stack. The call, the overlay
// (components, their sum, the residual) and the range drag are the pane's
// ProfileWidget's, the same widget that runs the quick single-Gaussian fit; the
// route is the same /v1/spectral/linefit.
//
// A fit is a product in Session Data with its replay record: the extraction of
// the spectrum (region or pixel, on the backend), then the fit with its typed
// request. Its table is saved as CSV with the provenance of the spectrum.

#include "vtkWindowCube.h"
#include "ui_vtkWindowCube.h"

#include "LineFitSettings.h"
#include "ProductOrigin.h"
#include "ProfileWidget.h"
#include "RegionModel.h"
#include "app/DatasetName.h"
#include "app/ProductRegistry.h"

#include <QAction>
#include <QCoreApplication>
#include <QDateTime>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStatusBar>

#include <algorithm>
#include <cmath>

using namespace Qt::StringLiterals;
namespace lf = visivo::linefit;

namespace {
constexpr auto kLineFitTool = "Spectral Line Fit";
}

void vtkWindowCube::setupLineFitTool()
{
    m_actLineFit = ui->menuTools->addAction(u"Spectral Line Fit"_s);
    m_actLineFit->setCheckable(true);
    m_actLineFit->setToolTip(
            u"Fit 1 to 8 Gaussian or Lorentzian lines, with a constant or sloping baseline, "
            u"to the spectrum in the active pane: centre, FWHM, peak and integrated flux "
            u"with uncertainties, the residual and chi2/dof. Settings in Inspector ▸ "
            u"Parameters."_s);

    m_lineFitSettings = new LineFitSettings(this);
    m_lineFitSettings->hide();

    QObject::connect(m_actLineFit, &QAction::toggled, this, [this](bool on) {
        if (m_rowFitLinesBtn) {   // the row header's button mirrors the tool
            const QSignalBlocker blocker(m_rowFitLinesBtn);
            m_rowFitLinesBtn->setChecked(on);
        }
        if (on) {
            this->refreshLineFitTarget();
            this->claimToolSettings(QString::fromLatin1(kLineFitTool), m_lineFitSettings);
        } else {
            if (m_lineFitTarget)
                m_lineFitTarget->cancelRangePick();
            this->releaseToolSettings(QString::fromLatin1(kLineFitTool));
            this->refreshToolSettingsPanel(/*reveal=*/false);
        }
    });
    QObject::connect(m_lineFitSettings, &LineFitSettings::fitRequested, this,
                     &vtkWindowCube::runLineFit);
    QObject::connect(m_lineFitSettings, &LineFitSettings::clearRequested, this, [this]() {
        if (m_lineFitTarget)
            m_lineFitTarget->clearFitNow();
    });
    QObject::connect(m_lineFitSettings, &LineFitSettings::saveRequested, this,
                     &vtkWindowCube::saveLineFitTable);
    QObject::connect(m_lineFitSettings, &LineFitSettings::showResidualChanged, this,
                     [this](bool on) {
        if (m_lineFitTarget)
            m_lineFitTarget->setResidualShown(on);
    });
    QObject::connect(m_lineFitSettings, &LineFitSettings::pickRequested, this,
                     [this](int index, bool on) {
        if (!m_lineFitTarget)
            return;
        if (on)
            m_lineFitTarget->beginRangePick(index);
        else if (m_lineFitSettings && m_lineFitSettings->picking() == index)
            m_lineFitTarget->cancelRangePick();
        if (m_lineFitSettings && on)
            m_lineFitSettings->setPicking(index);
    });
}

void vtkWindowCube::refreshLineFitTarget()
{
    if (!m_lineFitSettings)
        return;
    ProfileWidget *target = m_spectrumTarget.data();
    if (target != m_lineFitTarget.data()) {
        if (m_lineFitTarget)
            m_lineFitTarget->cancelRangePick();
        for (const QMetaObject::Connection &c : std::as_const(m_lineFitConnections))
            QObject::disconnect(c);
        m_lineFitConnections.clear();
        m_lineFitTarget = target;
        if (target)   // the choice of the fit block holds for whichever pane is fitted
            target->setResidualShown(m_lineFitSettings->showResidual());
        m_lineFitSettings->setPicking(-1);
        m_lineFitSettings->clearResult();
        if (target) {
            // The end of a fit is not here: it is connected for the run (runLineFit),
            // so a fit still going on a pane left behind is recorded all the same.
            m_lineFitConnections
                    << QObject::connect(target, &ProfileWidget::rangePicked, this,
                                        [this](int index, double lo, double hi) {
                                            if (m_lineFitSettings)
                                                m_lineFitSettings->setRange(index, lo, hi);
                                        })
                    << QObject::connect(target, &ProfileWidget::rangePickEnded, this, [this]() {
                           if (m_lineFitSettings)
                               m_lineFitSettings->setPicking(-1);
                       });
        }
    }
    if (!target) {
        m_lineFitSettings->setSourceText(u"No spectrum in the active pane: extract or pin one, "
                                         u"or select its pane."_s);
        m_lineFitSettings->setAvailable(false, u"There is no spectrum to fit."_s);
        m_lineFitSettings->setHasFit(false);
        m_lineFitSettings->setBusy(false);
        return;
    }
    const LineFitSource source = this->lineFitSource(target);
    m_lineFitSettings->setSourceText(
            u"Fits the spectrum in the active pane: %1."_s.arg(
                    source.label.isEmpty() ? u"spectrum"_s : source.label));
    m_lineFitSettings->setAxisLabels(target->spectrumXAxisLabel(), target->spectrumYAxisLabel());
    m_lineFitSettings->setAvailable(target->hasSpectrum() && target->canFit(),
                                    target->hasSpectrum() ? u"A fit is running, or there is no "
                                                            u"backend to run it."_s
                                                          : u"The pane has no spectrum yet."_s);
    m_lineFitSettings->setHasFit(target->hasMultiFit());
    // Busy follows the pane: one fit going on another pane does not block this one.
    m_lineFitSettings->setBusy(target->fitInProgress());
    // A new spectrum drops the fit with it (ProfileWidget): the table goes too.
    if (!target->hasMultiFit() && m_lineFitSettings->hasResult())
        m_lineFitSettings->clearResult();
    // Coming back to a pane that was fitted: its table (and so Save) with it. After
    // the axis labels above, which the table's headers take their units from.
    else if (target->hasMultiFit() && !m_lineFitSettings->hasResult())
        m_lineFitSettings->setResult(target->multiFit());
}

void vtkWindowCube::runLineFit()
{
    ProfileWidget *target = m_lineFitTarget.data();
    if (!target || !m_lineFitSettings || target->fitInProgress())
        return;
    const QString problem = m_lineFitSettings->inputProblem();
    if (!problem.isEmpty()) {
        QMessageBox::information(this, u"Spectral Line Fit"_s, problem);
        return;
    }
    // A drag still waiting must not swallow the next click on the profile.
    target->cancelRangePick();
    // Where the spectrum came from, as it is NOW: the record is made when the
    // answer lands, and the pane may show something else by then.
    // It replaces the fit's source only when the fit lands: a refused or stale
    // run leaves the fit on screen with the source it had.
    const LineFitSource source = this->lineFitSource(target);
    // Connected for this run only, to the pane that runs it.
    QObject::connect(target, &ProfileWidget::multiFitFinished, this,
                     [this, target, source](bool ok, const QString &) {
                         if (ok) {
                             if (!m_lineFitSources.contains(target))
                                 QObject::connect(target, &QObject::destroyed, this,
                                                  [this, target]() { m_lineFitSources.remove(target); });
                             m_lineFitSources.insert(target, source);
                         }
                         this->onLineFitFinished(target, ok);
                     },
                     Qt::SingleShotConnection);
    m_lineFitSettings->setBusy(true);
    target->requestMultiLineFit(m_lineFitSettings->spec());
}

void vtkWindowCube::onLineFitFinished(ProfileWidget *target, bool ok)
{
    // The product is recorded whichever pane is selected now; the table is
    // shown only when the fit's own pane still is.
    if (ok && target->hasMultiFit()) {
        if (m_lineFitSettings && target == m_lineFitTarget.data())
            m_lineFitSettings->setResult(target->multiFit());
        this->recordLineFit(target);
    }
    this->refreshLineFitTarget();
}

vtkWindowCube::LineFitSource vtkWindowCube::lineFitSourceOfFit(ProfileWidget *target) const
{
    const auto it = m_lineFitSources.constFind(target);
    return it != m_lineFitSources.cend() ? it.value() : this->lineFitSource(target);
}

vtkWindowCube::LineFitSource vtkWindowCube::lineFitSource(ProfileWidget *target) const
{
    LineFitSource s;
    s.productId = this->spectrumProductOf(target);   // a pane's spectrum or a plot of the row
    if (s.productId.isEmpty())
        return s;
    const auto spec = m_products1d.constFind(s.productId);
    if (spec != m_products1d.cend())
        s.label = spec->label;

    const bool live = !m_regionLiveId.isEmpty() && s.productId == m_regionLiveId;
    if (live && !this->remoteDatasetId.isEmpty()) {
        if (const visivo::regions::Region *region = m_regions.find(m_regionLiveRegionId)) {
            const QJsonObject canonical = visivo::regions::toCanonical(*region, 0.0);
            s.region = u"%1 (%2)"_s.arg(region->name, canonical.value(u"shape"_s).toString());
            s.extraction = { visivo::linefit::regionExtractionStep(this->remoteDatasetId, canonical) };
            s.origin = visivo::encodeListRegionOrigin(canonical.toVariantMap());
            if (!m_regionLiveFullRes)
                s.caveat = u"The spectrum fitted was the 3-D preview's; the replay extracts the "
                           u"full-resolution one from the file, so its numbers can differ a "
                           u"little."_s;
        }
    } else if (spec != m_products1d.cend() && spec->pixelX >= 0 && spec->pixelY >= 0
               && !this->remoteDatasetId.isEmpty()) {
        s.region = u"pixel (%1, %2)"_s.arg(spec->pixelX).arg(spec->pixelY);
        s.extraction = { visivo::linefit::probeExtractionStep(this->remoteDatasetId, spec->pixelX,
                                                              spec->pixelY) };
        s.origin = visivo::encodeProbeOrigin({ spec->pixelX, spec->pixelY, 0 });
    } else if (!s.productId.isEmpty()) {
        s.caveat = u"The spectrum is a derived product (a stack or a pinned curve), which "
                   u"this record does not extract: post its values and axis to the fit route "
                   u"yourself."_s;
    }
    if (m_spectralAxis.tableActive)
        s.caveat += (s.caveat.isEmpty() ? QString() : u" "_s)
                + u"The profile was shown on a converted spectral axis (%1): the window and ranges "
                  u"are in it, while the extraction answers the file's own axis, so convert "
                  u"them or ask /v1/spectral/axis for the same table."_s
                          .arg(m_spectralAxis.unit);
    return s;
}

lf::FitProvenance vtkWindowCube::lineFitProvenance(ProfileWidget *target,
                                                   const LineFitSource &source) const
{
    lf::FitProvenance p;
    p.application = u"%1 %2"_s.arg(QCoreApplication::applicationName(),
                                   QCoreApplication::applicationVersion()).trimmed();
    p.exported = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
    p.dataset = this->filepath;
    p.product = source.label;
    p.region = source.region;
    p.spectralAxis = target->spectrumXAxisLabel();
    p.intensity = target->spectrumYAxisLabel();
    const double rest = target->axisRestFreqHz() > 0.0 ? target->axisRestFreqHz() : m_restFreqHz;
    if (rest > 0.0)
        p.restFrequency = u"%1 GHz"_s.arg(rest / 1e9, 0, 'g', 12);
    // The channels the fit saw, numbered as the channel bar numbers them (1-based).
    const lf::MultiFitResult &r = target->multiFit();
    const QVector<double> key = target->spectrumKey();
    int first = -1, last = -1;
    for (int i = 0; i < key.size(); ++i)
        if (std::isfinite(key.at(i)) && key.at(i) >= r.windowLo && key.at(i) <= r.windowHi) {
            if (first < 0)
                first = i;
            last = i;
        }
    if (first >= 0)
        p.channelRange = u"channels %1-%2 of %3"_s.arg(first + 1).arg(last + 1).arg(key.size());
    return p;
}

void vtkWindowCube::recordLineFit(ProfileWidget *target)
{
    const lf::MultiFitResult &r = target->multiFit();
    const LineFitSource source = this->lineFitSourceOfFit(target);
    const lf::FitProvenance prov = this->lineFitProvenance(target, source);

    QStringList shapes;
    for (const lf::ComponentResult &c : r.components)
        shapes << (c.type == u"lorentzian"_s ? u"Lorentzian"_s : u"Gaussian"_s);

    QVariantMap params;
    params.insert(u"Spectrum"_s, source.label);
    if (!source.region.isEmpty())
        params.insert(u"Where"_s, source.region);
    params.insert(u"Channels"_s, prov.channelRange);
    params.insert(u"Components"_s, shapes.join(u" + "_s));
    params.insert(u"Baseline"_s, r.baselineKind);
    params.insert(u"χ²/dof"_s, u"%1 / %2"_s.arg(r.chi2, 0, 'g', 5).arg(r.dof));
    params.insert(u"Axis"_s, prov.spectralAxis);
    for (int i = 0; i < r.components.size(); ++i) {
        const lf::ComponentResult &c = r.components.at(i);
        params.insert(u"Line %1"_s.arg(i + 1),
                      u"centre %1, FWHM %2, peak %3, flux %4"_s
                              .arg(lf::valueWithError(c.center, c.centerErr, c.fixedCenter),
                                   lf::valueWithError(c.fwhm, c.fwhmErr, c.fixedFwhm),
                                   lf::valueWithError(c.peak, c.peakErr, c.fixedAmplitude),
                                   lf::valueWithError(c.integratedFlux, c.integratedFluxErr, false)));
    }
    if (!r.warning.trimmed().isEmpty())
        params.insert(u"Warning"_s, r.warning.simplified());

    QList<ReplayStep> replay = source.extraction;
    const QString axisNote = u"Window and ranges are in: %1."_s.arg(prov.spectralAxis);
    replay.append(lf::fitStep(target->multiFitSpec(), target->multiFitWindow(), axisNote));

    // One row per spectrum: fitting again replaces it, not adds another.
    const QString id = this->scopedProductId(u"linefit-%1"_s.arg(source.productId));
    this->registerAnalysisProduct(
            u"linefit"_s, u"Line fit: %1 component(s), %2"_s.arg(r.components.size())
                                  .arg(source.label.isEmpty() ? u"spectrum"_s : source.label),
            params, /*window=*/nullptr, id, /*renderer=*/QString(),
            source.origin, /*selectInSession=*/false, replay,
            source.caveat);
    this->statusBar()->showMessage(
            u"Line fit: %1 component(s), chi2/dof %2; the table is in Inspector ▸ Parameters, "
            u"the record in Session Data."_s.arg(r.components.size())
                    .arg(r.reducedChi2 >= 0.0 ? QString::number(r.reducedChi2, 'g', 3)
                                              : u"n/a"_s),
            8000);
}

void vtkWindowCube::saveLineFitTable()
{
    ProfileWidget *target = m_lineFitTarget.data();
    if (!target || !target->hasMultiFit())
        return;
    const LineFitSource source = this->lineFitSourceOfFit(target);
    const QString csv = lf::resultCsv(target->multiFit(), this->lineFitProvenance(target, source));
    QPointer<vtkWindowCube> alive(this);
    const QString stem = QFileInfo(this->filepath).completeBaseName();
    const bool saved = target->saveFitTable(csv, (stem.isEmpty() ? u"spectrum"_s : stem)
                                                          + u"_linefit.csv"_s);
    if (alive && saved)
        this->statusBar()->showMessage(u"Line fit table saved."_s, 4000);
}
