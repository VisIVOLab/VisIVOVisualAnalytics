#include "ChannelMapsSettings.h"

#include "ChannelMapsLayout.h"
#include "CubeUiAssembler.h"
#include "vtk/ColorMaps.h"

#include <QComboBox>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>

#include <algorithm>

using namespace Qt::StringLiterals;

ChannelMapsSettings::ChannelMapsSettings(int cubeDepth, int currentSlice,
                                         const QString &currentLut, QWidget *parent)
    : ToolParamBlock(parent)
    , m_cubeDepth(std::max(1, cubeDepth))
{
    const int maxCh = m_cubeDepth - 1;

    addNote(u"A mosaic of 2-D slice panels at consecutive (or strided) velocity channels, "
            u"all with the same color scale. Useful for spotting coherent spatial "
            u"structures across the spectral axis."_s);

    addSection(u"Channel range"_s);
    // Channels are numbered from 1 here, as on the channel bar and in every other
    // tool; config() hands the backend its 0-based indices.
    m_startSpin = new QSpinBox;
    m_startSpin->setRange(1, maxCh + 1);
    m_startSpin->setValue(std::clamp(currentSlice, 0, maxCh) + 1);
    addRow(u"Start channel"_s, m_startSpin);

    m_endSpin = new QSpinBox;
    m_endSpin->setRange(1, maxCh + 1);
    m_endSpin->setValue(std::min(m_startSpin->value() + 63, maxCh + 1));
    addRow(u"End channel"_s, m_endSpin);

    m_strideSpin = new QSpinBox;
    m_strideSpin->setRange(1, std::max(1, maxCh));
    m_strideSpin->setValue(1);
    addRow(u"Stride"_s, m_strideSpin);

    addSection(u"Layout"_s);
    m_colsSpin = new QSpinBox;
    m_colsSpin->setRange(1, 16);
    m_colsSpin->setValue(8);
    addRow(u"Columns"_s, m_colsSpin);

    m_lutCombo = new QComboBox;
    m_lutCombo->setIconSize(QSize(48, 12));
    const auto names = ColorMaps::GetColorMapNames();
    for (const auto &stdName : names) {
        const QString qName = QString::fromStdString(stdName);
        m_lutCombo->addItem(QIcon(CubeUiAssembler::buildLutPreview(qName, 48, 12)), qName);
    }
    if (!currentLut.isEmpty())
        m_lutCombo->setCurrentText(currentLut);
    m_lutCombo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_lutCombo->setMinimumContentsLength(8);
    addRow(u"Color map"_s, m_lutCombo);

    m_summaryLabel = addNote({});

    QPushButton *generate = addButton(u"Generate"_s, /*primary=*/true);
    QObject::connect(generate, &QPushButton::clicked, this, [this]() {
        if (valid())
            emit generateRequested();
    });

    const auto onAny = [this]() { this->updateSummary(); };
    QObject::connect(m_startSpin, &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_endSpin, &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_strideSpin, &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_colsSpin, &QSpinBox::valueChanged, this, onAny);

    updateSummary();
}

ChannelMapsConfig ChannelMapsSettings::config() const
{
    ChannelMapsConfig cfg;
    cfg.channelStart = m_startSpin->value() - 1;   // 0-based from here on
    cfg.channelEnd = m_endSpin->value() - 1;
    cfg.stride = std::max(1, m_strideSpin->value());
    cfg.columns = std::max(1, m_colsSpin->value());
    cfg.lutName = m_lutCombo->currentText();
    cfg.sharedRange = true;
    return cfg;
}

bool ChannelMapsSettings::valid() const
{
    return m_startSpin->value() <= m_endSpin->value();
}

void ChannelMapsSettings::setStartChannel(int channel)
{
    m_startSpin->setValue(std::clamp(channel, 0, m_cubeDepth - 1) + 1);
}

void ChannelMapsSettings::updateSummary()
{
    if (!valid()) {
        m_summaryLabel->setText(u"⚠ Start must be ≤ End."_s);
        return;
    }
    const int panels = visivo::cmlayout::panelCount(m_startSpin->value(), m_endSpin->value(),
                                                    m_strideSpin->value());
    const int cols = std::max(1, m_colsSpin->value());
    m_summaryLabel->setText(u"%1 panels (%2 columns × %3 rows)."_s.arg(panels).arg(cols)
                                    .arg(visivo::cmlayout::rowCount(panels, cols)));
}
