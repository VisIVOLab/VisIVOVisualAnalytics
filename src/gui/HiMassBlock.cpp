#include "HiMassBlock.h"

#include "RegionFluxUi.h"

#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QSettings>

using namespace Qt::StringLiterals;

namespace {
// The distance is one stored value shared by every viewer; each viewer has its own panel, so
// the panels that are open are told when one of them changes it.
QList<QPointer<HiMassBlock>> &openBlocks()
{
    static QList<QPointer<HiMassBlock>> blocks;
    return blocks;
}
}   // namespace

QString HiMassBlock::formulaText()
{
    return u"M_HI = 2.356×10⁵ D² S, in solar masses: D the distance in Mpc, S the flux of "
           u"the region in Jy km/s."_s;
}

HiMassBlock::HiMassBlock(QWidget *parent) : ToolParamBlock(parent)
{
    openBlocks().append(this);
    addNote(formulaText());

    addSection(u"Distance"_s);
    m_distance = new QLineEdit;
    m_distance->setPlaceholderText(u"25  or  z=0.0046"_s);
    m_distance->setClearButtonEnabled(true);
    m_distance->setToolTip(
            u"In Mpc (25), or a redshift (z=0.0046: the luminosity distance in Planck18, and "
            u"M_HI divided by 1 + z). Below cz = 1000 km/s peculiar velocities dominate a "
            u"redshift distance: prefer a typed one. Empty: no mass is shown."_s);
    m_distance->setProperty(kNumberSample, u"z=0.123456 Mpc"_s);
    m_distance->setText(QSettings().value(visivo::flux::hiDistanceSettingsKey()).toString());
    addRow(u"Distance"_s, m_distance);
    m_mapNote = addNote({});
    addNote(u"Analyse Region on a moment-0 map then adds the HI mass of the region, with its "
            u"error when a background region gives one."_s);

    connect(m_distance, &QLineEdit::editingFinished, this, &HiMassBlock::commit);
    connect(m_distance, &QLineEdit::textEdited, this, [this](const QString &) {
        m_distance->setStyleSheet(QString());
    });
    refreshStatus();
}

void HiMassBlock::setMapState(bool applies, const QString &reason)
{
    if (m_mapNote) {
        m_mapNote->setText(applies ? u"The map shown is an HI flux: a region of it gets a mass. "
                                     u"The mass assumes the HI 21-cm line."_s
                                   : reason);
        m_mapNote->setStyleSheet(applies ? QString() : u"QLabel { color: #d9534f; }"_s);
    }
}

void HiMassBlock::commit()
{
    const QString text = m_distance->text().trimmed();
    if (text.isEmpty()) {
        visivo::flux::storeHiDistance(QString());
    } else if (!visivo::flux::parseDistance(text).ok) {
        m_distance->setStyleSheet(u"QLineEdit { border: 1px solid #d9534f; }"_s);
        setStatus(u"\"%1\" is not a distance: type Mpc (25) or a redshift (z=0.0046)."_s.arg(text),
                  /*error=*/true);
        return;
    } else {
        visivo::flux::storeHiDistance(text);
    }
    refreshStatus();
    notifyPeers();
}

void HiMassBlock::notifyPeers()
{
    auto &blocks = openBlocks();
    blocks.removeIf([](const QPointer<HiMassBlock> &b) { return b.isNull(); });
    for (const QPointer<HiMassBlock> &block : std::as_const(blocks))
        if (block && block != this)
            block->adoptStoredDistance();
}

void HiMassBlock::adoptStoredDistance()
{
    if (!m_distance)
        return;
    m_distance->setText(QSettings().value(visivo::flux::hiDistanceSettingsKey()).toString());
    m_distance->setStyleSheet(QString());
    refreshStatus();
}

void HiMassBlock::refreshStatus()
{
    const visivo::flux::TypedDistance d = visivo::flux::storedHiDistance();
    setStatus(d.ok ? u"Mass at %1."_s.arg(d.describe())
                   : u"No distance set: Analyse Region shows no mass."_s);
}
