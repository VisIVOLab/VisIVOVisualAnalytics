#include "SimulationMovieDialog.h"

#include "MovieEncoder.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

using namespace Qt::Literals::StringLiterals;

namespace visivo {

namespace {

QString keyframeText(int index, const framing::Camera &camera)
{
    const double dx = camera.position[0] - camera.focal[0];
    const double dy = camera.position[1] - camera.focal[1];
    const double dz = camera.position[2] - camera.focal[2];
    return u"%1.  looking at (%2, %3, %4) from %5"_s.arg(index + 1)
            .arg(camera.focal[0], 0, 'g', 5).arg(camera.focal[1], 0, 'g', 5)
            .arg(camera.focal[2], 0, 'g', 5)
            .arg(std::sqrt(dx * dx + dy * dy + dz * dz), 0, 'g', 4);
}

} // namespace

SimulationMovieDialog::SimulationMovieDialog(const framing::Camera &current,
                                             const campath::CameraPath &path,
                                             const SimulationContext &context,
                                             const MovieChoice &last, QWidget *parent)
    : QDialog(parent), m_current(current), m_path(path), m_context(context)
{
    setWindowTitle(u"Movie"_s);
    auto *form = new QFormLayout(this);

    // How the camera moves.
    m_motion = new QComboBox;
    m_motion->addItem(u"Turn about the view"_s, int(campath::MotionKind::Orbit));
    m_motion->addItem(u"Pass through the keyframes"_s, int(campath::MotionKind::Keyframes));
    m_motion->addItem(u"Fly to the picked object"_s, int(campath::MotionKind::FlyTo));
    m_motion->addItem(u"Stay on the view"_s, int(campath::MotionKind::Hold));
    const bool hasObject = context.valid && context.object.has_value();
    form->addRow(u"Camera"_s, m_motion);

    m_turn = new QDoubleSpinBox;
    m_turn->setRange(-1080.0, 1080.0);
    m_turn->setValue(last.motion.degrees);
    m_turn->setSuffix(u"°"_s);
    m_turn->setToolTip(u"About the view's up axis"_s);
    form->addRow(u"Turn"_s, m_turn);

    m_keys = new QListWidget;
    m_keys->setMinimumHeight(90);
    m_keys->setToolTip(u"Keyframes are added with Add keyframe on the Ray-traced card, from "
                       u"the view as it is then."_s);
    auto *up = new QPushButton(u"Up"_s);
    auto *down = new QPushButton(u"Down"_s);
    auto *remove = new QPushButton(u"Delete"_s);
    auto *addNow = new QPushButton(u"Add this view"_s);
    auto *keyButtons = new QVBoxLayout;
    for (QPushButton *button : { up, down, remove, addNow })
        keyButtons->addWidget(button);
    keyButtons->addStretch(1);
    auto *keyBox = new QHBoxLayout;
    keyBox->addWidget(m_keys, 1);
    keyBox->addLayout(keyButtons);
    m_keyRow = new QWidget;
    m_keyRow->setLayout(keyBox);
    keyBox->setContentsMargins(0, 0, 0, 0);
    form->addRow(u"Keyframes"_s, m_keyRow);
    m_flyNote = new QLabel;
    m_flyNote->setWordWrap(true);
    form->addRow(m_flyNote);

    connect(up, &QPushButton::clicked, this, [this]() {
        const int row = m_keys->currentRow();
        if (m_path.move(row, row - 1)) {
            refreshKeyframes();
            m_keys->setCurrentRow(row - 1);
        }
    });
    connect(down, &QPushButton::clicked, this, [this]() {
        const int row = m_keys->currentRow();
        if (m_path.move(row, row + 1)) {
            refreshKeyframes();
            m_keys->setCurrentRow(row + 1);
        }
    });
    connect(remove, &QPushButton::clicked, this, [this]() {
        const int row = m_keys->currentRow();
        if (m_path.remove(row)) {
            refreshKeyframes();
            m_keys->setCurrentRow(std::min(row, m_path.size() - 1));
        }
    });
    connect(addNow, &QPushButton::clicked, this, [this]() {
        m_path.add(m_current);
        refreshKeyframes();
        m_keys->setCurrentRow(m_path.size() - 1);
    });

    // How long, and at what rate.
    m_seconds = new QDoubleSpinBox;
    m_seconds->setRange(0.1, 600.0);
    m_seconds->setValue(last.seconds);
    m_seconds->setSuffix(u" s"_s);
    m_fps = new QSpinBox;
    // From 1, as the cube movie's: a rate typed below a minimum was refused when the dialog
    // closed and the last rate came back.
    m_fps->setRange(1, 120);
    m_fps->setValue(last.fps);
    m_fps->setSuffix(u" fps"_s);

    // The run's outputs: one or more frames each, the object followed.
    m_runBox = new QWidget(this);
    auto *run = new QFormLayout(m_runBox);
    run->setContentsMargins(0, 0, 0, 0);
    m_ownOutput = new QRadioButton(u"The output on screen"_s);
    m_wholeRun = new QRadioButton(u"The run's outputs"_s);
    (last.run ? m_wholeRun : m_ownOutput)->setChecked(true);
    m_first = new QComboBox;
    m_last = new QComboBox;
    int firstUsable = -1, lastUsable = -1;
    for (int k = 0; k < context.paths.size(); ++k) {
        const bool openable = k >= context.openable.size() || context.openable.at(k);
        if (!openable)
            continue;
        const QString text = u"%1"_s.arg(context.numbers.value(k));
        m_first->addItem(text, k);
        m_last->addItem(text, k);
        if (firstUsable < 0)
            firstUsable = k;
        lastUsable = k;
    }
    const auto select = [](QComboBox *box, int output, int fallback) {
        const int at = box->findData(output >= 0 ? output : fallback);
        box->setCurrentIndex(std::max(0, at));
    };
    select(m_first, last.firstOutput, firstUsable);
    select(m_last, last.lastOutput, lastUsable);
    auto *range = new QHBoxLayout;
    range->addWidget(new QLabel(u"from output"_s));
    range->addWidget(m_first);
    range->addWidget(new QLabel(u"to"_s));
    range->addWidget(m_last);
    range->addStretch(1);
    m_follow = new QCheckBox(hasObject ? u"The camera follows %1"_s.arg(context.objectLabel)
                                       : u"The camera follows the picked object"_s);
    m_follow->setChecked(hasObject && last.follow);
    m_follow->setToolTip(
            u"Pick a SubFind object in a catalogue of this session first. It is found in each "
            u"output by its most bound particle (the group catalogues of the run), else by "
            u"the nearest object of a similar mass, else by the density peak of the "
            u"particles near where it was; the movie says which."_s);
    run->addRow(m_ownOutput);
    run->addRow(m_wholeRun);
    run->addRow(u"Range"_s, range);
    run->addRow(m_follow);
    const bool series = context.valid && context.paths.size() > 1 && m_first->count() > 0;
    m_series = series;
    if (series)
        form->addRow(u"Frames of"_s, m_runBox);
    m_runBox->setVisible(series);
    form->addRow(u"Length"_s, m_seconds);
    form->addRow(u"Rate"_s, m_fps);

    // What each frame says.
    m_title = new QLineEdit(last.stamp.title, this);
    m_title->setPlaceholderText(u"title (optional)"_s);
    m_date = new QCheckBox(u"Redshift, or the time of the output"_s, this);
    m_date->setChecked(context.valid && last.stamp.showDate);
    m_scaleBar = new QCheckBox(u"Scale bar in physical kpc"_s, this);
    m_scaleBar->setChecked(context.valid && context.kpcPerUnit > 0.0 && last.stamp.scaleBar);
    // A table that is no snapshot has no date or scale to stamp: the widgets stay hidden.
    m_title->setVisible(false);
    m_date->setVisible(false);
    m_scaleBar->setVisible(false);
    if (context.valid) {
        m_title->setVisible(true);
        m_date->setVisible(true);
        m_scaleBar->setVisible(true);
        form->addRow(u"Title"_s, m_title);
        form->addRow(m_date);
        form->addRow(m_scaleBar);
        if (!(context.kpcPerUnit > 0.0)) {
            m_scaleBar->setEnabled(false);
            m_scaleBar->setToolTip(u"This table does not declare its lengths in kpc (a Gadget "
                                   u"snapshot does)."_s);
        }
    }

    auto *note = new QLabel(visivo::MovieEncoder::outputNote());
    note->setWordWrap(true);
    form->addRow(note);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    box->button(QDialogButtonBox::Ok)->setText(u"Render…"_s);
    connect(box, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, this, &QDialog::reject);
    form->addRow(box);

    connect(m_motion, &QComboBox::currentIndexChanged, this, [this]() { syncEnabled(); });
    connect(m_wholeRun, &QRadioButton::toggled, this, [this]() { syncEnabled(); });

    m_motion->setCurrentIndex(std::max(0, m_motion->findData(int(last.motion.kind))));
    if (m_motion->currentData().toInt() == int(campath::MotionKind::FlyTo) && !hasObject)
        m_motion->setCurrentIndex(0);
    refreshKeyframes();
    syncEnabled();
}

void SimulationMovieDialog::refreshKeyframes()
{
    m_keys->clear();
    for (int i = 0; i < m_path.size(); ++i)
        m_keys->addItem(keyframeText(i, m_path.key(i)));
    syncEnabled();
}

void SimulationMovieDialog::syncEnabled()
{
    const auto kind = static_cast<campath::MotionKind>(m_motion->currentData().toInt());
    const bool hasObject = m_context.valid && m_context.object.has_value();
    const bool run = m_wholeRun->isChecked() && m_series;
    m_turn->setVisible(kind == campath::MotionKind::Orbit);
    if (auto *label = qobject_cast<QLabel *>(
                static_cast<QFormLayout *>(layout())->labelForField(m_turn)))
        label->setVisible(kind == campath::MotionKind::Orbit);
    m_keyRow->setVisible(kind == campath::MotionKind::Keyframes);
    if (auto *label = qobject_cast<QLabel *>(
                static_cast<QFormLayout *>(layout())->labelForField(m_keyRow)))
        label->setVisible(kind == campath::MotionKind::Keyframes);
    QString problem;
    if (kind == campath::MotionKind::Keyframes && m_path.size() < 2)
        problem = u"Two keyframes are needed: put the view where the movie starts and ends and "
                  u"use Add keyframe on the card (or Add this view here)."_s;
    if (kind == campath::MotionKind::FlyTo && !hasObject)
        problem = u"Pick a SubFind object in a catalogue of this session first: the camera flies "
                  u"to it."_s;
    m_flyNote->setVisible(!problem.isEmpty()
                          || (kind == campath::MotionKind::FlyTo && hasObject));
    m_flyNote->setText(!problem.isEmpty()
                               ? problem
                               : u"The camera flies from this view to %1, framed by its radius."_s
                                         .arg(m_context.objectLabel));
    m_follow->setEnabled(run && hasObject);
    if (!(run && hasObject))
        m_follow->setChecked(false);
    m_first->setEnabled(run);
    m_last->setEnabled(run);
    m_seconds->setToolTip(run ? u"How long each output is on show"_s : QString());
    if (auto *label = qobject_cast<QLabel *>(
                static_cast<QFormLayout *>(layout())->labelForField(m_seconds)))
        label->setText(run ? u"Seconds per output"_s : u"Length"_s);
    if (auto *buttons = findChild<QDialogButtonBox *>())
        buttons->button(QDialogButtonBox::Ok)->setEnabled(problem.isEmpty());
}

MovieChoice SimulationMovieDialog::choice() const
{
    MovieChoice out;
    out.motion.kind = static_cast<campath::MotionKind>(m_motion->currentData().toInt());
    out.motion.degrees = m_turn->value();
    out.motion.keyframes = m_path;
    if (m_context.object) {
        out.motion.target = m_context.object->position;
        const double radius = m_context.object->radius;
        out.motion.radius = std::isfinite(radius) && radius > 0.0 ? radius : 0.0;
    }
    out.seconds = m_seconds->value();
    out.fps = m_fps->value();
    out.run = m_wholeRun->isChecked() && m_series;
    out.firstOutput = m_first->currentData().toInt();
    out.lastOutput = m_last->currentData().toInt();
    out.follow = m_follow->isChecked();
    out.stamp.title = m_title->text().trimmed();
    out.stamp.showDate = m_date->isChecked();
    out.stamp.scaleBar = m_scaleBar->isChecked();
    return out;
}

} // namespace visivo
