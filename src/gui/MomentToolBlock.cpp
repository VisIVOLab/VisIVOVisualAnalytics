#include "MomentToolBlock.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

using namespace Qt::StringLiterals;

namespace {

/// One line per moment order, giving the why without opening the docs, phrased
/// for working astronomers rather than as a spec.
QString orderHint(int order)
{
    switch (order) {
    case 0:  return u"Sum I·Δv over the channel range, total line flux per pixel."_s;
    case 1:  return u"Intensity-weighted spectral centroid - reveals velocity gradients (rotation, outflows)."_s;
    case 2:  return u"Dispersion σ (the square root of the variance) in the cube's own "
                    u"spectral unit - km/s for a velocity axis, Hz for a frequency one. "
                    u"NOT FWHM: use the Line-width Map tool for FWHM/EW."_s;
    case 3:  return u"Asymmetry of the line profile, positive = high-velocity tail."_s;
    case 4:  return u"Peakedness vs Gaussian, positive = leptokurtic; negative = flat / double-peaked."_s;
    case 5:  return u"Standardised 5th moment, sensitive to asymmetric tails on top of skewness."_s;
    case 6:  return u"Root-mean-square brightness, quick signal-strength map."_s;
    case 8:  return u"Maximum intensity per spectrum - robust for narrow lines, equivalent to a peak map."_s;
    case 10: return u"Minimum intensity per spectrum, useful for absorption studies."_s;
    }
    return {};
}

}   // namespace

MomentToolBlock::MomentToolBlock(int depth, const QString &scope, QWidget *parent)
    : ToolParamBlock(parent)
    , m_depth(std::max(1, depth))
{
    // Shown only when the values came back from the last session.
    m_restored = addNote(u"↺ Channel range and mask restored from your last session for this cube."_s);
    m_restored->hide();

    // ── Compute: the moment order and what it means ──────────────────────────
    addSection(u"Compute"_s);
    m_order = new QComboBox;
    // The combo shows its longest entry in full, on a row of its own when the
    // label and the field do not fit side by side (fitControls()).
    static const std::array<std::pair<int, const char16_t *>, 9> orders = { {
            { 0, u"M0: Integrated intensity" },
            { 1, u"M1: Intensity-weighted mean" },
            { 2, u"M2: Spectral dispersion σ" },
            { 3, u"M3: Skewness" },
            { 4, u"M4: Excess kurtosis" },
            { 5, u"M5: 5th-order diagnostic" },
            { 6, u"M6: RMS" },
            { 8, u"M8: Maximum" },
            { 10, u"M10: Minimum" },
    } };
    for (const auto &entry : orders)
        m_order->addItem(QString::fromUtf16(entry.second), entry.first);
    addRow(u"Order"_s, m_order);
    m_orderHint = addNote(orderHint(0));
    connect(m_order, &QComboBox::currentIndexChanged, this,
            [this](int) { m_orderHint->setText(orderHint(m_order->currentData().toInt())); });

    // ── Channel range ────────────────────────────────────────────────────────
    addSection(u"Channel range"_s);
    // Numbered from 1, as on the channel bar and in every other tool; config()
    // hands the backend its 0-based indices.
    m_start = new QSpinBox;
    m_end = new QSpinBox;
    for (auto *spin : { m_start.data(), m_end.data() })
        spin->setRange(1, m_depth);
    m_start->setValue(1);
    m_end->setValue(m_depth);
    addRow(u"Start → End"_s, rangeRow(m_start, m_end));
    m_rangeHint = addNote({});
    connect(m_start, &QSpinBox::valueChanged, this, [this](int) { updateRangeHint(); });
    connect(m_end, &QSpinBox::valueChanged, this, [this](int) { updateRangeHint(); });
    updateRangeHint();

    // ── Masking ──────────────────────────────────────────────────────────────
    addSection(u"Masking"_s);
    m_mask = new QCheckBox(u"Enable threshold mask"_s);
    m_mask->setChecked(true);
    addRow({}, m_mask);
    // Offered once the session has a noise estimate: the threshold the user
    // already measured, 3σ of it, and chosen by default.
    m_noise = new QCheckBox;
    m_noise->hide();
    addRow({}, m_noise);
    // A check box's text cannot wrap: the way Auto gets its value is in the note below.
    m_auto = new QCheckBox(u"Auto threshold (≈ 3σ)"_s);
    m_auto->setToolTip(u"Median + 3·σ of the whole cube, σ from the median absolute deviation (MAD)."_s);
    m_auto->setChecked(true);
    addRow({}, m_auto);
    m_threshold = new QDoubleSpinBox;
    m_threshold->setRange(-1.0e30, 1.0e30);
    m_threshold->setDecimals(6);
    addRow(u"Threshold"_s, m_threshold);
    addNote(u"Only voxels above the threshold contribute to the moment - this cleans up "
            u"M1/M2. Auto derives one from the whole cube (median + 3·σ via MAD); untick it "
            u"to set a value by hand. Tools > Statistics > Estimate Noise measures σ on a region you "
            u"choose, and 3σ of it is then offered here."_s);
    connect(m_mask, &QCheckBox::toggled, this, [this](bool) { updateThresholdEnabled(); });
    connect(m_auto, &QCheckBox::toggled, this, [this](bool) { updateThresholdEnabled(); });
    connect(m_noise, &QCheckBox::toggled, this, [this](bool on) {
        if (on) {
            m_auto->setChecked(false);
            m_threshold->setValue(3.0 * m_sigma);
        }
        updateThresholdEnabled();
    });
    updateThresholdEnabled();

    addNote(u"NaN / blanked voxels are excluded automatically · %1"_s.arg(scope));

    m_compute = addButton(u"Compute"_s, /*primary=*/true);
    connect(m_compute, &QPushButton::clicked, this, &MomentToolBlock::computeRequested);
}

void MomentToolBlock::updateRangeHint()
{
    const int s = m_start->value();
    const int e = m_end->value();
    const int n = e >= s ? e - s + 1 : 0;
    m_rangeHint->setText(u"%1 of %2 channels selected%3"_s.arg(n).arg(m_depth)
                                 .arg(e < s ? u"  ⚠ start must be ≤ end"_s : QString()));
}

void MomentToolBlock::updateThresholdEnabled()
{
    // The manual threshold is only editable when masking is on, and neither the
    // estimate nor Auto supplies it.
    const bool on = m_mask->isChecked();
    const bool fromNoise = m_noise->isVisibleTo(this) && m_noise->isChecked();
    m_noise->setEnabled(on);
    m_auto->setEnabled(on && !fromNoise);
    m_threshold->setEnabled(on && !fromNoise && !m_auto->isChecked());
}

void MomentToolBlock::setConfig(const visivo::moment::Config &config)
{
    {
        const QSignalBlocker block(m_order);
        const int at = m_order->findData(config.order);
        m_order->setCurrentIndex(at >= 0 ? at : 0);
    }
    m_orderHint->setText(orderHint(m_order->currentData().toInt()));
    m_start->setValue(std::clamp(config.channelStart + 1, 1, m_depth));
    m_end->setValue(std::clamp(config.channelEnd > 0 ? config.channelEnd + 1 : m_depth, 1, m_depth));
    m_mask->setChecked(config.maskEnabled);
    m_auto->setChecked(config.thresholdAuto);
    // Decimals first, for the value restored: a threshold converted to a larger
    // unit (0.1 uJy saved as 1e-7 Jy) would round to zero in six decimals.
    if (config.thresholdValue != 0.0 && std::isfinite(config.thresholdValue))
        m_threshold->setDecimals(std::max(
                m_threshold->decimals(),
                visivo::moment::thresholdDecimals(std::abs(config.thresholdValue))));
    m_threshold->setValue(config.thresholdValue);
    // With an estimate at hand, a masked moment starts from it.
    if (m_sigma > 0.0) {
        m_noise->setChecked(config.maskEnabled);
        if (m_noise->isChecked()) {
            m_auto->setChecked(false);
            m_threshold->setValue(3.0 * m_sigma);
        }
    }
    updateThresholdEnabled();
}

void MomentToolBlock::setOrder(int order)
{
    const int at = m_order->findData(order);
    if (at >= 0)
        m_order->setCurrentIndex(at);   // the hint follows through the combo's signal
}

void MomentToolBlock::setRestored(bool restored)
{
    m_restored->setVisible(restored);
}

bool MomentToolBlock::config(visivo::moment::Config *out, QString *problem) const
{
    const int start = m_start->value() - 1;
    const int end = m_end->value() - 1;
    if (!visivo::moment::validChannelRange(start, end)) {
        if (problem)
            *problem = u"Start channel must be less than or equal to end channel."_s;
        return false;
    }
    visivo::moment::Config c;
    c.order = m_order->currentData().toInt();
    c.channelStart = start;
    c.channelEnd = end;
    c.maskEnabled = m_mask->isChecked();
    c.thresholdAuto = m_auto->isChecked();
    c.thresholdValue = m_threshold->value();
    const bool fromNoise = m_noise->isVisibleTo(this) && m_noise->isChecked() && c.maskEnabled;
    if (fromNoise)
        c.thresholdValue = 3.0 * m_sigma;   // exact, not the box's rounding
    c.thresholdSource = fromNoise ? u"3σ of the noise estimate, %1"_s.arg(m_noiseWhere) : QString();
    if (out)
        *out = c;
    return true;
}

void MomentToolBlock::setNoiseEstimate(double sigma, const QString &where)
{
    if (!(sigma > 0.0))
        return;
    const bool first = !(m_sigma > 0.0);
    m_sigma = sigma;
    m_noiseWhere = where;
    const double threshold = 3.0 * sigma;
    m_noise->setText(u"3σ of the noise estimate (%1)"_s.arg(threshold, 0, 'g', 4));
    m_noise->setToolTip(u"σ = %1, measured with Tools > Statistics > Estimate Noise on %2."_s
                                .arg(sigma, 0, 'g', 4).arg(where));
    m_threshold->setDecimals(visivo::moment::thresholdDecimals(threshold));
    m_noise->show();
    if (first) {
        m_noise->setChecked(m_mask->isChecked());   // chosen by default
    } else if (m_noise->isChecked()) {
        m_threshold->setValue(threshold);   // a re-estimate moves the threshold with it
    }
    if (m_noise->isChecked()) {
        m_auto->setChecked(false);
        m_threshold->setValue(threshold);
    }
    updateThresholdEnabled();
    fitControls();   // the box now shows more decimals
}

void MomentToolBlock::rescaleThreshold(double factor)
{
    if (!(factor > 0.0) || !std::isfinite(factor))
        return;
    m_sigma *= factor;
    const double converted = m_threshold->value() * factor;
    // Decimals first, for the number it becomes: 0.1 uJy shown in Jy is 1e-7,
    // which six decimals would round to zero.
    for (const double v : { converted, 3.0 * m_sigma }) {
        if (v != 0.0 && std::isfinite(v))
            m_threshold->setDecimals(std::max(m_threshold->decimals(),
                                              visivo::moment::thresholdDecimals(std::abs(v))));
    }
    m_threshold->setValue(converted);
    if (m_sigma > 0.0) {
        m_noise->setText(u"3σ of the noise estimate (%1)"_s.arg(3.0 * m_sigma, 0, 'g', 4));
        if (m_noise->isChecked())
            m_threshold->setValue(3.0 * m_sigma);
    }
    fitControls();   // the box may show more decimals
}

void MomentToolBlock::setBusy(bool busy)
{
    // The run strip takes the button's place and says what is going on (ToolRunStrip.h).
    setRunnable(!busy);
}
