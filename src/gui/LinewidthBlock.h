#ifndef LinewidthBlock_h
#define LinewidthBlock_h

// LinewidthBlock.h
// The parameters of the Line-Width Map, in the right Inspector (issue #685):
// the method, the rest frequency a frequency axis needs, the channel range and
// the threshold mask, with Compute at the bottom. It replaces the Line-Width
// Map window. It holds no computation: the cube window reads request() when
// Compute is pressed and runs it, so a run outlives the block.

#include "SpectralToolParams.h"
#include "ToolParamBlock.h"

#include <QPointer>
#include <QVariantMap>

#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

class LinewidthBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    /// What a run needs, as plain values: nothing in it points at the block.
    struct Request
    {
        int channelStart{ 0 };   ///< 0-based, inclusive
        int channelEnd{ 0 };
        bool maskEnabled{ false };
        float threshold{ 0.0f };
        double restFreqHz{ 0.0 };   ///< 0 for a velocity axis
        visivo::spectral::LinewidthMethod method;
        QVariantMap recipe;   ///< how the map was made, for its provenance
    };

    /// @p axisType / @p axisUnit are the backend's CTYPE3 / CUNIT3 (empty when
    /// unknown); @p initialThreshold is the mask's starting value.
    LinewidthBlock(int depth, double initialThreshold, const QString &axisType,
                   const QString &axisUnit, QWidget *parent = nullptr);

    /// The session's noise estimate: the mask is turned on at 3σ of it, and the
    /// map's provenance says so. Called again on a re-estimate; once the
    /// threshold has been edited by hand it is the user's and is left alone.
    void setNoiseEstimate(double sigma, const QString &where);
    /// The cube's rest frequency (RESTFRQ), so a frequency cube's widths come
    /// out in km/s without the user retyping what the header already says.
    void setRestFrequencyHz(double restFreqHz);
    /// The parameters as set, or nothing with the reason shown in the block.
    std::optional<Request> request();
    /// Compute is greyed while a run is in flight.
    void setBusy(bool busy);

signals:
    void computeRequested();

private:
    int m_depth;
    visivo::spectral::AxisKind m_axis;
    QString m_thresholdSource;    ///< "3σ of the noise estimate, …"; empty when typed
    double m_estimateThreshold{ 0.0 };   ///< exact 3σ (the box rounds)
    bool m_thresholdTouched{ false };    ///< edited by hand: estimates no longer apply
    QPointer<QComboBox> m_method;
    QPointer<QDoubleSpinBox> m_restFreq;
    QPointer<QSpinBox> m_start;
    QPointer<QSpinBox> m_end;
    QPointer<QCheckBox> m_mask;
    QPointer<QDoubleSpinBox> m_threshold;
    QPointer<QLabel> m_thresholdNote;
};

#endif   // LinewidthBlock_h
