// ParticleSmoothBlock.cpp — see ParticleSmoothBlock.h.

#include "ParticleSmoothBlock.h"

#include "ToolProgressSheet.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;
namespace sm = visivo::smooth;

namespace {

QString lengthNote(const QString &unit)
{
    const QString suffix = sm::lengthSuffix(unit);
    return suffix.isEmpty() ? u"Lengths are in the table's own units."_s
                            : u"Lengths are in %1, the table's unit. The image's axes are "
                              u"written in physical kpc."_s.arg(suffix);
}

/// The unit is stated once, in a line above the lengths (lengthNote()), not after every
/// number: a box that shows its number and a unit needs more width than the Inspector's
/// column spares.
void applyLengthUnit(QDoubleSpinBox *box, const QString &unit)
{
    box->setToolTip(unit.isEmpty()
                            ? u"In the table's own units."_s
                            : u"In the table's units, %1. The image's axes are written in "
                              u"physical kpc."_s.arg(unit));
}

/// A length in the table's units: the range is wide (a snapshot's kpc/h, a
/// box in Mpc), so the step follows the number being edited.
QDoubleSpinBox *lengthSpin(const QString &unit, QWidget *parent)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(-1.0e15, 1.0e15);
    box->setDecimals(6);
    box->setStepType(QAbstractSpinBox::AdaptiveDecimalStepType);
    box->setKeyboardTracking(false);
    applyLengthUnit(box, unit);
    return box;
}

/// A short, stable number for a window size taken from the view.
double roundedSize(double v)
{
    if (!(v > 0.0) || !std::isfinite(v))
        return 1.0;
    const double scale = std::pow(10.0, std::floor(std::log10(v)) - 3.0);
    return std::round(v / scale) * scale;
}

}   // namespace

ParticleSmoothBlock::ParticleSmoothBlock(Source source, QWidget *parent)
    : ToolParamBlock(parent), m_source(std::move(source))
{
    // One row per number, not x, y, z side by side: the Inspector is 320 px wide, and three
    // boxes that show a position and its unit do not fit in it.
    const QString unit = m_source.lengthUnit;
    static const char *const axisNames[3] = { "x", "y", "z" };

    addNote(u"A value on its own particle has no physical meaning. This interpolates the "
            u"quantity with the SPH kernel and each particle's smoothing length, on a plane "
            u"or on a uniform grid, and writes a FITS image or cube in physical kpc that "
            u"opens in the image or the cube window, ready for a figure. The work is done "
            u"where the particles are; only the product comes back. A velocity field grids "
            u"vx, vy and vz the same way and opens in the velocity viewer, for streamlines "
            u"and arrows."_s);

    addSection(u"Product"_s);
    m_field = new QComboBox(this);
    m_field->addItems(m_source.fields);
    m_field->setToolTip(u"Any numeric column of the particles, derived ones (temperature, "
                        u"entropy) included."_s);
    {
        const QStringList preference{ m_source.preferredField, u"temperature"_s, u"rho"_s,
                                      u"density"_s };
        for (const QString &name : preference) {
            const int at = name.isEmpty() ? -1 : m_field->findText(name);
            if (at >= 0) {
                m_field->setCurrentIndex(at);
                break;
            }
        }
    }
    addRow(u"Quantity"_s, m_field);

    m_product = new QComboBox(this);
    m_product->addItem(u"Slice (an image)"_s, int(sm::Kind::Slice));
    m_product->addItem(u"Cube (a volume)"_s, int(sm::Kind::Cube));
    // The particles' velocity on a grid, for the velocity viewer's streamlines
    // and arrows (issue #34): offered when the table has vx, vy, vz.
    if (sm::hasVelocityColumns(m_source.fields))
        m_product->addItem(u"Velocity field (vectors)"_s,
                           int(sm::Kind::Velocity));
    m_product->setToolTip(u"Slice: an image on a plane. Cube: a volume over a box. Velocity "
                          u"field: vectors on a grid, for streamlines and arrows."_s);
    addRow(u"Make"_s, m_product);

    // ── A slice ──────────────────────────────────────────────────────────
    addSection(u"Where"_s);
    m_unitNote = addNote(lengthNote(unit));
    m_plane = new QComboBox(this);
    m_plane->addItem(u"Normal to z (image x, y)"_s, int(sm::PlaneMode::AxisZ));
    m_plane->addItem(u"Normal to x (image y, z)"_s, int(sm::PlaneMode::AxisX));
    m_plane->addItem(u"Normal to y (image z, x)"_s, int(sm::PlaneMode::AxisY));
    m_plane->addItem(u"The camera's plane"_s,
                     int(sm::PlaneMode::Camera));
    m_plane->setToolTip(u"An axis-aligned plane goes through the centre below. The camera's "
                        u"plane faces the view as it is now, with its up direction."_s);
    addRow(u"Plane"_s, m_plane);
    m_sliceRows << m_plane;
    m_readCamera = new QPushButton(u"Read the camera again"_s, this);
    m_readCamera->setToolTip(u"Take the view's focal point, direction and size as they are now."_s);
    addRow({}, m_readCamera);

    for (int i = 0; i < 3; ++i) {
        m_centre[i] = lengthSpin(unit, this);
        addRow(u"Centre %1"_s.arg(QLatin1StringView(axisNames[i])), m_centre[i]);
        m_sliceRows << m_centre[i];
    }

    m_centreFrom = new QComboBox(this);
    m_centreFrom->addItems({ u"Set the centre from…"_s, u"Centre of the rows drawn"_s,
                             u"Centre of the selected region"_s, u"The selected particle"_s,
                             u"The camera's focal point"_s,
                             u"The selected SubFind target"_s });
    addRow({}, m_centreFrom);
    m_sliceRows << m_centreFrom;

    m_width = lengthSpin(unit, this);
    m_width->setRange(1.0e-12, 1.0e15);
    m_width->setValue(1.0);
    addRow(u"Window width"_s, m_width);
    m_sliceRows << m_width;
    m_height = lengthSpin(unit, this);
    m_height->setRange(1.0e-12, 1.0e15);
    m_height->setValue(1.0);
    addRow(u"Window height"_s, m_height);
    m_sliceRows << m_height;

    m_pixels = new QSpinBox(this);
    m_pixels->setRange(16, 16384);
    m_pixels->setValue(1024);
    m_pixels->setSuffix(u" pixels"_s);
    m_pixels->setToolTip(u"Square pixels: the height follows the window's shape."_s);
    addRow(u"Image width"_s, m_pixels);
    m_sliceRows << m_pixels;

    // ── A cube ───────────────────────────────────────────────────────────
    for (int i = 0; i < 3; ++i) {
        m_lo[i] = lengthSpin(unit, this);
        addRow(u"Box %1, lower"_s.arg(QLatin1StringView(axisNames[i])), m_lo[i]);
        m_cubeRows << m_lo[i];
    }
    for (int i = 0; i < 3; ++i) {
        m_hi[i] = lengthSpin(unit, this);
        addRow(u"Box %1, upper"_s.arg(QLatin1StringView(axisNames[i])), m_hi[i]);
        m_cubeRows << m_hi[i];
    }
    m_boxFrom = new QComboBox(this);
    m_boxFrom->addItems({ u"Set the box from…"_s, u"The rows drawn"_s,
                          u"The selected region"_s,
                          u"Around the SubFind target"_s });
    m_boxFrom->setToolTip(u"The rows drawn: the box around the particles loaded in this "
                          u"window, a sample when the table is large. Around the SubFind "
                          u"target: the box as it is now, moved to be centred on the group or "
                          u"subhalo selected in a catalogue window of this session."_s);
    addRow({}, m_boxFrom);
    m_cubeRows << m_boxFrom;
    m_resolution = new QSpinBox(this);
    m_resolution->setRange(8, 8192);
    m_resolution->setValue(128);
    m_resolution->setSuffix(u" voxels"_s);
    m_resolution->setToolTip(u"Voxels along the longest side; the other sides keep the voxels "
                             u"near-cubic."_s);
    addRow(u"Longest side"_s, m_resolution);
    m_cubeRows << m_resolution;

    // ── A velocity field ─────────────────────────────────────────────────
    m_reference = new QComboBox(this);
    m_reference->addItem(u"As stored in the snapshot"_s, false);
    m_reference->addItem(u"Relative to the box's mean"_s, true);
    m_reference->setToolTip(u"The mean velocity of the particles inside the box (mass-weighted) "
                            u"is subtracted from every particle: a halo's own motion shows, "
                            u"not its drift through the box. The value is written in the "
                            u"file's VELREF card."_s);
    addRow(u"Velocity"_s, m_reference);
    m_velocityRows << m_reference;

    // ── Both ─────────────────────────────────────────────────────────────
    addSection(u"Kernel"_s);
    m_kernel = new QComboBox(this);
    for (const visivo::smooth::SphKernel &k : visivo::smooth::kSphKernels)
        m_kernel->addItem(QString::fromLatin1(k.label), QString::fromLatin1(k.id));
    m_kernel->setToolTip(u"The kernels of the projected maps, here sampled in space."_s);
    addRow(u"Kernel"_s, m_kernel);

    m_kernelScale = new QDoubleSpinBox(this);
    m_kernelScale->setRange(0.05, 100.0);
    m_kernelScale->setDecimals(2);
    m_kernelScale->setSingleStep(0.1);
    m_kernelScale->setValue(1.0);
    m_kernelScale->setToolTip(u"The kernel reaches the smoothing length times this."_s);
    addRow(u"Kernel scale"_s, m_kernelScale);

    m_weighting = new QComboBox(this);
    m_weighting->addItem(u"Volume (SPH)"_s, int(sm::Weighting::Volume));
    m_weighting->addItem(u"Mass-weighted"_s, int(sm::Weighting::Mass));
    m_weighting->setToolTip(u"Volume: the sum of V·A·W over particles (a density is the sum "
                            u"of m·W). Mass: m·A·W over m·W, always normalised."_s);
    addRow(u"Weighting"_s, m_weighting);

    m_normalise = new QCheckBox(u"Divide by the kernel sum (Shepard)"_s, this);
    m_normalise->setChecked(true);
    m_normalise->setToolTip(sm::normaliseTip(false));
    addRow({}, m_normalise);

    m_period = new QComboBox(this);
    m_period->addItem(u"The dataset's box"_s, int(sm::PeriodMode::Dataset));
    m_period->addItem(u"None: no wrapping"_s, int(sm::PeriodMode::None));
    m_period->addItem(u"A length…"_s, int(sm::PeriodMode::Length));
    m_period->setToolTip(u"A periodic snapshot wraps: kernels crossing a face of the box "
                         u"also fill the opposite side. The dataset's box is used when the "
                         u"file states one."_s);
    addRow(u"Periodic box"_s, m_period);
    m_periodLength = lengthSpin(unit, this);
    m_periodLength->setRange(1.0e-12, 1.0e15);
    m_periodLength->setValue(1.0);
    addRow(u"Period length"_s, m_periodLength);
    setRowVisible(m_periodLength, false);

    m_millions = new QSpinBox(this);
    m_millions->setRange(1, sm::kMaxMillionVoxels);
    m_millions->setValue(sm::kDefaultMillionVoxels);
    m_millions->setSuffix(u" Mi"_s);
    m_millions->setToolTip(u"The most the grid may hold, in millions of values (Mi); each value is 4 "
                            u"bytes. The limit the grid is checked against."_s);
    addRow(u"Limit"_s, m_millions);

    m_note = addNote(QString());
    m_note->setTextFormat(Qt::RichText);

    m_planLabel = addNote(u"Grid: —"_s);
    m_planLabel->setTextFormat(Qt::RichText);

    m_runButton = addButton(u"Make"_s, /*primary=*/true);


    // Defaults from the scene: the box around the rows drawn, and a window as
    // wide as its widest side.
    if (m_source.sceneBounds) {
        const std::optional<sm::Bounds> b = m_source.sceneBounds();
        if (b && sm::usableBounds(*b)) {
            const sm::Vec3 c = sm::boundsCentre(*b);
            for (int i = 0; i < 3; ++i) {
                m_centre[i]->setValue(c[std::size_t(i)]);
                m_lo[i]->setValue((*b)[std::size_t(i)]);
                m_hi[i]->setValue((*b)[std::size_t(3 + i)]);
            }
            const double wide = std::max((*b)[3] - (*b)[0], (*b)[4] - (*b)[1]);
            m_width->setValue(wide);
            m_height->setValue(wide);
        }
    }

    connect(m_runButton, &QPushButton::clicked, this, &ParticleSmoothBlock::run);
    connect(m_readCamera, &QPushButton::clicked, this, [this]() { readCamera(false); });
    m_lastKind = kind();
    connect(m_product, &QComboBox::currentIndexChanged, this, [this]() {
        // A slice or cube and a velocity field each keep their own weighting:
        // the velocity's mass weighting must not stay on the next density slice.
        const sm::Kind now = kind();
        const bool toVelocity = now == sm::Kind::Velocity && m_lastKind != sm::Kind::Velocity;
        const bool fromVelocity = now != sm::Kind::Velocity && m_lastKind == sm::Kind::Velocity;
        m_lastKind = now;
        if (toVelocity) {
            m_scalarWeighting = m_weighting->currentData().toInt();
            m_scalarNormalise = m_normalise->isChecked();
            // A velocity is the mass-weighted mean (the usual weighting of one) when
            // the table has masses; the user may still choose the volume's.
            int weighting = m_velocityWeighting;
            if (weighting < 0)
                weighting = m_source.fields.contains(u"mass"_s) ? int(sm::Weighting::Mass)
                                                                 : m_scalarWeighting;
            m_weighting->setCurrentIndex(m_weighting->findData(weighting));
        } else if (fromVelocity) {
            m_velocityWeighting = m_weighting->currentData().toInt();
            m_weighting->setCurrentIndex(m_weighting->findData(m_scalarWeighting));
        }
        updateRows();
        // After updateRows, which ticks it for a velocity: the slice's own choice
        // (a mass-weighted slice is always normalised, and the box says so).
        if (fromVelocity && m_normalise->isEnabled())
            m_normalise->setChecked(m_scalarNormalise);
        schedulePlan();
    });
    connect(m_plane, &QComboBox::currentIndexChanged, this, [this]() {
        // A read still on its way is for the plane that was chosen before: it
        // must neither keep its direction nor write the centre and window.
        m_cameraTicket.invalidate();
        m_inputTicket.invalidate();
        if (m_plane->currentData().toInt() == int(sm::PlaneMode::Camera)) {
            // The earlier read is for a view that may have turned: no plane
            // until the new one arrives.
            m_camera.reset();
            readCamera(false);
        }
        updateRows();
        schedulePlan();
    });
    connect(m_weighting, &QComboBox::currentIndexChanged, this, [this]() {
        // The mass-weighted mean is a ratio: always normalised.
        const bool mass = m_weighting->currentData().toInt() == int(sm::Weighting::Mass);
        if (mass || kind() == sm::Kind::Velocity)
            m_normalise->setChecked(true);
        m_normalise->setEnabled(!mass && kind() != sm::Kind::Velocity);
        m_normalise->setToolTip(sm::normaliseTip(mass));
        schedulePlan();
    });
    connect(m_normalise, &QCheckBox::toggled, this, &ParticleSmoothBlock::schedulePlan);
    connect(m_period, &QComboBox::currentIndexChanged, this, [this]() {
        setRowVisible(m_periodLength,
                      m_period->currentData().toInt() == int(sm::PeriodMode::Length));
        schedulePlan();
    });
    connect(m_centreFrom, &QComboBox::activated, this, &ParticleSmoothBlock::fillCentre);
    connect(m_boxFrom, &QComboBox::activated, this, &ParticleSmoothBlock::fillBox);
    for (QComboBox *box : { m_field.data(), m_kernel.data() })
        connect(box, &QComboBox::currentIndexChanged, this, &ParticleSmoothBlock::schedulePlan);
    for (QDoubleSpinBox *box : { m_width.data(), m_height.data(), m_kernelScale.data(),
                                 m_periodLength.data() })
        connect(box, &QDoubleSpinBox::valueChanged, this, &ParticleSmoothBlock::schedulePlan);
    // A camera reply still on its way would overwrite what is typed here now.
    for (QDoubleSpinBox *box : { m_width.data(), m_height.data() })
        connect(box, &QDoubleSpinBox::valueChanged, this, [this]() { m_inputTicket.invalidate(); });
    for (int i = 0; i < 3; ++i) {
        for (QDoubleSpinBox *box : { m_centre[i].data(), m_lo[i].data(), m_hi[i].data() })
            connect(box, &QDoubleSpinBox::valueChanged, this, &ParticleSmoothBlock::schedulePlan);
        connect(m_centre[i], &QDoubleSpinBox::valueChanged, this,
                [this]() { m_inputTicket.invalidate(); });
    }
    for (QSpinBox *box : { m_pixels.data(), m_resolution.data(), m_millions.data() })
        connect(box, &QSpinBox::valueChanged, this, &ParticleSmoothBlock::schedulePlan);
    // With keyboard tracking off a number being typed changes nothing until it
    // is committed, so a run waiting for the grid would go on with the old one:
    // the first keystroke ends the wait.
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>()) {
        if (QLineEdit *edit = box->findChild<QLineEdit *>())
            connect(edit, &QLineEdit::textEdited, this, [this]() {
                if (m_gate.pending()) {
                    m_gate.edited();
                    setStatus(u"Cancelled: the form was edited — click Make when it is ready."_s);
                }
            });
    }
    // Enter in a number makes the product, as the dialog's default button did.
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>())
        clickOnEnter(box, m_runButton);
    connect(&m_planWatcher, &QFutureWatcher<sm::Plan>::finished, this,
            &ParticleSmoothBlock::onPlanFinished);
    connect(&m_runWatcher, &QFutureWatcher<sm::Result>::finished, this,
            &ParticleSmoothBlock::onRunFinished);

    // Typing a number changes the form several times a second: ask the
    // backend once the form has been still for a moment.
    m_planTimer.setSingleShot(true);
    m_planTimer.setInterval(300);
    connect(&m_planTimer, &QTimer::timeout, this, &ParticleSmoothBlock::refreshPlan);

    // Tools, Velocity Field switches the tool on with the velocity product.
    if (m_source.startWithVelocity) {
        const int at = m_product->findData(int(sm::Kind::Velocity));
        if (at >= 0)
            m_product->setCurrentIndex(at);   // the slot above does the rest
    }
    showSelectionNote();
    updateRows();
    refreshPlan();
}

ParticleSmoothBlock::~ParticleSmoothBlock()
{
    // A run nobody will collect: the worker sends the DELETE as it sees this.
    if (m_control)
        m_control->requestAbort();
    visivo::closeToolProgressSheet(m_progressSheet);
}

void ParticleSmoothBlock::shutDown()
{
    if (m_shutDown)
        return;
    m_shutDown = true;
    m_planTimer.stop();
    if (m_control)
        m_control->requestAbort();
    visivo::closeToolProgressSheet(m_progressSheet);
    // A Make click queued by Enter must not start a task of a block that is going.
    m_runButton->setEnabled(false);
    // Nobody is told of a product this block was asked for and will not wait for.
    QObject::disconnect(this, nullptr, nullptr, nullptr);
    m_planWatcher.disconnect(this);
    m_runWatcher.disconnect(this);
    hide();
    deleteLater();
}

void ParticleSmoothBlock::closeEvent(QCloseEvent *event)
{
    ToolParamBlock::closeEvent(event);
    // In the Inspector the block is only hidden, never closed.
    if (isWindow())
        emit windowClosed();
}

void ParticleSmoothBlock::showEvent(QShowEvent *event)
{
    ToolParamBlock::showEvent(event);
    syncColumns();
}

QWidget *ParticleSmoothBlock::dialogParent() const
{
    return m_source.dialogParent ? m_source.dialogParent.data() : window();
}

void ParticleSmoothBlock::syncColumns()
{
    if (!m_source.columns)
        return;
    const std::optional<Source::Columns> now = m_source.columns();
    if (!now)
        return;
    const bool fieldsChanged = now->fields != m_source.fields;
    const bool unitChanged = now->lengthUnit != m_source.lengthUnit;
    const bool positionsChanged = now->positionFields != m_source.positionFields;
    const bool datasetChanged =
            now->datasetId != m_source.datasetId || now->sessionId != m_source.sessionId;
    if (!fieldsChanged && !unitChanged && !positionsChanged && !datasetChanged)
        return;
    m_source.datasetId = now->datasetId;
    m_source.sessionId = now->sessionId;
    m_source.fields = now->fields;
    m_source.positionFields = now->positionFields;
    m_source.lengthUnit = now->lengthUnit;
    if (fieldsChanged) {
        // The quantity chosen stays when the table still has it.
        const QString chosen = m_field->currentText();
        const QSignalBlocker blocker(m_field.data());
        m_field->clear();
        m_field->addItems(m_source.fields);
        const int at = m_field->findText(chosen);
        m_field->setCurrentIndex(at >= 0 ? at : 0);
    }
    if (unitChanged) {
        const auto lengths = findChildren<QDoubleSpinBox *>();
        for (QDoubleSpinBox *box : lengths)
            if (box != m_kernelScale)
                applyLengthUnit(box, m_source.lengthUnit);
        m_unitNote->setText(lengthNote(m_source.lengthUnit));
        fitControls();
    }
    // The grid on screen was checked for the other columns.
    schedulePlan();
}

sm::Kind ParticleSmoothBlock::kind() const
{
    return static_cast<sm::Kind>(m_product->currentData().toInt());
}

void ParticleSmoothBlock::updateRows()
{
    const sm::Kind what = kind();
    const bool slice = what == sm::Kind::Slice;
    const bool velocity = what == sm::Kind::Velocity;
    for (QWidget *w : std::as_const(m_sliceRows))
        setRowVisible(w, slice);
    for (QWidget *w : std::as_const(m_cubeRows))
        setRowVisible(w, !slice);
    for (QWidget *w : std::as_const(m_velocityRows))
        setRowVisible(w, velocity);
    // A velocity field is of vx, vy, vz: there is no quantity to choose, and it
    // is always the ratio of two sums.
    setRowVisible(m_field, !velocity);
    if (velocity)
        m_normalise->setChecked(true);
    m_normalise->setEnabled(velocity ? false
                                     : m_weighting->currentData().toInt()
                                             != int(sm::Weighting::Mass));
    setRowVisible(m_readCamera,
                  slice && m_plane->currentData().toInt() == int(sm::PlaneMode::Camera));
    m_runButton->setText(slice ? u"Make slice"_s : velocity ? u"Make velocity field"_s
                                                              : u"Make cube"_s);
}

QString ParticleSmoothBlock::toolTitle() const
{
    return kind() == sm::Kind::Velocity ? u"Velocity Field"_s : u"Smoothed Slice / Cube"_s;
}

void ParticleSmoothBlock::showSelectionNote()
{
    const bool spatial = std::any_of(m_source.filters.begin(), m_source.filters.end(),
                                     [](const BackendTabularFilter &f) { return f.isSpatial(); });
    m_note->setText(spatial
                            ? u"<i>A region selected in the window removes the particles "
                              u"outside it, including those whose kernels reach in: take a "
                              u"margin around the area you want.</i>"_s
                            : QString());
    m_note->setVisible(spatial);
}

void ParticleSmoothBlock::setFilters(const std::vector<BackendTabularFilter> &filters)
{
    m_source.filters = filters;
    showSelectionNote();
    schedulePlan();
}

std::optional<sm::Request> ParticleSmoothBlock::request() const
{
    if (m_field->count() == 0)
        return std::nullopt;
    sm::Request req;
    req.kind = kind();
    req.field = m_field->currentText();
    req.positionFields = m_source.positionFields;
    req.kernel = m_kernel->currentData().toString();
    req.kernelScale = m_kernelScale->value();
    req.weighting = static_cast<sm::Weighting>(m_weighting->currentData().toInt());
    req.normalise = m_normalise->isChecked();
    req.periodMode = static_cast<sm::PeriodMode>(m_period->currentData().toInt());
    req.period = m_periodLength->value();
    req.millionVoxels = m_millions->value();
    req.planeMode = static_cast<sm::PlaneMode>(m_plane->currentData().toInt());
    for (int i = 0; i < 3; ++i) {
        req.centre[std::size_t(i)] = m_centre[i]->value();
        req.lo[std::size_t(i)] = m_lo[i]->value();
        req.hi[std::size_t(i)] = m_hi[i]->value();
    }
    if (req.kind == sm::Kind::Slice && req.planeMode == sm::PlaneMode::Camera) {
        // Until the camera has been read there is no plane to ask for (a cube has none).
        if (!m_camera)
            return std::nullopt;
        req.normal = m_camera->normal;
        req.up = m_camera->up;
    }
    req.width = m_width->value();
    req.height = m_height->value();
    req.pixels = m_pixels->value();
    req.resolution = m_resolution->value();
    req.subtractBulk = m_reference->currentData().toBool();
    return req;
}

void ParticleSmoothBlock::schedulePlan()
{
    // The grid on screen is for another form now, and so is what the status
    // line says about the last run or read. Make stays clickable: a click
    // during the check waits for it (see run()), it is never dropped.
    m_planOk = false;
    if (!m_keepRunPending)
        m_gate.edited();
    setStatus(QString());
    m_planTimer.start();
}

void ParticleSmoothBlock::refreshPlan()
{
    if (m_planWatcher.isRunning()) {
        m_planDirty = true;
        return;
    }
    m_planDirty = false;
    syncColumns();
    const std::optional<sm::Request> req = request();
    if (!req) {
        m_planLabel->setText(u"<b>Grid:</b> read the camera first."_s);
        if (m_gate.pending()) {
            m_gate.cancel();
            setStatus(u"Read the camera first: the plane needs its direction."_s);
        }
        return;
    }
    m_planWatcher.setFuture(QtConcurrent::run([source = m_source, req = *req]() {
        BackendClient client(source.backendUrl, source.backendToken);
        client.setSessionId(source.sessionId);
        return client.particleSmoothPlan(req, source.datasetId, source.filters);
    }));
}

void ParticleSmoothBlock::onPlanFinished()
{
    if (m_planDirty) {
        refreshPlan();
        return;
    }
    // A plan asked for while the form was still being edited is not this form's.
    if (m_planTimer.isActive())
        return;
    const sm::Plan plan = m_planWatcher.result();
    m_planLabel->setText(sm::planSummary(kind(), plan));
    m_planOk = plan.valid && plan.fits;
    switch (m_gate.planArrived(m_planOk)) {
    case sm::RunGate::AfterPlan::Run:
        continueRun();
        break;
    case sm::RunGate::AfterPlan::Refused:
        setStatus(sm::refusedGridStatus(plan));
        break;
    case sm::RunGate::AfterPlan::Wait:
    case sm::RunGate::AfterPlan::NotWaiting:
        break;
    }
}

void ParticleSmoothBlock::setStatus(const QString &text)
{
    ToolParamBlock::setStatus(sm::breakableAfterSeparators(text));
}

void ParticleSmoothBlock::readCamera(bool centreOnly)
{
    if (!m_source.camera) {
        setStatus(u"This window has no camera to read."_s);
        return;
    }
    const QPointer<ParticleSmoothBlock> self(this);
    // The view answers later (a remote one, after a round trip). Two things
    // may have changed by then: the plane mode or a newer full read (the
    // plane's direction is then for another form), and the centre or window
    // typed meanwhile, or a newer read of either kind (the numbers must not
    // be overwritten). Only the second keeps the direction of a full read.
    const unsigned planeTicket = centreOnly ? 0u : m_cameraTicket.begin();
    const unsigned inputTicket = m_inputTicket.begin();
    // A read asked while a run waits for the grid ends that wait: the form is
    // about to change, and a grid that comes first would be for the old one.
    bool cancelledRun = false;
    const unsigned ask = m_gate.readRequested(cancelledRun);
    if (cancelledRun)
        setStatus(u"Cancelled: the camera is being read again — click Make when it is done."_s);
    m_source.camera([self, centreOnly, planeTicket, inputTicket, ask](const QJsonObject &camera,
                                                                     const QString &error) {
        if (!self)
            return;
        const std::optional<sm::CameraPlane> plane = sm::cameraPlane(camera);
        const sm::RunGate::Reply outcome = self->m_gate.readReplied(ask, plane.has_value());
        // Writing the form below re-plans it; a run that was waiting for this
        // very read must survive that.
        struct KeepRun
        {
            ParticleSmoothBlock *d;
            ~KeepRun() { d->m_keepRunPending = false; }
        } keepRun{ self.data() };
        self->m_keepRunPending = outcome == sm::RunGate::Reply::KeepsRun;
        const bool planeWanted = !centreOnly && self->m_cameraTicket.current(planeTicket);
        const bool inputsWanted = self->m_inputTicket.current(inputTicket);
        if (!planeWanted && !inputsWanted) {
            // Out of date, yet a run was waiting for it: the form is not what
            // the click meant any more.
            if (outcome != sm::RunGate::Reply::NotWaiting) {
                self->m_gate.cancel();
                self->setStatus(u"Cancelled: the form changed while the camera was read."_s);
            }
            return;
        }
        if (!plane) {
            if (planeWanted)
                self->m_camera.reset();
            self->schedulePlan();
            const QString why = error.isEmpty() ? u"The camera could not be read."_s
                                                : u"The camera could not be read: %1"_s.arg(error);
            if (inputsWanted || outcome == sm::RunGate::Reply::CancelsRun)
                self->setStatus(outcome == sm::RunGate::Reply::CancelsRun
                                        ? u"Cancelled: "_s + why : why);
            return;
        }
        if (planeWanted)
            self->m_camera = plane;
        if (inputsWanted) {
            for (int i = 0; i < 3; ++i)
                self->m_centre[i]->setValue(plane->centre[std::size_t(i)]);
            if (planeWanted) {
                self->m_width->setValue(roundedSize(plane->size));
                self->m_height->setValue(roundedSize(plane->size));
            }
        }
        self->schedulePlan();
        if (planeWanted) {
            self->setStatus(u"Camera read: the plane faces (%1, %2, %3)%4."_s
                                    .arg(plane->normal[0], 0, 'f', 3)
                                    .arg(plane->normal[1], 0, 'f', 3)
                                    .arg(plane->normal[2], 0, 'f', 3)
                                    .arg(inputsWanted ? QString()
                                                      : u"; the centre and window are as you set them"_s));
        } else {
            self->setStatus(u"Centre set to the camera's focal point."_s);
        }
    });
}

void ParticleSmoothBlock::fillCentre(int choice)
{
    const QSignalBlocker block(m_centreFrom.data());
    m_centreFrom->setCurrentIndex(0);
    std::optional<sm::Vec3> centre;
    switch (choice) {
    case 1:
        if (m_source.sceneBounds) {
            const auto b = m_source.sceneBounds();
            if (b && sm::usableBounds(*b))
                centre = sm::boundsCentre(*b);
        }
        if (!centre)
            setStatus(u"The window has no rows drawn to centre on."_s);
        break;
    case 2: {
        const auto b = sm::selectionBounds(m_source.filters);
        if (b)
            centre = sm::boundsCentre(*b);
        else
            setStatus(u"No region is selected in the window (a box or sphere filter)."_s);
        break;
    }
    case 3:
        if (m_source.pickedPoint)
            centre = m_source.pickedPoint();
        if (!centre)
            setStatus(u"Select a particle in the window first."_s);
        break;
    case 4:
        readCamera(true);
        return;
    case 5:
        if (m_source.subfindTarget)
            centre = m_source.subfindTarget();
        if (!centre)
            setStatus(u"Select a group or subhalo in a SubFind catalogue window of this "
                      u"session first."_s);
        break;
    default:
        return;
    }
    if (!centre)
        return;
    for (int i = 0; i < 3; ++i)
        m_centre[i]->setValue((*centre)[std::size_t(i)]);
    setStatus(QString());
}

void ParticleSmoothBlock::fillBox(int choice)
{
    const QSignalBlocker block(m_boxFrom.data());
    m_boxFrom->setCurrentIndex(0);
    std::optional<sm::Bounds> box;
    if (choice == 1 && m_source.sceneBounds)
        box = m_source.sceneBounds();
    else if (choice == 2)
        box = sm::selectionBounds(m_source.filters);
    else if (choice == 3) {
        // The size is the one in the form: the user sets it, this only moves it.
        const std::optional<sm::Vec3> target =
                m_source.subfindTarget ? m_source.subfindTarget() : std::nullopt;
        if (!target) {
            setStatus(u"Select a group or subhalo in a SubFind catalogue window of this "
                      u"session first."_s);
            return;
        }
        sm::Bounds current{};
        for (int i = 0; i < 3; ++i) {
            current[std::size_t(i)] = m_lo[i]->value();
            current[std::size_t(3 + i)] = m_hi[i]->value();
        }
        box = sm::boxAround(*target, current);
        if (!box) {
            setStatus(u"The box has no size to keep: set its corners first."_s);
            return;
        }
    }
    if (!box || !sm::usableBounds(*box)) {
        setStatus(choice == 2 ? u"No region is selected in the window (a box or sphere filter)."_s
                              : u"The window has no rows drawn to take a box from."_s);
        return;
    }
    for (int i = 0; i < 3; ++i) {
        m_lo[i]->setValue((*box)[std::size_t(i)]);
        m_hi[i]->setValue((*box)[std::size_t(3 + i)]);
    }
    setStatus(QString());
}

void ParticleSmoothBlock::setBusy(bool busy)
{
    m_running = busy;
    m_runButton->setEnabled(!busy);
    setCursor(busy ? Qt::BusyCursor : Qt::ArrowCursor);
}

void ParticleSmoothBlock::run()
{
    if (m_shutDown)
        return;
    // A number still being typed counts as typed: settle it first, so the
    // click that took the focus away from it is not lost to the re-check this
    // starts.
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>())
        box->interpretText();
    syncColumns();
    const std::optional<sm::Request> req = request();
    switch (sm::runStepOnClick(m_running, req.has_value(), m_planOk, m_gate.camerasReading())) {
    case sm::RunStep::Ignore:
        return;
    case sm::RunStep::Explain:
        setStatus(u"Read the camera first: the plane needs its direction."_s);
        return;
    case sm::RunStep::WaitForPlan:
        m_planTimer.stop();
        m_gate.arm();
        setStatus(u"Checking the grid…"_s);
        refreshPlan();
        return;
    case sm::RunStep::Run:
        break;
    }
    startRun(*req);
}

void ParticleSmoothBlock::continueRun()
{
    if (m_shutDown)
        return;
    // The gate let it through: no edit since the click, the grid is this form's.
    const std::optional<sm::Request> req = request();
    if (m_running || !req)
        return;
    startRun(*req);
}

void ParticleSmoothBlock::startRun(const sm::Request &req)
{
    if (m_shutDown)
        return;
    setBusy(true);
    setStatus(QString());
    m_control = std::make_shared<visivo::BackendTaskControl>();
    const sm::Kind what = m_runKind = req.kind;
    // Not modal: the window underneath stays usable, and Quit stops the task.
    // The sheet and a failure box belong to the particle window, not to this block: it is
    // a small widget in the Inspector, and may be parked while another tool shows.
    m_progressSheet = visivo::showTaskProgressSheet(
            dialogParent(),
            what == sm::Kind::Slice      ? u"Smoothing the slice"_s
                    : what == sm::Kind::Velocity ? u"Gridding the velocity field"_s
                                                 : u"Smoothing the cube"_s,
            m_control);
    m_runWatcher.setFuture(QtConcurrent::run([source = m_source, req, control = m_control]() {
        BackendClient client(source.backendUrl, source.backendToken);
        client.setSessionId(source.sessionId);
        return client.particleSmoothFollowingTask(req, source.datasetId, source.filters,
                                                  control.get());
    }));
}

void ParticleSmoothBlock::onRunFinished()
{
    const sm::Result result = m_runWatcher.result();
    // Read before the sheet closes: closing it emits canceled(), which would
    // mark a run that finished normally as stopped.
    const bool stopped = result.cancelled || (m_control && m_control->aborted());
    m_control.reset();
    setBusy(false);
    if (stopped) {
        visivo::closeToolProgressSheet(m_progressSheet);
        setStatus(u"Cancelled."_s);
        return;
    }
    if (!result.valid) {
        // The sheet goes before the reason is shown, and the reason is put in
        // front of it (a task that fails at once used to leave the sheet up,
        // saying "cancelling", behind the box).
        setStatus(u"Failed."_s);
        const QString product = m_runKind == sm::Kind::Slice      ? u"smoothed slice"_s
                : m_runKind == sm::Kind::Velocity ? u"velocity field"_s
                                                  : u"smoothed cube"_s;
        visivo::showTaskFailure(dialogParent(), &m_progressSheet, toolTitle(),
                                u"The %1 could not be made."_s.arg(product), result.error);
        return;
    }
    visivo::closeToolProgressSheet(m_progressSheet);
    const QString empty = sm::emptyProductReason(m_runKind, result);
    if (!empty.isEmpty()) {
        setStatus(u"Nothing to show."_s);
        visivo::showTaskFailure(dialogParent(), nullptr, toolTitle(), u"Nothing to show."_s, empty);
        return;
    }
    setStatus(sm::resultSummary(m_runKind, result));
    if (m_runKind == sm::Kind::Velocity)
        emit velocityFieldReady(m_source.backendUrl, m_source.backendToken, result.path,
                                result.viewerBoxMpc);
    else
        emit productReady(m_source.backendUrl, m_source.backendToken, result.path);
}
