// BrightnessUnitControl.cpp — see BrightnessUnitControl.h.

#include "BrightnessUnitControl.h"

#include "app/BackendClient.h"
#include "app/BrightnessUnitPrefs.h"
#include "theme/DockWidgets.h"

#include <QActionGroup>
#include <QComboBox>
#include <QFutureWatcher>
#include <QMenu>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QtConcurrent>

#include <cmath>

using namespace Qt::StringLiterals;
namespace units = visivo::units;

BrightnessUnitControl::BrightnessUnitControl(QWidget *window)
    : QObject(window)
    , m_window(window)
{
}

void BrightnessUnitControl::addSection(QVBoxLayout *rootLay)
{
    if (!rootLay)
        return;
    // The unit shown is display, so it sits in the left dock with the other
    // display controls, one row like Physical/Units/Time are.
    QWidget *dockRoot = rootLay->parentWidget();
    m_section = new visivo::dock::CollapsibleSection(u"UNITS"_s, true, false, dockRoot);
    rootLay->addWidget(m_section);
    m_combo = new QComboBox();
    m_combo->setToolTip(
            u"Show the brightness of the selected layer in another unit. Only a scaling of what "
            u"is displayed: the file is never changed, and an exported FITS carries the unit "
            u"shown. Each layer keeps its own choice."_s);
    m_section->contentLayout()->addWidget(
            visivo::dock::makeKeyValueRow(u"Show as"_s, m_combo.data(), dockRoot));
    // Nothing to choose until the backend has said what the unit can be shown in.
    m_section->setVisible(false);
    QObject::connect(m_combo, &QComboBox::activated, this, [this](int index) {
        if (m_combo)
            this->choose(m_combo->itemData(index).toString());
    });
    this->rebuild();
}

void BrightnessUnitControl::setMenu(QMenu *menu)
{
    m_menu = menu;
    this->rebuild();
}

void BrightnessUnitControl::setDataset(const QString &backendUrl, const QString &token,
                                       const QString &sessionId, const QString &datasetId,
                                       const QString &memoryKey)
{
    m_url = backendUrl;
    m_token = token;
    m_session = sessionId;
    m_datasetId = datasetId;
    // Another dataset or session: what was asked before may not hold.
    m_offerCache.clear();
    m_offersPending.clear();
    m_memoryKey = units::brightnessPrefs::fileId(backendUrl,
                                                 BackendClient::isLocalBackendUrl(backendUrl), memoryKey);
}

QString BrightnessUnitControl::fitsUnit() const
{
    // The BUNIT spelling, for the backend and for what it exports.
    if (m_scale == 1.0)
        return QString();
    const auto *option = m_offers.find(m_choice);
    return option ? option->fits : QString();
}

void BrightnessUnitControl::setFileUnit(const QString &bunit)
{
    if (bunit == m_fileUnit)
        return;
    m_fileUnit = bunit;
    m_restored = false;
    m_offers = {};
    // A typed unit that was cleared leaves nothing to convert from: no choice stays either.
    if (bunit.trimmed().isEmpty())
        m_choice.clear();
    this->rebuild();
    this->requestOffers();
}

bool BrightnessUnitControl::fetchOffers(
        const QString &bunit, const std::function<void(const units::BrightnessOffers &)> &done)
{
    if (m_datasetId.isEmpty() || bunit.trimmed().isEmpty() || !m_window)
        return false;
    const QString url = m_url, token = m_token, session = m_session;
    auto *watcher = new QFutureWatcher<units::BrightnessOffers>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [watcher, done]() {
        watcher->deleteLater();
        done(watcher->result());
    });
    watcher->setFuture(QtConcurrent::run([=]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.brightnessUnits(bunit);
    }));
    return true;
}

void BrightnessUnitControl::remember(const QString &bunit, const units::BrightnessOffers &offers)
{
    // An answer that names no file unit is a failed request, not "nothing to offer": it is
    // asked again the next time the layer is selected.
    if (!offers.fileUnit.isEmpty())
        m_offerCache.insert(bunit.trimmed(), offers);
}

void BrightnessUnitControl::requestOffers()
{
    const QString bunit = m_fileUnit;
    this->fetchOffers(bunit, [this, bunit](const units::BrightnessOffers &offers) {
        // The unit may have changed while the answer was on its way.
        if (bunit != m_fileUnit)
            return;
        m_offers = offers;
        this->remember(bunit, offers);
        this->rebuild();
        // The unit asked for, else the one this file was last shown in: once, when the
        // answer says it can be.
        if (!m_restored) {
            m_restored = true;
            if (m_keepFileUnit)
                return;
            QSettings settings;
            const auto *option = units::brightnessPrefs::toOpenIn(
                    m_wanted, units::brightnessPrefs::load(settings, m_memoryKey), m_offers);
            if (option && m_choice.isEmpty())
                this->apply(*option, /*remember=*/!m_wanted.isEmpty());
        }
    });
}

void BrightnessUnitControl::wantUnit(const QString &unit)
{
    m_wanted = unit;
    // The offers are here already: the file's own unit is what it is shown in until now.
    if (!unit.isEmpty() && m_offers.offered() && m_choice != unit) {
        m_restored = true;
        this->choose(unit);
    }
}

void BrightnessUnitControl::keepFileUnit()
{
    m_wanted.clear();
    m_keepFileUnit = true;
    // The offers were here before this and a remembered unit was applied: back to the file's.
    if (m_offers.offered() && !m_choice.isEmpty()) {
        if (const auto *own = m_offers.find(m_offers.fileUnit)) {
            m_restored = true;
            this->apply(*own, /*remember=*/true);
        }
    }
}

void BrightnessUnitControl::showBase()
{
    if (!m_onLayer)
        return;
    m_onLayer = false;
    this->rebuild();
}

void BrightnessUnitControl::showLayer(const QString &fileUnit, const QString &unit)
{
    m_onLayer = true;
    m_layerFileUnit = fileUnit;
    m_layerChoice = unit;
    const QString key = fileUnit.trimmed();
    m_layerOffers = m_offerCache.value(key);
    this->rebuild();
    if (m_offerCache.contains(key) || m_offersPending.contains(key) || key.isEmpty())
        return;
    // Not asked yet: nothing is offered until the answer comes.
    const bool asked = this->fetchOffers(
            fileUnit, [this, fileUnit, key](const units::BrightnessOffers &offers) {
                m_offersPending.remove(key);
                this->remember(fileUnit, offers);
                if (m_onLayer && m_layerFileUnit == fileUnit) {
                    m_layerOffers = offers;
                    this->rebuild();
                }
            });
    if (asked)
        m_offersPending.insert(key);
}

void BrightnessUnitControl::rebuild()
{
    const units::BrightnessOffers &offers = this->activeOffers();
    const QString &choice = this->activeChoice();
    const bool offered = offers.offered();
    if (m_combo) {
        const QSignalBlocker block(m_combo);
        m_combo->clear();
        for (const auto &option : offers.options)
            m_combo->addItem(visivo::units::prettyUnit(option.unit), option.unit);   // data: the spelling the backend matches
        int at = m_combo->findData(choice);
        if (at < 0 && !choice.isEmpty()) {
            // A unit the offers no longer list (they changed under a choice that was made):
            // shown as it is, so the row never names the file's unit over scaled values.
            m_combo->addItem(visivo::units::prettyUnit(choice), choice);
            at = m_combo->count() - 1;
        }
        m_combo->setCurrentIndex(at >= 0 ? at : 0);
        m_combo->setVisible(offered);
        if (m_section)
            m_section->setVisible(offered);
    }
    if (!m_menu)
        return;
    m_menu->clear();
    m_menu->menuAction()->setVisible(offered);
    auto *group = new QActionGroup(m_menu);
    for (const auto &option : offers.options) {
        QAction *a = m_menu->addAction(visivo::units::prettyUnit(option.unit));
        a->setCheckable(true);
        a->setChecked(option.unit == (choice.isEmpty() ? offers.fileUnit : choice));
        a->setData(option.unit);
        group->addAction(a);
    }
    QObject::connect(group, &QActionGroup::triggered, this,
                     [this](QAction *a) { this->choose(a->data().toString()); });
}

void BrightnessUnitControl::choose(const QString &unit)
{
    if (m_onLayer) {
        // Another layer: its values are the window's to rescale.
        const auto *picked = m_layerOffers.find(unit);
        if (!picked || !(picked->scale > 0.0) || !std::isfinite(picked->scale))
            return;
        const bool own = picked->scale == 1.0;
        m_layerChoice = own ? QString() : picked->unit;
        this->rebuild();
        emit layerUnitChosen(m_layerChoice, own ? QString() : picked->fits, picked->scale);
        return;
    }
    const auto *option = m_offers.find(unit);
    if (!option || m_datasetId.isEmpty())
        return;
    this->apply(*option, /*remember=*/true);
}

void BrightnessUnitControl::apply(const units::BrightnessOption &option, bool remember)
{
    const double oldScale = m_scale;
    m_choice = (option.scale == 1.0) ? QString() : option.unit;
    m_scale = option.scale;
    // Every data route now answers in the unit asked for (the factor is the
    // file's value times this, whatever was shown before).
    BackendClient::setDisplayValueScale(m_datasetId, m_scale);
    BackendClient::setDisplayUnitLabel(m_datasetId, m_choice);
    if (remember) {
        QSettings settings;
        units::brightnessPrefs::save(settings, m_memoryKey, m_offers.fileUnit, m_choice);
    }
    this->rebuild();
    emit unitChanged(m_scale / oldScale, option.unit);
}

double BrightnessUnitControl::reset()
{
    const double oldScale = m_scale;
    m_choice.clear();
    m_scale = 1.0;
    BackendClient::setDisplayValueScale(m_datasetId, 1.0);
    BackendClient::setDisplayUnitLabel(m_datasetId, QString());
    this->rebuild();
    return oldScale;
}
