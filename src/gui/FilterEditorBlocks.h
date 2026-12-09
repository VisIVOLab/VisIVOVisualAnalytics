#ifndef FilterEditorBlocks_h
#define FilterEditorBlocks_h

// FilterEditorBlocks.h
// The fields of a row filter and of a 3-D region (issue #818), in the layout of every
// other tool's parameters (ToolParamBlock). They replace the "Add Filter", "Edit
// Filter", "Select 3-D Region" and "Edit 3-D Region" dialogs of the particle window: the
// block opens under the filter list in Inspector > Analysis, beside the list it edits.
// The table viewer, whose list is a plain widget of its own, keeps a modal box and
// puts the same block in it (runFieldFilterDialog()), so the two share one set of fields.

#include "ToolParamBlock.h"
#include "app/BackendClient.h"
#include "CatalogueSelectionState.h"

#include <QPointer>
#include <QStringList>

#include <array>
#include <functional>
#include <optional>

class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPushButton;

/// A condition on one column: field, operator, value.
class FieldFilterEditor : public ToolParamBlock
{
    Q_OBJECT
public:
    explicit FieldFilterEditor(QWidget *parent = nullptr);

    /// Fill the block for a new filter over @p fields, or, with @p existing, to edit it.
    void begin(const QStringList &fields, const BackendTabularFilter *existing = nullptr);

signals:
    /// Add / Update was clicked with a complete condition.
    void applied(const BackendTabularFilter &filter);
    void cancelled();

private:
    QPointer<QLabel> m_title;
    QPointer<QComboBox> m_field;
    QPointer<QComboBox> m_op;
    QPointer<QLineEdit> m_value;
    QPointer<QPushButton> m_apply;
};

/// A named box or sphere over three coordinate columns.
class RegionFilterEditor : public ToolParamBlock
{
    Q_OBJECT
public:
    /// The places the window's own selections give a sphere to be centred on (#414):
    /// asked when a button is pressed, so they follow what is selected by then.
    struct Centres
    {
        std::function<std::optional<visivo::selection::RegionCentre>()> particle;
        std::function<std::optional<visivo::selection::RegionCentre>()> object;
        /// Why there is no object to centre on, for the button's tooltip.
        std::function<QString()> objectWhy;
    };

    explicit RegionFilterEditor(QWidget *parent = nullptr);

    /// Fill the block for a new region over @p fields (the coordinate columns first),
    /// starting from @p bounds ({x0, x1, y0, y1, z0, z1}), or, with @p existing, to edit
    /// it. @p takenNames answers the other regions' names, which a name may not repeat:
    /// asked when a name is offered and again when Add is pressed, since the list may have
    /// changed while the block stayed open.
    void begin(const QStringList &fields, const std::array<double, 6> &bounds,
               const std::function<QStringList()> &takenNames,
               const BackendTabularFilter *existing,
               const Centres &centres);

signals:
    void applied(const BackendTabularFilter &filter);
    void cancelled();

private:
    void accept();
    void centreOn(const std::function<std::optional<visivo::selection::RegionCentre>()> &source);
    void showShape();

    std::function<QStringList()> m_taken;
    QPointer<QLabel> m_title;
    QPointer<QLineEdit> m_name;
    QPointer<QComboBox> m_shape;
    QPointer<QComboBox> m_operation;
    std::array<QPointer<QComboBox>, 3> m_axes;
    std::array<QPointer<QDoubleSpinBox>, 6> m_box;      ///< x min, x max, y min, ...
    std::array<QPointer<QDoubleSpinBox>, 4> m_sphere;   ///< centre x, y, z, radius
    QPointer<QWidget> m_boxHost;
    QPointer<QWidget> m_sphereHost;
    QPointer<QPushButton> m_aroundParticle;
    QPointer<QPushButton> m_aroundObject;
    QPointer<QPushButton> m_apply;
    Centres m_centres;
};

/// A modal box with the field-filter fields, for a window whose filter list is not the
/// Inspector's. Nothing when it is cancelled.
std::optional<BackendTabularFilter> runFieldFilterDialog(QWidget *parent, const QStringList &fields,
                                                         const BackendTabularFilter *existing = nullptr);

#endif   // FilterEditorBlocks_h
