#ifndef KinematicModelBlock_h
#define KinematicModelBlock_h

// KinematicModelBlock.h
// The build parameters of the Kinematic Model tool, in the right Inspector: the disc's
// geometry and velocities, the optional per-ring profile (warp / rotation curve), the fit
// from the lasso selection, and Overlay at the bottom. It replaces the "Tilted-Ring Kinematic
// Model" dialog. It holds no model logic: vtkWindowCube reads model() when Overlay is pressed
// and runs the build, and mounts the block with claimToolSettings() while the tool is on.

#include "KinematicRings.h"
#include "ToolParamBlock.h"

#include <QPointer>
#include <QVariantMap>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTableWidget;

class KinematicModelBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    /// The model as typed: a flat disc when @c rings is empty, the per-ring profile
    /// (x0, y0, Vsys and sigma stay shared) otherwise.
    struct Model
    {
        double x0{ 0 }, y0{ 0 }, pa{ 0 }, incl{ 0 }, rmax{ 0 }, vsys{ 0 }, vrot{ 0 }, sigma{ 0 };
        QVector<visivo::kinematic::Ring> rings;
    };

    /// @p nx, @p ny are the cube's size (the centre's range); @p dataset names the file the
    /// rings are saved beside; @p start are the velocities the block opens on, from the cube's
    /// spectral band.
    KinematicModelBlock(int nx, int ny, const QString &dataset,
                        const visivo::kinematic::StartVelocities &start = {},
                        QWidget *parent = nullptr);

    /// The model, or false with the reason in @p problem (a ring that does not read).
    bool model(Model *out, QString *problem) const;
    /// What the next session on this cube starts from (AnalysisParamStore's map).
    QVariantMap savedParameters() const;
    /// Stand on the parameters of the last session on this cube.
    void restore(const QVariantMap &saved);
    /// Stand on a fit's result: the per-ring profile is on when it found rings enough to vary.
    void setModel(const Model &fit);

    /// The "Fit from the lasso selection" button and the text under it, for the window to
    /// enable and word as the selection comes and goes.
    QPushButton *fitButton() const;
    QLabel *fitInfo() const;

    /// Overlay is greyed while a model is being built.
    void setBusy(bool busy);

    /// What the last fit found, and what the last overlaid model leaves behind: the two
    /// lines under the fit button. A new fit drops the overlay line (it described another
    /// model). Both are saved with the parameters.
    void setFitSummary(const QString &text);
    void setOverlaySummary(const QString &text);
    QString fitSummary() const { return m_fitText; }
    QString overlaySummary() const { return m_overlayText; }

signals:
    void overlayRequested();
    void fitRequested();

private:
    void addRingRow(const visivo::kinematic::Ring &ring);
    void saveRings();
    /// The table's rings as typed (see parseRings).
    QVector<visivo::kinematic::Ring> tableRings(QString *error) const;

    void refreshSummary();

    QString m_dataset;
    QString m_fitText, m_overlayText;
    QPointer<QDoubleSpinBox> m_x0, m_y0, m_pa, m_incl, m_rmax, m_vsys, m_vrot, m_sigma;
    QPointer<QCheckBox> m_perRing;
    QPointer<QTableWidget> m_ringTable;
    QPointer<QWidget> m_ringButtons;
    QPointer<QPushButton> m_fitButton;
    QPointer<QLabel> m_fitInfo;
    QPointer<QPushButton> m_overlayButton;
};

#endif   // KinematicModelBlock_h
