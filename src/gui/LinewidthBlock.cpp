#include "LinewidthBlock.h"

#include "MomentParams.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>

#include <algorithm>

using namespace Qt::StringLiterals;
namespace sp = visivo::spectral;

LinewidthBlock::LinewidthBlock(int depth, double initialThreshold, const QString &axisType,
                               const QString &axisUnit, QWidget *parent)
    : ToolParamBlock(parent)
    , m_depth(std::max(1, depth))
    , m_axis(sp::classifyAxis(axisType, axisUnit))
{
    addNote(u"A map of the line's width at each pixel, from the spectrum along the third "
            u"axis, in km/s when the axis has a rest frequency or is a velocity. A pixel with "
            u"no line (a peak under 5 times the noise of its 3-channel smoothed spectrum) or "
            u"a width outside one channel to the selected range is left blank. The map opens "
            u"as a product pane and a Session Data row."_s);

    addSection(u"Method"_s);
    auto *axisInfo = new QLabel(sp::axisLabel(m_axis)
                                + (axisUnit.trimmed().isEmpty() ? QString()
                                                                : u" (%1)"_s.arg(axisUnit.trimmed())));
    axisInfo->setToolTip(u"The spectral (third) axis, classified from the dataset's WCS. It "
                         u"decides whether a rest frequency is needed."_s);
    addRow(u"Spectral axis"_s, axisInfo);

    // Three methods, because the cost differs by orders of magnitude: the Gaussian
    // fit runs one curve fit PER PIXEL (minutes on a large cube), while both
    // others are vectorised over the whole chunk (seconds). The equivalent width
    // never needed a fit at all: it is M0/peak.
    m_method = new QComboBox;
    m_method->addItem(u"FWHM, Gaussian fit (slow)"_s, u"fwhm"_s);
    m_method->addItem(u"FWHM, moment-2 (fast)"_s, u"fwhm_fast"_s);
    m_method->addItem(u"Equivalent width (fast)"_s, u"ew"_s);
    m_method->setToolTip(
            u"FWHM (Gaussian fit): 2.3548·σ from a per-pixel Gaussian fit; no baseline is "
            u"fitted, so subtract one first if the continuum is not flat. Exact for "
            u"Gaussian-like emission, and the only one that costs a fit per pixel.\n\n"
            u"FWHM (moment-2): 2.3548·√M2, the intensity-weighted velocity dispersion. "
            u"Vectorised, so seconds instead of minutes; it differs from the fit where "
            u"the profile is non-Gaussian (double-horned, self-absorbed, blended).\n\n"
            u"Equivalent width: M0/peak, a model-free width. Needs no fit either way."_s);
    addRow(u"Method"_s, m_method);

    // Only a frequency, wavelength or unknown axis asks for it.
    m_restFreq = new QDoubleSpinBox;
    m_restFreq->setRange(0.0, 1000.0);
    m_restFreq->setDecimals(6);
    m_restFreq->setSuffix(u" GHz"_s);
    m_restFreq->setToolTip(u"Rest frequency used to convert from frequency to velocity. "
                           u"Required for frequency and wavelength axes."_s);
    if (m_axis != sp::AxisKind::Velocity)
        addRow(u"Rest frequency"_s, m_restFreq);
    else {
        m_restFreq->setParent(this);   // unused for a velocity axis, but owned
        m_restFreq->hide();            // not in a layout: it would sit at (0,0)
    }

    addSection(u"Channels"_s);
    m_start = new QSpinBox;
    m_end = new QSpinBox;
    m_start->setRange(1, m_depth);
    m_end->setRange(1, m_depth);
    m_start->setValue(1);
    m_end->setValue(m_depth);
    addRow(u"Start channel"_s, m_start);
    addRow(u"End channel"_s, m_end);

    addSection(u"Mask"_s);
    m_mask = new QCheckBox(u"Enable threshold mask"_s);
    m_mask->setToolTip(u"Leave out the samples under the threshold from the fit and the sums. "
                       u"Which pixels have a line is decided before, on the unmasked spectrum, "
                       u"so the mask never removes a bright source."_s);
    addRow(QString(), m_mask);
    m_threshold = new QDoubleSpinBox;
    m_threshold->setRange(-1.0e30, 1.0e30);
    m_threshold->setDecimals(6);
    m_threshold->setValue(initialThreshold);
    m_threshold->setEnabled(false);
    addRow(u"Threshold"_s, m_threshold);
    m_thresholdNote = addNote({});
    m_thresholdNote->hide();
    QObject::connect(m_mask, &QCheckBox::toggled, m_threshold, &QWidget::setEnabled);
    // A value typed by hand is no longer the estimate's: say so, and record none.
    QObject::connect(m_threshold, &QDoubleSpinBox::valueChanged, this, [this]() {
        m_thresholdTouched = true;
        m_thresholdSource.clear();
        m_thresholdNote->hide();
    });

    QPushButton *compute = addButton(u"Compute"_s, /*primary=*/true);
    QObject::connect(compute, &QPushButton::clicked, this, [this]() { emit computeRequested(); });
}

void LinewidthBlock::setRestFrequencyHz(double restFreqHz)
{
    if (restFreqHz > 0.0)
        m_restFreq->setValue(restFreqHz / 1.0e9);
}

void LinewidthBlock::setNoiseEstimate(double sigma, const QString &where)
{
    if (!(sigma > 0.0) || m_thresholdTouched)
        return;
    m_estimateThreshold = 3.0 * sigma;
    {
        const QSignalBlocker block(m_threshold);   // not a hand edit
        m_threshold->setDecimals(visivo::moment::thresholdDecimals(m_estimateThreshold));
        m_threshold->setValue(m_estimateThreshold);
    }
    m_mask->setChecked(true);
    m_thresholdSource = u"3σ of the noise estimate, %1"_s.arg(where);
    m_thresholdNote->setText(u"3σ of the noise estimate (σ = %1, %2); edit to override."_s
                                     .arg(sigma, 0, 'g', 4)
                                     .arg(where));
    m_thresholdNote->show();
}

std::optional<LinewidthBlock::Request> LinewidthBlock::request()
{
    sp::LinewidthInputs in;
    in.channelStart = m_start->value();
    in.channelEnd = m_end->value();
    in.depth = m_depth;
    in.axis = m_axis;
    in.restFreqGHz = m_restFreq->value();
    const QString problem = sp::linewidthProblem(in);
    if (!problem.isEmpty()) {
        setStatus(problem, /*error=*/true);
        return std::nullopt;
    }
    setStatus({});

    Request r;
    r.channelStart = in.channelStart - 1;   // 0-based from here on
    r.channelEnd = in.channelEnd - 1;
    r.maskEnabled = m_mask->isChecked();
    // The estimate's exact 3σ while it still sets the value; the box rounds.
    r.threshold = static_cast<float>(m_thresholdSource.isEmpty() ? m_threshold->value()
                                                                 : m_estimateThreshold);
    r.restFreqHz = sp::linewidthRestFreqHz(m_axis, in.restFreqGHz);
    r.method = sp::linewidthMethod(m_method->currentData().toString());
    r.recipe = sp::linewidthRecipe(m_method->currentText(), in.channelStart, in.channelEnd,
                                   r.maskEnabled, static_cast<double>(r.threshold),
                                   m_thresholdSource, r.restFreqHz);
    return r;
}

void LinewidthBlock::setBusy(bool busy)
{
    setRunnable(!busy, busy ? tr("A line-width map is being computed.") : QString());
    for (QWidget *w : { static_cast<QWidget *>(m_method), static_cast<QWidget *>(m_restFreq),
                        static_cast<QWidget *>(m_start), static_cast<QWidget *>(m_end),
                        static_cast<QWidget *>(m_mask) })
        w->setEnabled(!busy);
    m_threshold->setEnabled(!busy && m_mask->isChecked());
}
