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
            u"Show the brightness in another unit. Only a scaling of what is displayed: "
            u"the file is never changed, and an exported FITS carries the unit shown."_s);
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

void BrightnessUnitControl::requestOffers()
{
    if (m_datasetId.isEmpty() || m_fileUnit.trimmed().isEmpty() || !m_window)
        return;
    const QString url = m_url, token = m_token, session = m_session, bunit = m_fileUnit;
    auto *watcher = new QFutureWatcher<units::BrightnessOffers>(this);
    QObject::connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, bunit]() {
        watcher->deleteLater();
        // The unit may have changed while the answer was on its way.
        if (bunit != m_fileUnit)
            return;
        m_offers = watcher->result();
        this->rebuild();
        // The unit this file was last shown in, once, when the answer says it can be.
        if (!m_restored) {
            m_restored = true;
            QSettings settings;
            const auto *option = units::brightnessPrefs::toRestore(
                    units::brightnessPrefs::load(settings, m_memoryKey), m_offers);
            if (option && m_choice.isEmpty())
                this->apply(*option, /*remember=*/false);
        }
    });
    watcher->setFuture(QtConcurrent::run([=]() {
        BackendClient client(url, token);
        client.setSessionId(session);
        return client.brightnessUnits(bunit);
    }));
}

void BrightnessUnitControl::rebuild()
{
    const bool offered = m_offers.offered();
    if (m_combo) {
        const QSignalBlocker block(m_combo);
        m_combo->clear();
        for (const auto &option : m_offers.options)
            m_combo->addItem(option.unit, option.unit);
        const int at = m_combo->findData(m_choice);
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
    for (const auto &option : m_offers.options) {
        QAction *a = m_menu->addAction(option.unit);
        a->setCheckable(true);
        a->setChecked(option.unit == (m_choice.isEmpty() ? m_offers.fileUnit : m_choice));
        a->setData(option.unit);
        group->addAction(a);
    }
    QObject::connect(group, &QActionGroup::triggered, this,
                     [this](QAction *a) { this->choose(a->data().toString()); });
}

void BrightnessUnitControl::choose(const QString &unit)
{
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
