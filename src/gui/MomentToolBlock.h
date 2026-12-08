#ifndef MomentToolBlock_h
#define MomentToolBlock_h

// MomentToolBlock.h
// The parameters of the Moments tool, in the right Inspector (issue #685): the
// order, the channel range and the mask, with Compute at the bottom. It replaces
// the "Moment Map Settings" dialog. It holds no computation: MomentMapController
// reads config() when Compute is pressed and runs it, and the cube window
// mounts the block with claimToolSettings() while the tool is on.

#include "MomentParams.h"
#include "ToolParamBlock.h"

#include <QPointer>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

class MomentToolBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    /// @p depth is the cube's channel count (the range's limits); @p scope says
    /// where the moment is computed ("on the backend, locally", ...).
    MomentToolBlock(int depth, const QString &scope, QWidget *parent = nullptr);

    /// Stand on @p order and on the range and mask of @p config.
    void setConfig(const visivo::moment::Config &config);
    /// Stand on @p order, leaving the range and the mask as they are.
    void setOrder(int order);
    /// Say whether @p config came back from the last session on this cube.
    void setRestored(bool restored);
    /// The parameters as set. Fails, with the reason in @p problem, when the
    /// range is inverted. The noise-estimate threshold is exact, not the box's
    /// rounding, and records where it came from.
    bool config(visivo::moment::Config *out, QString *problem) const;

    /// The session's noise estimate (Tools > Statistics > Estimate Noise): offered as the
    /// mask threshold, 3σ, so σ is measured once and used here. Called again
    /// when the user estimates another region.
    void setNoiseEstimate(double sigma, const QString &where);
    /// The brightness unit shown changed by @p factor (issue #582): the threshold box
    /// and the noise estimate keep their physical value.
    void rescaleThreshold(double factor);
    /// Compute is greyed while a moment is under way (or the cube is loading).
    void setBusy(bool busy);

signals:
    void computeRequested();

private:
    void updateRangeHint();
    void updateThresholdEnabled();

    int m_depth;
    double m_sigma{ 0.0 };
    QString m_noiseWhere;
    QPointer<QComboBox> m_order;
    QPointer<QLabel> m_orderHint;
    QPointer<QSpinBox> m_start;
    QPointer<QSpinBox> m_end;
    QPointer<QLabel> m_rangeHint;
    QPointer<QCheckBox> m_mask;
    QPointer<QCheckBox> m_noise;
    QPointer<QCheckBox> m_auto;
    QPointer<QDoubleSpinBox> m_threshold;
    QPointer<QLabel> m_restored;
    QPointer<QPushButton> m_compute;
};

#endif   // MomentToolBlock_h
