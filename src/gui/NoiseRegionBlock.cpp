#include "NoiseRegionBlock.h"

#include <QLabel>
#include <QPushButton>
#include <QSpinBox>

#include <algorithm>

using namespace Qt::StringLiterals;

NoiseRegionBlock::NoiseRegionBlock(int width, int height, int depth, QWidget *parent)
    : ToolParamBlock(parent)
    , m_width(width)
    , m_height(height)
    , m_depth(depth)
{
    const int xMax = std::max(0, width  - 1);
    const int yMax = std::max(0, height - 1);
    const int zMax = std::max(0, depth  - 1);

    auto makeSpinBox = [&](int lo, int hi, int val) -> QSpinBox * {
        auto *sb = new QSpinBox;
        sb->setRange(lo, hi);
        sb->setValue(val);
        sb->setAlignment(Qt::AlignRight);
        return sb;
    };

    addNote(u"Pick a region of the cube where the signal is line-free - the backend "
            u"computes a robust noise estimate over it. Defaults to the full cube extent."_s);

    // Hidden until setRegion() restores a previously-saved region for this cube.
    m_restoredHint = addNote(u"↺ Restored from your last session for this cube."_s);
    m_restoredHint->hide();

    // ── SPATIAL REGION ───────────────────────────────────────────────────
    addSection(u"Spatial region (pixels)"_s);
    m_x0Spin = makeSpinBox(0, xMax, 0);
    m_x1Spin = makeSpinBox(0, xMax, xMax);
    m_y0Spin = makeSpinBox(0, yMax, 0);
    m_y1Spin = makeSpinBox(0, yMax, yMax);
    addRow(u"X (columns)"_s, rangeRow(m_x0Spin, m_x1Spin));
    addRow(u"Y (rows)"_s,    rangeRow(m_y0Spin, m_y1Spin));
    m_spatialHint = addNote({});

    // ── SPECTRAL RANGE ───────────────────────────────────────────────────
    addSection(u"Spectral range (channels)"_s);
    // Channels from 1, as on the channel bar; the accessors and the preview
    // signal stay 0-based, which is what the backend and the overlay use.
    m_chStartSpin = makeSpinBox(1, zMax + 1, 1);
    m_chEndSpin   = makeSpinBox(1, zMax + 1, zMax + 1);
    addRow(u"Start → End"_s, rangeRow(m_chStartSpin, m_chEndSpin));
    m_spectralHint = addNote({});

    // How the noise is computed (MAD, blanks excluded), so users need not open
    // the docs.
    addNote(u"σ = 1.4826 · MAD per channel (robust 1σ for Gaussian noise) · "
            u"zero / NaN-blanked pixels excluded automatically when they "
            u"dominate the selection."_s);

    // Estimate does NOT close anything: the block stays on screen across the
    // compute and is ready for the next region.
    auto *resetBtn = addButton(u"Reset to Full Extent"_s);
    m_okBtn = addButton(u"Estimate"_s, /*primary=*/true);
    QObject::connect(m_okBtn,  &QPushButton::clicked, this, &NoiseRegionBlock::estimateRequested);
    QObject::connect(resetBtn, &QPushButton::clicked, this, &NoiseRegionBlock::resetToFullExtent);

    // Wire live validation + live preview emission. All six spinboxes (4
    // spatial + 2 spectral) notify the cube viewer via regionPreviewChanged
    // so it can keep the 2D slice rectangle AND the 3D volume box in sync
    // with the user's selection while they tune the bounds.
    const auto onAny = [this]() {
        this->validate();
        this->emitRegion();
    };
    QObject::connect(m_x0Spin,      &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_x1Spin,      &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_y0Spin,      &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_y1Spin,      &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_chStartSpin, &QSpinBox::valueChanged, this, onAny);
    QObject::connect(m_chEndSpin,   &QSpinBox::valueChanged, this, onAny);

    validate();
    // Emit once at construction so the cube viewer paints the initial
    // (full-extent) overlays right away when the tool is switched on.
    emitRegion();
}

void NoiseRegionBlock::emitRegion()
{
    emit regionPreviewChanged(m_x0Spin->value(), m_x1Spin->value(),
                              m_y0Spin->value(), m_y1Spin->value(),
                              channelStart(), channelEnd());
}

void NoiseRegionBlock::validate()
{
    const int x0 = m_x0Spin->value(), x1 = m_x1Spin->value();
    const int y0 = m_y0Spin->value(), y1 = m_y1Spin->value();
    const int c0 = m_chStartSpin->value(), c1 = m_chEndSpin->value();
    const bool xOk = (x0 <= x1), yOk = (y0 <= y1), cOk = (c0 <= c1);
    // Never available while an estimate is in flight, whatever the bounds say.
    m_okBtn->setEnabled(xOk && yOk && cOk && !m_busy);

    // Spatial hint: pixel count + "ratio of footprint" + range warning.
    if (m_spatialHint) {
        if (!xOk || !yOk) {
            m_spatialHint->setText(u"⚠ start must be ≤ end on both axes."_s);
        } else {
            const qint64 wPx = qint64(x1) - x0 + 1;
            const qint64 hPx = qint64(y1) - y0 + 1;
            const qint64 nPx = wPx * hPx;
            const qint64 totalPx = qint64(std::max(1, m_width))
                                  * qint64(std::max(1, m_height));
            const int pct = totalPx > 0
                            ? static_cast<int>((100 * nPx) / totalPx) : 0;
            m_spatialHint->setText(
                    u"%1 × %2 pixels (%3 total, %4% of the cube footprint). "
                    u"Pick an off-source area inside the data footprint - "
                    u"avoid blanked borders or the result is mostly zero."_s
                            .arg(wPx).arg(hPx)
                            .arg(nPx).arg(pct));   // not the system locale: "54.880" read as a decimal
        }
    }

    // Spectral hint: channel count + line-free vs full-range guidance.
    if (m_spectralHint) {
        if (!cOk) {
            m_spectralHint->setText(u"⚠ start must be ≤ end."_s);
        } else {
            const int n = c1 - c0 + 1;
            const int total = std::max(1, m_depth);
            m_spectralHint->setText(
                    u"%1 of %2 channels selected. Restrict to line-free "
                    u"channels for a clean σ; leave full range for a per-"
                    u"channel σ across the whole bandpass."_s
                            .arg(n).arg(total));
        }
    }
}

void NoiseRegionBlock::resetToFullExtent()
{
    m_x0Spin->setValue(0);
    m_x1Spin->setValue(std::max(0, m_width  - 1));
    m_y0Spin->setValue(0);
    m_y1Spin->setValue(std::max(0, m_height - 1));
    m_chStartSpin->setValue(1);
    m_chEndSpin->setValue(std::max(1, m_depth));
}

int NoiseRegionBlock::x0()          const { return m_x0Spin->value(); }
int NoiseRegionBlock::x1()          const { return m_x1Spin->value(); }
int NoiseRegionBlock::y0()          const { return m_y0Spin->value(); }
int NoiseRegionBlock::y1()          const { return m_y1Spin->value(); }
int NoiseRegionBlock::channelStart() const { return m_chStartSpin->value() - 1; }
int NoiseRegionBlock::channelEnd()   const { return m_chEndSpin->value() - 1; }

void NoiseRegionBlock::setRegion(int x0, int x1, int y0, int y1, int chStart, int chEnd,
                                  const QString &origin)
{
    // The spinboxes clamp out-of-range values to the cube extent. Setting them
    // fires the valueChanged connections → validate() + emitRegion() run, so the
    // OK-enabled state and the live preview reflect the restored region.
    m_x0Spin->setValue(x0);
    m_x1Spin->setValue(x1);
    m_y0Spin->setValue(y0);
    m_y1Spin->setValue(y1);
    m_chStartSpin->setValue(chStart + 1);   // 0-based in, shown from 1
    m_chEndSpin->setValue(chEnd + 1);
    if (m_restoredHint) {
        if (!origin.isEmpty())
            m_restoredHint->setText(origin);
        m_restoredHint->show();   // called only when the values were filled in for the user
    }
}

void NoiseRegionBlock::setBusy(bool busy)
{
    // Estimate is available only when NOT busy AND the region is valid. Setting
    // it straight from `busy` made completion re-enable the button over invalid
    // bounds, and validate() firing during a run re-enabled it mid-compute
    //. The two conditions live in one place: validate().
    m_busy = busy;
    validate();
}
