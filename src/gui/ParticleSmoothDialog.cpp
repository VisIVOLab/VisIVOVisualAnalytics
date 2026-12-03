// ParticleSmoothDialog.cpp — see ParticleSmoothDialog.h.

#include "ParticleSmoothDialog.h"

#include "ToolProgressSheet.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QLabel>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrent>

#include <algorithm>
#include <cmath>

using namespace Qt::Literals::StringLiterals;
namespace sm = visivo::smooth;

namespace {

/// A length in the table's units: the range is wide (a snapshot's kpc/h, a
/// box in Mpc), so the step follows the number being edited.
QDoubleSpinBox *lengthSpin(const QString &unit, QWidget *parent)
{
    auto *box = new QDoubleSpinBox(parent);
    box->setRange(-1.0e15, 1.0e15);
    box->setDecimals(6);
    box->setStepType(QAbstractSpinBox::AdaptiveDecimalStepType);
    box->setKeyboardTracking(false);
    const QString suffix = sm::lengthSuffix(unit);
    if (!suffix.isEmpty())
        box->setSuffix(u" "_s + suffix);
    // Wide enough for the longest number and the whole suffix: a clipped box
    // shows a different unit before and after it is edited.
    box->setMinimumWidth(box->fontMetrics().horizontalAdvance(u"-999999.999999 "_s + suffix) + 28);
    box->setToolTip(unit.isEmpty()
                            ? u"In the table's own units."_s
                            : u"In the table's units, %1. The image's axes are written in "
                              u"physical kpc."_s.arg(unit));
    return box;
}

/// Three boxes in a row, for a position.
QWidget *tripleRow(const QString &unit, QWidget *parent, QPointer<QDoubleSpinBox> out[3])
{
    auto *row = new QWidget(parent);
    auto *layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 0, 0, 0);
    static const char *const names[3] = { "x", "y", "z" };
    for (int i = 0; i < 3; ++i) {
        out[i] = lengthSpin(unit, row);
        layout->addWidget(new QLabel(QString::fromLatin1(names[i]), row));
        layout->addWidget(out[i], 1);
    }
    return row;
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

ParticleSmoothDialog::ParticleSmoothDialog(Source source, QWidget *parent)
    : QDialog(parent), m_source(std::move(source))
{
    setWindowTitle(u"Smoothed Slice / Cube"_s);
    setAttribute(Qt::WA_DeleteOnClose);
    // No fixed minimum width: an explicit one overrides the layout's own, and
    // the centre row (x, y, z with their units) then clips its last box.

    auto *layout = new QVBoxLayout(this);
    auto *intro = new QLabel(
            u"A value on its own particle has no physical meaning. This interpolates the "
            u"quantity with the SPH kernel and each particle's smoothing length, on a plane "
            u"or on a uniform grid, and writes a FITS image or cube in physical kpc that "
            u"opens in the image or the cube window, ready for a figure. The work is done "
            u"where the particles are; only the product comes back. A velocity field grids "
            u"vx, vy and vz the same way and opens in the velocity viewer, for streamlines "
            u"and arrows."_s,
            this);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    m_form = new QFormLayout();
    QFormLayout *form = m_form;
    const QString unit = m_source.lengthUnit;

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
    form->addRow(u"Quantity"_s, m_field);

    m_product = new QComboBox(this);
    m_product->addItem(u"Slice: an image on a plane"_s, int(sm::Kind::Slice));
    m_product->addItem(u"Cube: a volume over a box"_s, int(sm::Kind::Cube));
    // The particles' velocity on a grid, for the velocity viewer's streamlines
    // and arrows (issue #34): offered when the table has vx, vy, vz.
    if (sm::hasVelocityColumns(m_source.fields))
        m_product->addItem(u"Velocity field: vectors for streamlines and arrows"_s,
                           int(sm::Kind::Velocity));
    form->addRow(u"Make"_s, m_product);

    // ── A slice ──────────────────────────────────────────────────────────
    m_plane = new QComboBox(this);
    m_plane->addItem(u"Perpendicular to z (image x, y)"_s, int(sm::PlaneMode::AxisZ));
    m_plane->addItem(u"Perpendicular to x (image y, z)"_s, int(sm::PlaneMode::AxisX));
    m_plane->addItem(u"Perpendicular to y (image z, x)"_s, int(sm::PlaneMode::AxisY));
    m_plane->addItem(u"The camera's plane (through its focal point)"_s,
                     int(sm::PlaneMode::Camera));
    m_plane->setToolTip(u"An axis-aligned plane goes through the centre below. The camera's "
                        u"plane faces the view as it is now, with its up direction."_s);
    m_readCamera = new QPushButton(u"Read the camera again"_s, this);
    m_readCamera->setToolTip(u"Take the view's focal point, direction and size as they are now."_s);
    auto *planeRow = new QWidget(this);
    auto *planeLayout = new QHBoxLayout(planeRow);
    planeLayout->setContentsMargins(0, 0, 0, 0);
    planeLayout->addWidget(m_plane, 1);
    planeLayout->addWidget(m_readCamera);
    form->addRow(u"Plane"_s, planeRow);
    m_sliceRows << planeRow;

    QWidget *centreRow = tripleRow(unit, this, m_centre);
    form->addRow(u"Centre of the image"_s, centreRow);
    m_sliceRows << centreRow;

    m_centreFrom = new QComboBox(this);
    m_centreFrom->addItems({ u"Set the centre from…"_s, u"Centre of the rows drawn"_s,
                             u"Centre of the selected region"_s, u"The selected particle"_s,
                             u"The camera's focal point"_s,
                             u"The selected SubFind target"_s });
    form->addRow(QString(), m_centreFrom);
    m_sliceRows << m_centreFrom;

    m_width = lengthSpin(unit, this);
    m_width->setRange(1.0e-12, 1.0e15);
    m_width->setValue(1.0);
    m_height = lengthSpin(unit, this);
    m_height->setRange(1.0e-12, 1.0e15);
    m_height->setValue(1.0);
    auto *sizeRow = new QWidget(this);
    auto *sizeLayout = new QHBoxLayout(sizeRow);
    sizeLayout->setContentsMargins(0, 0, 0, 0);
    sizeLayout->addWidget(new QLabel(u"width"_s, sizeRow));
    sizeLayout->addWidget(m_width, 1);
    sizeLayout->addWidget(new QLabel(u"height"_s, sizeRow));
    sizeLayout->addWidget(m_height, 1);
    form->addRow(u"Window"_s, sizeRow);
    m_sliceRows << sizeRow;

    m_pixels = new QSpinBox(this);
    m_pixels->setRange(16, 16384);
    m_pixels->setValue(1024);
    m_pixels->setSuffix(u" pixels across"_s);
    m_pixels->setMinimumWidth(180);
    m_pixels->setToolTip(u"Square pixels: the height follows the window's shape."_s);
    form->addRow(u"Image"_s, m_pixels);
    m_sliceRows << m_pixels;

    // ── A cube ───────────────────────────────────────────────────────────
    QWidget *loRow = tripleRow(unit, this, m_lo);
    form->addRow(u"Box, lower corner"_s, loRow);
    QWidget *hiRow = tripleRow(unit, this, m_hi);
    form->addRow(u"Box, upper corner"_s, hiRow);
    m_boxFrom = new QComboBox(this);
    m_boxFrom->addItems({ u"Set the box from…"_s, u"The rows drawn"_s,
                          u"The selected region"_s,
                          u"Around the selected SubFind target"_s });
    m_boxFrom->setToolTip(u"The rows drawn: the box around the particles loaded in this "
                          u"window, a sample when the table is large. Around the SubFind "
                          u"target: the box as it is now, moved to be centred on the group or "
                          u"subhalo selected in a catalogue window of this session."_s);
    form->addRow(QString(), m_boxFrom);
    m_resolution = new QSpinBox(this);
    m_resolution->setRange(8, 8192);
    m_resolution->setValue(128);
    m_resolution->setSuffix(u" voxels along the longest side"_s);
    m_resolution->setMinimumWidth(260);
    m_resolution->setToolTip(u"The other sides keep the voxels near-cubic."_s);
    form->addRow(u"Resolution"_s, m_resolution);
    m_cubeRows << loRow << hiRow << m_boxFrom << m_resolution;

    // ── A velocity field ─────────────────────────────────────────────────
    m_reference = new QComboBox(this);
    m_reference->addItem(u"As stored in the snapshot"_s, false);
    m_reference->addItem(u"Relative to the mean velocity inside the box"_s, true);
    m_reference->setToolTip(u"The mean velocity of the particles inside the box (mass-weighted) "
                            u"is subtracted from every particle: a halo's own motion shows, "
                            u"not its drift through the box. The value is written in the "
                            u"file's VELREF card."_s);
    form->addRow(u"Velocity"_s, m_reference);
    m_velocityRows << m_reference;

    // ── Both ─────────────────────────────────────────────────────────────
    m_kernel = new QComboBox(this);
    for (const visivo::smooth::SphKernel &k : visivo::smooth::kSphKernels)
        m_kernel->addItem(QString::fromLatin1(k.label), QString::fromLatin1(k.id));
    m_kernel->setToolTip(u"The kernels of the projected maps, here sampled in space."_s);
    form->addRow(u"Kernel"_s, m_kernel);

    m_kernelScale = new QDoubleSpinBox(this);
    m_kernelScale->setRange(0.05, 100.0);
    m_kernelScale->setDecimals(2);
    m_kernelScale->setSingleStep(0.1);
    m_kernelScale->setValue(1.0);
    m_kernelScale->setToolTip(u"The kernel reaches the smoothing length times this."_s);
    form->addRow(u"Kernel scale"_s, m_kernelScale);

    m_weighting = new QComboBox(this);
    m_weighting->addItem(u"Volume: the SPH interpolant"_s, int(sm::Weighting::Volume));
    m_weighting->addItem(u"Mass: the mass-weighted mean"_s, int(sm::Weighting::Mass));
    m_weighting->setToolTip(u"Volume: the sum of V·A·W over particles (a density is the sum "
                            u"of m·W). Mass: m·A·W over m·W, always normalised."_s);
    form->addRow(u"Weighting"_s, m_weighting);

    m_normalise = new QCheckBox(u"Divide by the kernel sum (Shepard)"_s, this);
    m_normalise->setChecked(true);
    m_normalise->setToolTip(sm::normaliseTip(false));
    form->addRow(QString(), m_normalise);

    m_period = new QComboBox(this);
    m_period->addItem(u"The dataset's box, when it has one"_s, int(sm::PeriodMode::Dataset));
    m_period->addItem(u"None: no wrapping"_s, int(sm::PeriodMode::None));
    m_period->addItem(u"A length…"_s, int(sm::PeriodMode::Length));
    m_period->setToolTip(u"A periodic snapshot wraps: kernels crossing a face of the box "
                         u"also fill the opposite side."_s);
    m_periodLength = lengthSpin(unit, this);
    m_periodLength->setRange(1.0e-12, 1.0e15);
    m_periodLength->setValue(1.0);
    m_periodLength->setVisible(false);
    auto *periodRow = new QWidget(this);
    auto *periodLayout = new QHBoxLayout(periodRow);
    periodLayout->setContentsMargins(0, 0, 0, 0);
    periodLayout->addWidget(m_period, 1);
    periodLayout->addWidget(m_periodLength);
    form->addRow(u"Periodic box"_s, periodRow);

    m_millions = new QSpinBox(this);
    m_millions->setRange(1, sm::kMaxMillionVoxels);
    m_millions->setValue(sm::kDefaultMillionVoxels);
    m_millions->setSuffix(u" Mi values at most"_s);
    m_millions->setMinimumWidth(200);
    m_millions->setToolTip(u"The limit the grid is checked against; each value is 4 bytes."_s);
    form->addRow(u"Limit"_s, m_millions);
    layout->addLayout(form);

    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    m_note->setTextFormat(Qt::RichText);
    layout->addWidget(m_note);

    m_planLabel = new QLabel(u"Grid: —"_s, this);
    m_planLabel->setWordWrap(true);
    m_planLabel->setTextFormat(Qt::RichText);
    m_planLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::MinimumExpanding);
    layout->addWidget(m_planLabel);

    auto *actions = new QHBoxLayout();
    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    // The text never sets the dialog's width: a run's summary names the file made, and
    // a long name made the dialog wider than it was opened (#637).
    m_statusLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    // Room for the three lines a run's summary takes, so it does not grow the dialog either.
    m_statusLabel->setMinimumHeight(3 * m_statusLabel->fontMetrics().lineSpacing());
    actions->addWidget(m_statusLabel, 1);
    m_runButton = new QPushButton(u"Make"_s, this);
    m_runButton->setDefault(true);
    actions->addWidget(m_runButton);
    auto *close = new QPushButton(u"Close"_s, this);
    actions->addWidget(close);
    layout->addLayout(actions);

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

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(m_runButton, &QPushButton::clicked, this, &ParticleSmoothDialog::run);
    connect(m_readCamera, &QPushButton::clicked, this, [this]() { readCamera(false); });
    connect(m_product, &QComboBox::currentIndexChanged, this, [this]() {
        // A velocity is the mass-weighted mean (the usual weighting of one) when
        // the table has masses; the user may still choose the volume's.
        if (kind() == sm::Kind::Velocity && m_source.fields.contains(u"mass"_s))
            m_weighting->setCurrentIndex(m_weighting->findData(int(sm::Weighting::Mass)));
        updateRows();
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
    connect(m_normalise, &QCheckBox::toggled, this, &ParticleSmoothDialog::schedulePlan);
    connect(m_period, &QComboBox::currentIndexChanged, this, [this]() {
        m_periodLength->setVisible(m_period->currentData().toInt()
                                   == int(sm::PeriodMode::Length));
        schedulePlan();
    });
    connect(m_centreFrom, &QComboBox::activated, this, &ParticleSmoothDialog::fillCentre);
    connect(m_boxFrom, &QComboBox::activated, this, &ParticleSmoothDialog::fillBox);
    for (QComboBox *box : { m_field.data(), m_kernel.data() })
        connect(box, &QComboBox::currentIndexChanged, this, &ParticleSmoothDialog::schedulePlan);
    for (QDoubleSpinBox *box : { m_width.data(), m_height.data(), m_kernelScale.data(),
                                 m_periodLength.data() })
        connect(box, &QDoubleSpinBox::valueChanged, this, &ParticleSmoothDialog::schedulePlan);
    // A camera reply still on its way would overwrite what is typed here now.
    for (QDoubleSpinBox *box : { m_width.data(), m_height.data() })
        connect(box, &QDoubleSpinBox::valueChanged, this, [this]() { m_inputTicket.invalidate(); });
    for (int i = 0; i < 3; ++i) {
        for (QDoubleSpinBox *box : { m_centre[i].data(), m_lo[i].data(), m_hi[i].data() })
            connect(box, &QDoubleSpinBox::valueChanged, this, &ParticleSmoothDialog::schedulePlan);
        connect(m_centre[i], &QDoubleSpinBox::valueChanged, this,
                [this]() { m_inputTicket.invalidate(); });
    }
    for (QSpinBox *box : { m_pixels.data(), m_resolution.data(), m_millions.data() })
        connect(box, &QSpinBox::valueChanged, this, &ParticleSmoothDialog::schedulePlan);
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
    connect(&m_planWatcher, &QFutureWatcher<sm::Plan>::finished, this,
            &ParticleSmoothDialog::onPlanFinished);
    connect(&m_runWatcher, &QFutureWatcher<sm::Result>::finished, this,
            &ParticleSmoothDialog::onRunFinished);

    // Typing a number changes the form several times a second: ask the
    // backend once the form has been still for a moment.
    m_planTimer.setSingleShot(true);
    m_planTimer.setInterval(300);
    connect(&m_planTimer, &QTimer::timeout, this, &ParticleSmoothDialog::refreshPlan);

    // Tools, Velocity Field… opens the dialog on the velocity product.
    if (m_source.startWithVelocity) {
        const int at = m_product->findData(int(sm::Kind::Velocity));
        if (at >= 0)
            m_product->setCurrentIndex(at);   // the slot above does the rest
    }
    showSelectionNote();
    updateRows();
    resize(qMax(600, sizeHint().width()), sizeHint().height());
    refreshPlan();
}

ParticleSmoothDialog::~ParticleSmoothDialog()
{
    // A run nobody will collect: the worker sends the DELETE as it sees this.
    if (m_control)
        m_control->requestAbort();
    visivo::closeToolProgressSheet(m_progressSheet);
}

sm::Kind ParticleSmoothDialog::kind() const
{
    return static_cast<sm::Kind>(m_product->currentData().toInt());
}

void ParticleSmoothDialog::updateRows()
{
    const sm::Kind what = kind();
    const bool slice = what == sm::Kind::Slice;
    const bool velocity = what == sm::Kind::Velocity;
    for (QWidget *w : std::as_const(m_sliceRows))
        m_form->setRowVisible(w, slice);
    for (QWidget *w : std::as_const(m_cubeRows))
        m_form->setRowVisible(w, !slice);
    for (QWidget *w : std::as_const(m_velocityRows))
        m_form->setRowVisible(w, velocity);
    // A velocity field is of vx, vy, vz: there is no quantity to choose, and it
    // is always the ratio of two sums.
    m_form->setRowVisible(m_field, !velocity);
    if (velocity)
        m_normalise->setChecked(true);
    m_normalise->setEnabled(velocity ? false
                                     : m_weighting->currentData().toInt()
                                             != int(sm::Weighting::Mass));
    m_readCamera->setVisible(m_plane->currentData().toInt() == int(sm::PlaneMode::Camera));
    m_runButton->setText(slice ? u"Make slice"_s : velocity ? u"Make velocity field"_s
                                                              : u"Make cube"_s);
    setWindowTitle(velocity ? u"Velocity Field"_s : u"Smoothed Slice / Cube"_s);
    fitToContents();
}

void ParticleSmoothDialog::showSelectionNote()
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

void ParticleSmoothDialog::setFilters(const std::vector<BackendTabularFilter> &filters)
{
    m_source.filters = filters;
    showSelectionNote();
    schedulePlan();
}

std::optional<sm::Request> ParticleSmoothDialog::request() const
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

void ParticleSmoothDialog::schedulePlan()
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

void ParticleSmoothDialog::refreshPlan()
{
    if (m_planWatcher.isRunning()) {
        m_planDirty = true;
        return;
    }
    m_planDirty = false;
    const std::optional<sm::Request> req = request();
    if (!req) {
        m_planLabel->setText(u"<b>Grid:</b> read the camera first."_s);
        if (m_gate.pending()) {
            m_gate.cancel();
            setStatus(u"Read the camera first: the plane needs its direction."_s);
        }
        fitToContents();
        return;
    }
    m_planWatcher.setFuture(QtConcurrent::run([source = m_source, req = *req]() {
        BackendClient client(source.backendUrl, source.backendToken);
        client.setSessionId(source.sessionId);
        return client.particleSmoothPlan(req, source.datasetId, source.filters);
    }));
}

void ParticleSmoothDialog::onPlanFinished()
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
    fitToContents();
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

void ParticleSmoothDialog::fitToContents()
{
    // The summary arrives after the dialog is shown and is several lines long:
    // grow to hold it instead of clipping its last line.
    layout()->activate();
    const int width = qMax(this->width(), minimumWidth());
    const int height =
            qMax(layout()->totalHeightForWidth(width), layout()->totalMinimumSize().height());
    resize(width, qMax(this->height(), height));
}

void ParticleSmoothDialog::setStatus(const QString &text)
{
    m_statusLabel->setText(sm::breakableAfterSeparators(text));
}

void ParticleSmoothDialog::readCamera(bool centreOnly)
{
    if (!m_source.camera) {
        setStatus(u"This window has no camera to read."_s);
        return;
    }
    const QPointer<ParticleSmoothDialog> self(this);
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
            ParticleSmoothDialog *d;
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

void ParticleSmoothDialog::fillCentre(int choice)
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

void ParticleSmoothDialog::fillBox(int choice)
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

void ParticleSmoothDialog::setBusy(bool busy)
{
    m_running = busy;
    m_runButton->setEnabled(!busy);
    setCursor(busy ? Qt::BusyCursor : Qt::ArrowCursor);
}

void ParticleSmoothDialog::run()
{
    // A number still being typed counts as typed: settle it first, so the
    // click that took the focus away from it is not lost to the re-check this
    // starts.
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>())
        box->interpretText();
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

void ParticleSmoothDialog::continueRun()
{
    // The gate let it through: no edit since the click, the grid is this form's.
    const std::optional<sm::Request> req = request();
    if (m_running || !req)
        return;
    startRun(*req);
}

void ParticleSmoothDialog::startRun(const sm::Request &req)
{
    setBusy(true);
    setStatus(QString());
    m_control = std::make_shared<visivo::BackendTaskControl>();
    const sm::Kind what = m_runKind = req.kind;
    // Not modal: the window underneath stays usable, and Quit stops the task.
    m_progressSheet = visivo::showTaskProgressSheet(
            this,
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

void ParticleSmoothDialog::onRunFinished()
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
        visivo::showTaskFailure(this, &m_progressSheet, windowTitle(),
                                u"The %1 could not be made."_s.arg(product), result.error);
        return;
    }
    visivo::closeToolProgressSheet(m_progressSheet);
    const QString empty = sm::emptyProductReason(m_runKind, result);
    if (!empty.isEmpty()) {
        setStatus(u"Nothing to show."_s);
        visivo::showTaskFailure(this, nullptr, windowTitle(), u"Nothing to show."_s, empty);
        return;
    }
    setStatus(sm::resultSummary(m_runKind, result));
    if (m_runKind == sm::Kind::Velocity)
        emit velocityFieldReady(m_source.backendUrl, m_source.backendToken, result.path,
                                result.viewerBoxMpc);
    else
        emit productReady(m_source.backendUrl, m_source.backendToken, result.path);
}
