#ifndef RAYTRACESETTINGSPANEL_H
#define RAYTRACESETTINGSPANEL_H

// The settings of a ray-traced particle render (issue #101): its style (a 3-D
// render, or a projected map), its particles (size, light, contrast) and its
// tone. Shared by the point viewer's "Ray-traced" shape (in its sidebar) and
// the render dialog, so a still renders what the view shows.

#include "ParticleGLView.h"

#include <QJsonObject>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QHBoxLayout;
class QSpinBox;
class QToolButton;

class RaytraceSettingsPanel : public QWidget
{
    Q_OBJECT

public:
    /// @p defaultSize: the column the backend declares as the table's smoothing lengths (a Gadget
    /// gas's HSML), which the Size starts on; empty: the neighbours (#728).
    explicit RaytraceSettingsPanel(const QStringList &numericColumns,
                                   const QString &defaultSize = QString(),
                                   QWidget *parent = nullptr);

    bool projected() const;
    double absorption() const;
    /// The request fields these settings set (app/routers/particle_render.py):
    /// sizes, light, style; merged over the view's positions, filters, colours.
    QJsonObject fields() const;
    /// The tone fields, the exposure ``base`` (0: the backend's automatic
    /// one) and the stops chosen over it.
    QJsonObject tone(double base) const;
    /// The same for the GPU view; ``viewColour``: the view's colour request
    /// (its colour function, for a map's hue by the view's colours).
    ParticleGLView::Tone gpuTone(const QJsonObject &viewColour) const;
    /// What the backend prepares the particles from, in a request: a new key,
    /// new particles to fetch (a projected map's colours are drawn here).
    static QString particlesKey(const QJsonObject &request);

    /// The table's box is periodic and known (a Gadget snapshot's BoxSize):
    /// the "Periodic box" choice shows, on by default; off sends ``period: 0``.
    void setPeriodicBoxKnown(bool known);

    /// The setup of one pane of an object's maps (#393): a projected map sized by the table's
    /// smoothing lengths and weighted by its mass, hue by the density (@p colourByDensity) or
    /// by the view's colours, @p depth thick (0: everything). Asks for the particles once.
    void applyObjectMap(bool colourByDensity, double depth);
    /// Switch between the 3-D light and a projected map, as the Mode choice does.
    void setProjected(bool projected);
    /// The map's depth (its slab), 0: everything; shared by the panes of a comparison.
    double depth() const;
    void setDepth(double depth);
    /// A projected map is on and sized by a smoothing-length column: an SPH reconstruction.
    bool sphMap() const;
    /// The particles are sized by a smoothing-length column, in either mode (#728).
    bool smoothingLengthSize() const;
    /// The SPH kernel of the smoothing lengths (a name of visivo::smooth::kSphKernels): the
    /// projected map's, and the one a 3-D render's Gaussian has the width of. It is sent, and
    /// the control on, only when smoothingLengthSize(); the panes of a comparison share it.
    QString kernel() const;
    void setKernel(const QString &kernel);

    /// All of it, to start another panel from this one.
    QJsonObject settings() const;
    void setSettings(const QJsonObject &settings);

signals:
    /// The particles or the style changed: what is drawn must be fetched again.
    void particlesChanged();
    /// Only the tone (or a map's colours) changed: what is drawn is graded again.
    void toneChanged();

private:
    void syncRows();
    static void setRowVisible(QWidget *field, bool visible);

    QComboBox *m_mode{ nullptr };
    QGroupBox *m_projectedBox{ nullptr };
    QComboBox *m_colourBy{ nullptr };
    QComboBox *m_kernel{ nullptr };
    QComboBox *m_map{ nullptr };
    QCheckBox *m_mapLog{ nullptr };
    QDoubleSpinBox *m_slab{ nullptr };
    QDoubleSpinBox *m_decades{ nullptr };
    QComboBox *m_size{ nullptr };
    QSpinBox *m_neighbours{ nullptr };
    QDoubleSpinBox *m_sizeScale{ nullptr };
    QCheckBox *m_periodic{ nullptr };
    bool m_periodicKnown{ false };
    QComboBox *m_light{ nullptr };
    QCheckBox *m_lightLog{ nullptr };
    QDoubleSpinBox *m_contrast{ nullptr };
    QComboBox *m_quantity{ nullptr };
    QDoubleSpinBox *m_absorption{ nullptr };
    QDoubleSpinBox *m_exposureEv{ nullptr };
    QComboBox *m_curve{ nullptr };
    QDoubleSpinBox *m_stretch{ nullptr };
    QDoubleSpinBox *m_gamma{ nullptr };
    QDoubleSpinBox *m_saturation{ nullptr };
    // The essentials show; the rest behind "More settings".
    QToolButton *m_more{ nullptr };
    QFormLayout *m_particlesForm{ nullptr };
    QHBoxLayout *m_sizeRow{ nullptr };
};

#endif // RAYTRACESETTINGSPANEL_H
