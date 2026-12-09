#include "FilterEditorBlocks.h"

#include <QComboBox>
#include <QDialog>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <cmath>
#include <limits>

using namespace Qt::StringLiterals;
namespace sel = visivo::selection;

namespace {

/// A form for a group of rows that one choice shows and another hides. Rows too long for
/// "label | field" drop the field under its label, as in the block's own sections.
QFormLayout *groupForm(QWidget *host)
{
    auto *form = new QFormLayout(host);
    form->setContentsMargins(0, 0, 0, 0);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(4);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    return form;
}

QDoubleSpinBox *coordinateSpin(QWidget *parent)
{
    auto *spin = new QDoubleSpinBox(parent);
    spin->setDecimals(8);
    spin->setRange(-std::numeric_limits<double>::max(), std::numeric_limits<double>::max());
    spin->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    return spin;
}

}   // namespace

// ── A condition on a column ──────────────────────────────────────────────────

FieldFilterEditor::FieldFilterEditor(QWidget *parent) : ToolParamBlock(parent)
{
    m_title = addSection(u"Add field filter"_s);
    m_field = new QComboBox(this);
    addRow(u"Field"_s, m_field);
    m_op = new QComboBox(this);
    m_op->addItems({ u"="_s, u"!="_s, u">"_s, u">="_s, u"<"_s, u"<="_s, u"contains"_s, u"in"_s });
    addRow(u"Operator"_s, m_op);
    m_value = new QLineEdit(this);
    m_value->setPlaceholderText(u"value (comma-separated for 'in')"_s);
    addRow(u"Value"_s, m_value);

    m_apply = addButton(u"Add"_s, /*primary=*/true);
    QPushButton *cancel = addButton(u"Cancel"_s);
    connect(m_apply, &QPushButton::clicked, this, [this]() {
        const auto filter = sel::fieldCondition(m_field->currentText(), m_op->currentText(),
                                                m_value->text());
        if (!filter) {
            setStatus(u"Give a field and a value."_s, /*error=*/true);
            return;
        }
        setStatus(QString());
        emit applied(*filter);
    });
    connect(cancel, &QPushButton::clicked, this, &FieldFilterEditor::cancelled);
    // Enter in the value field adds it, as the dialog's default button did.
    connect(m_value, &QLineEdit::returnPressed, m_apply, &QPushButton::click);
}

void FieldFilterEditor::begin(const QStringList &fields, const BackendTabularFilter *existing)
{
    m_title->setText(existing ? u"Edit field filter"_s : u"Add field filter"_s);
    m_apply->setText(existing ? u"Update"_s : u"Add"_s);
    m_field->clear();
    m_field->addItems(fields);
    m_op->setCurrentIndex(0);
    m_value->clear();
    if (existing) {
        m_field->setCurrentText(existing->field);
        m_op->setCurrentText(existing->op);
        m_value->setText(existing->value);
    }
    setStatus(QString());
    fitControls();
}

// ── A box or a sphere ────────────────────────────────────────────────────────

RegionFilterEditor::RegionFilterEditor(QWidget *parent) : ToolParamBlock(parent)
{
    m_title = addSection(u"Select 3-D region"_s);
    m_name = new QLineEdit(this);
    m_name->setPlaceholderText(u"e.g. Northern outflow"_s);
    addRow(u"Name"_s, m_name);
    m_shape = new QComboBox(this);
    m_shape->addItem(u"Box"_s, u"box"_s);
    m_shape->addItem(u"Sphere"_s, u"sphere"_s);
    addRow(u"Shape"_s, m_shape);
    m_operation = new QComboBox(this);
    m_operation->addItem(u"Inside"_s, u"inside"_s);
    m_operation->addItem(u"Outside"_s, u"outside"_s);
    addRow(u"Keep"_s, m_operation);

    // One row per column and per number, not three side by side: the Inspector is 320 px wide.
    addSection(u"Coordinates"_s);
    static const char *const axisNames[3] = { "X", "Y", "Z" };
    for (int i = 0; i < 3; ++i) {
        m_axes[i] = new QComboBox(this);
        addRow(u"%1 column"_s.arg(QLatin1StringView(axisNames[i])), m_axes[i]);
    }

    m_boxHost = new QWidget(this);
    QFormLayout *boxForm = groupForm(m_boxHost);
    for (int i = 0; i < 3; ++i) {
        for (int end = 0; end < 2; ++end) {
            auto *spin = coordinateSpin(m_boxHost);
            m_box[std::size_t(i * 2 + end)] = spin;
            boxForm->addRow(u"%1 %2"_s.arg(QLatin1StringView(axisNames[i]),
                                           end == 0 ? u"min"_s : u"max"_s),
                            spin);
        }
    }
    addWidget(m_boxHost);

    m_sphereHost = new QWidget(this);
    QFormLayout *sphereForm = groupForm(m_sphereHost);
    for (int i = 0; i < 3; ++i) {
        m_sphere[std::size_t(i)] = coordinateSpin(m_sphereHost);
        sphereForm->addRow(u"%1 centre"_s.arg(QLatin1StringView(axisNames[i])),
                           m_sphere[std::size_t(i)]);
    }
    m_sphere[3] = coordinateSpin(m_sphereHost);
    m_sphere[3]->setMinimum(std::numeric_limits<double>::min());
    sphereForm->addRow(u"Radius"_s, m_sphere[3]);
    // Around a particle picked in the view or a SubFind object selected in the session:
    // its position, and for the object the radius its catalogue gives it.
    auto *around = new QWidget(m_sphereHost);
    auto *aroundLayout = new QHBoxLayout(around);
    aroundLayout->setContentsMargins(0, 0, 0, 0);
    m_aroundParticle = new QPushButton(u"Selected particle"_s, around);
    m_aroundObject = new QPushButton(u"SubFind object"_s, around);
    aroundLayout->addWidget(m_aroundParticle);
    aroundLayout->addWidget(m_aroundObject);
    sphereForm->addRow(u"Around"_s, around);
    addWidget(m_sphereHost);

    m_apply = addButton(u"Add region"_s, /*primary=*/true);
    QPushButton *cancel = addButton(u"Cancel"_s);
    connect(m_apply, &QPushButton::clicked, this, &RegionFilterEditor::accept);
    // Enter in the name or in a number adds the region, as the dialog's default button did
    // (a number being typed is settled first).
    connect(m_name, &QLineEdit::returnPressed, m_apply, &QPushButton::click);
    for (QAbstractSpinBox *spin : findChildren<QAbstractSpinBox *>())
        clickOnEnter(spin, m_apply);
    connect(cancel, &QPushButton::clicked, this, &RegionFilterEditor::cancelled);
    connect(m_shape, &QComboBox::currentIndexChanged, this, &RegionFilterEditor::showShape);
    connect(m_aroundParticle, &QPushButton::clicked, this,
            [this]() { centreOn(m_centres.particle); });
    connect(m_aroundObject, &QPushButton::clicked, this, [this]() { centreOn(m_centres.object); });
}

void RegionFilterEditor::showShape()
{
    const bool box = m_shape->currentData().toString() == u"box"_s;
    m_boxHost->setVisible(box);
    m_sphereHost->setVisible(!box);
}

void RegionFilterEditor::begin(const QStringList &fields, const std::array<double, 6> &bounds,
                               const std::function<QStringList()> &takenNames,
                               const BackendTabularFilter *existing,
                               const Centres &centres)
{
    m_taken = takenNames;
    m_centres = centres;
    m_title->setText(existing ? u"Edit 3-D region"_s : u"Select 3-D region"_s);
    m_apply->setText(existing ? u"Update region"_s : u"Add region"_s);
    m_name->setText(existing ? existing->name
                             : sel::nextRegionName(takenNames ? takenNames() : QStringList()));
    {
        const QSignalBlocker blocker(m_shape);
        m_shape->setCurrentIndex(existing && existing->shape == u"sphere"_s ? 1 : 0);
    }
    m_operation->setCurrentIndex(existing && existing->op == u"outside"_s ? 1 : 0);
    for (int i = 0; i < 3; ++i) {
        m_axes[i]->clear();
        m_axes[i]->addItems(fields);
        m_axes[i]->setCurrentText(existing ? existing->fields.value(i) : fields.value(i));
    }
    const bool isBox = existing && existing->shape == u"box"_s;
    const bool isSphere = existing && existing->shape == u"sphere"_s;
    for (int i = 0; i < 3; ++i) {
        m_box[std::size_t(i * 2)]->setValue(isBox ? existing->minimum[std::size_t(i)]
                                                  : bounds[std::size_t(i * 2)]);
        m_box[std::size_t(i * 2 + 1)]->setValue(isBox ? existing->maximum[std::size_t(i)]
                                                      : bounds[std::size_t(i * 2 + 1)]);
        m_sphere[std::size_t(i)]->setValue(isSphere ? existing->centre[std::size_t(i)]
                                                    : (bounds[std::size_t(i * 2)]
                                                       + bounds[std::size_t(i * 2 + 1)]) * 0.5);
    }
    m_sphere[3]->setValue(isSphere ? existing->radius : sel::startingSphereRadius(bounds));
    // The buttons stay clickable: this block stays open while the user picks a particle or
    // an object, so what is selected is asked when one is pressed, and a click with nothing
    // selected says what is missing.
    m_aroundParticle->setToolTip(u"Centre the sphere on the particle picked in the view."_s);
    m_aroundObject->setToolTip(u"Centre the sphere on the SubFind group or subhalo selected in "
                               u"a catalogue window of this snapshot, with its radius."_s);
    showShape();
    setStatus(QString());
    fitControls();
}

void RegionFilterEditor::centreOn(
        const std::function<std::optional<sel::RegionCentre>()> &source)
{
    const auto centre = source ? source() : std::nullopt;
    if (!centre) {
        const bool object = &source == &m_centres.object;
        setStatus(object && m_centres.objectWhy ? m_centres.objectWhy()
                                                : u"Pick a particle in the view first."_s,
                  /*error=*/true);
        return;
    }
    setStatus(QString());
    // The position is in the columns the catalogue calls x, y, z: the region's axes are
    // those, whatever they were set to.
    if (centre->fields.size() == 3) {
        for (int i = 0; i < 3; ++i) {
            const int at = m_axes[i]->findText(centre->fields[i]);
            if (at >= 0)
                m_axes[i]->setCurrentIndex(at);
        }
    }
    for (int i = 0; i < 3; ++i)
        m_sphere[std::size_t(i)]->setValue(centre->position[std::size_t(i)]);
    m_sphere[3]->setValue(sel::radiusAround(*centre, m_sphere[3]->value()));
    fitControls();   // a larger number than the boxes were sized for
}

void RegionFilterEditor::accept()
{
    // Kept open on a clash, so the name can be changed in place.
    if (sel::isTakenName(m_name->text(), m_taken ? m_taken() : QStringList())) {
        setStatus(u"Another 3-D region is already called “%1”. Choose another name."_s
                          .arg(m_name->text().trimmed()),
                  /*error=*/true);
        m_name->setFocus();
        m_name->selectAll();
        return;
    }
    BackendTabularFilter result;
    result.shape = m_shape->currentData().toString();
    result.name = m_name->text().trimmed();
    result.op = m_operation->currentData().toString();
    for (const auto &axis : m_axes)
        result.fields.append(axis->currentText());
    if (result.shape == u"box"_s) {
        for (int i = 0; i < 3; ++i) {
            result.minimum[std::size_t(i)] = m_box[std::size_t(i * 2)]->value();
            result.maximum[std::size_t(i)] = m_box[std::size_t(i * 2 + 1)]->value();
        }
        const int empty = sel::firstEmptyBoxAxis(result.minimum, result.maximum);
        if (empty >= 0) {
            setStatus(u"The %1 minimum must be below its maximum."_s.arg(
                              QLatin1Char("XYZ"[empty])),
                      /*error=*/true);
            return;
        }
    } else {
        for (int i = 0; i < 3; ++i)
            result.centre[std::size_t(i)] = m_sphere[std::size_t(i)]->value();
        result.radius = m_sphere[3]->value();
    }
    setStatus(QString());
    emit applied(result);
}

// ── The same fields in a modal box ───────────────────────────────────────────

std::optional<BackendTabularFilter> runFieldFilterDialog(QWidget *parent, const QStringList &fields,
                                                         const BackendTabularFilter *existing)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(existing ? u"Edit Filter"_s : u"Add Filter"_s);
    dialog.setModal(true);
    dialog.setMinimumWidth(340);
    auto *layout = new QVBoxLayout(&dialog);
    auto *editor = new FieldFilterEditor(&dialog);
    layout->addWidget(editor);
    editor->begin(fields, existing);
    std::optional<BackendTabularFilter> result;
    QObject::connect(editor, &FieldFilterEditor::applied, &dialog,
                     [&](const BackendTabularFilter &filter) {
                         result = filter;
                         dialog.accept();
                     });
    QObject::connect(editor, &FieldFilterEditor::cancelled, &dialog, &QDialog::reject);
    dialog.exec();
    return result;
}
