#ifndef NoiseRegionBlock_h
#define NoiseRegionBlock_h

#include "ToolParamBlock.h"

#include <QPointer>

class QLabel;
class QPushButton;
class QSpinBox;

// ---------------------------------------------------------------------------
// NoiseRegionBlock
//
// The parameters of Estimate Noise, in the right Inspector (issue #685): the
// spatial (x0,x1, y0,y1) and spectral (channelStart, channelEnd) region the
// estimate is taken over. All fields start at the full cube extent so the
// default behaviour is unchanged; Estimate is greyed until the selection is
// valid. The result stays a window of its own (ToolResultDialog).
// ---------------------------------------------------------------------------
class NoiseRegionBlock : public ToolParamBlock
{
    Q_OBJECT

public:
    explicit NoiseRegionBlock(int width, int height, int depth, QWidget *parent = nullptr);

    int x0()          const;
    int x1()          const;
    int y0()          const;
    int y1()          const;
    int channelStart() const;
    int channelEnd()   const;

    // Pre-fill the spinboxes (e.g. from the region last used for this dataset).
    // Values are clamped to the cube extent by the spinboxes.
    // @p origin says where the values came from (empty: the last session).
    void setRegion(int x0, int x1, int y0, int y1, int chStart, int chEnd,
                   const QString &origin = QString());

    /// Grey the inputs while an estimate is in flight.
    void setBusy(bool busy);

signals:
    /// The user pressed Estimate. The block stays on screen; the controller runs
    /// the estimate and puts its progress sheet on the cube window.
    void estimateRequested();

    // Emitted whenever any spinbox value changes (spatial or spectral) so
    // the cube viewer can paint live preview overlays: an amber rectangle
    // on the 2D slice (using x0..x1, y0..y1) AND a semi-transparent box
    // inside the 3D volume (using x0..x1, y0..y1, chStart..chEnd as the
    // X/Y/Z extent in pixel space, since the volume's Z axis is the
    // channel index).
    void regionPreviewChanged(int x0, int x1, int y0, int y1,
                              int chStart, int chEnd);

private:
    void validate();
    void resetToFullExtent();
    void emitRegion();

    const int m_width;
    const int m_height;
    const int m_depth;

    QPointer<QSpinBox> m_x0Spin;
    QPointer<QSpinBox> m_x1Spin;
    QPointer<QSpinBox> m_y0Spin;
    QPointer<QSpinBox> m_y1Spin;
    QPointer<QSpinBox> m_chStartSpin;
    QPointer<QSpinBox> m_chEndSpin;
    QPointer<QPushButton> m_okBtn;
    /// An estimate is in flight: Estimate stays unavailable regardless of bounds.
    bool m_busy{ false };
    // Helper labels under each section: refreshed live in validate() with
    // pixel / channel counts plus scientific picking guidance, so the user
    // doesn't have to read the docs to know what makes a good region.
    QPointer<QLabel> m_spatialHint;
    QPointer<QLabel> m_spectralHint;
    // Shown (via setRegion) only when the spinboxes were pre-filled from a
    // previously-saved region for this dataset, so the restore is visible.
    QPointer<QLabel> m_restoredHint;
};

#endif // NoiseRegionBlock_h
