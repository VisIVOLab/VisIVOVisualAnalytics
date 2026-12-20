#include "StackBlock.h"

#include <QComboBox>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>

using namespace Qt::StringLiterals;
namespace sp = visivo::spectral;

StackBlock::StackBlock(const QString &currentId, QWidget *parent)
    : ToolParamBlock(parent)
    , m_currentId(currentId)
{
    // Says what comes OUT, first: "Stack" was read as "merge these cubes into one
    // cube" and the 1-D result came as a surprise (user report). The choice is below;
    // the note under it says what the one in force does.
    addNote(u"Combine the checked cubes of the session: into one 1-D spectrum (each cube's "
            u"mean spectrum, so a signal too faint in any one cube can show up in their "
            u"average), or voxel by voxel into one cube."_s);

    addSection(u"Output"_s);
    m_output = new QComboBox;
    m_output->addItem(u"Spectrum"_s, int(sp::StackOutput::Spectrum));
    m_output->addItem(u"Cube"_s, int(sp::StackOutput::Cube));
    addRow(u"Output"_s, m_output);
    m_outputNote = addNote({});

    addSection(u"Cubes in session"_s);
    m_list = new QListWidget;
    m_list->setSelectionMode(QAbstractItemView::NoSelection);
    m_list->setMinimumHeight(110);
    m_list->setMaximumHeight(200);
    addWidget(m_list);
    m_selection = addNote({});

    addSection(u"Combination"_s);
    m_method = new QComboBox;
    m_method->addItem(u"Mean"_s, u"mean"_s);
    m_method->addItem(u"Median"_s, u"median"_s);
    m_method->addItem(u"Weighted Mean"_s, u"weighted_mean"_s);
    addRow(u"Method"_s, m_method);
    m_weightBy = new QComboBox;
    m_weightBy->addItem(u"Uniform"_s, u"uniform"_s);
    m_weightBy->addItem(u"RMS"_s, u"rms"_s);
    m_weightBy->addItem(u"Peak"_s, u"peak"_s);
    addRow(u"Weight by"_s, m_weightBy);
    addNote(u"Mean: best S/N for cubes of similar noise. Median: robust to outliers and "
            u"spikes. Weighted mean: for cubes of different noise (RMS) or peak "
            u"brightness."_s);

    m_stack = addButton(u"Stack"_s, /*primary=*/true);
    QPushButton *refresh = addButton(u"Refresh list"_s);
    QObject::connect(m_stack, &QPushButton::clicked, this, [this]() { emit stackRequested(); });
    QObject::connect(m_output, &QComboBox::currentIndexChanged, this, [this]() { updateOutput(); });
    QObject::connect(refresh, &QPushButton::clicked, this,
                     [this]() { emit refreshRequested(); });
    QObject::connect(m_list, &QListWidget::itemChanged, this, [this]() { updateSelection(); });
    QObject::connect(m_method, &QComboBox::currentIndexChanged, this, [this]() {
        m_weightBy->setEnabled(!m_busy
                               && m_method->currentData().toString() == u"weighted_mean"_s);
    });
    m_weightBy->setEnabled(false);

    auto *loading = new QListWidgetItem(tr("Listing the session's cubes…"), m_list);
    loading->setFlags(Qt::NoItemFlags);
    updateOutput();
    updateSelection();
}

void StackBlock::updateOutput()
{
    const bool cube = m_output->currentData().toInt() == int(sp::StackOutput::Cube);
    m_outputNote->setText(
            cube ? tr("One cube: the checked cubes are combined voxel by voxel (blank voxels "
                      "ignored) on the backend, a few channels at a time, and the result is "
                      "saved in Workspace Exports and listed in Session Data, where Open "
                      "shows it. The cubes must share their shape and their spatial and "
                      "spectral grid (reference pixels and values, increments); otherwise "
                      "the run is refused and says why.")
                 : tr("One spectrum: each cube is averaged over its pixels, and those spectra "
                      "are combined channel by channel. It is drawn on the cubes' spectral "
                      "axis and brightness unit, like a probe spectrum, and lands in "
                      "Session Data. Check two or more cubes of the same channel count."));
    m_stack->setText(cube ? tr("Stack to cube") : tr("Stack"));
}

void StackBlock::setDatasets(const QVector<sp::StackEntry> &all)
{
    m_entries = all;
    // What was checked stays checked across a refresh.
    QSet<QString> checked;
    bool firstFill = true;
    for (int i = 0; i < m_list->count(); ++i) {
        const QString id = m_list->item(i)->data(Qt::UserRole).toString();
        if (id.isEmpty())
            continue;
        firstFill = false;
        if (m_list->item(i)->checkState() == Qt::Checked)
            checked.insert(id);
    }
    const QSignalBlocker block(m_list);
    m_list->clear();

    const QVector<sp::StackEntry> entries = sp::uniqueByFile(
            all, m_currentId,
            [](const QString &path) { return QFileInfo(path).canonicalFilePath(); });
    const sp::StackShape ref = sp::stackReference(entries, m_currentId);

    int cubes = 0;
    for (const sp::StackEntry &e : entries) {
        if (!sp::stackable(e))
            continue;
        const QString name = e.label.isEmpty() ? e.datasetId : e.label;
        const QString suffix = (e.width > 0 && e.height > 0 && e.depth > 0)
                ? u"  (%1×%2×%3)"_s.arg(e.width).arg(e.height).arg(e.depth)
                : QString();
        auto *item = new QListWidgetItem(name + suffix, m_list);
        item->setData(Qt::UserRole, e.datasetId);
        item->setData(Qt::UserRole + 1, e.path);
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        if (!e.path.isEmpty())
            item->setToolTip(e.path);
        if (!sp::shapeCompatible(e, ref)) {
            // Kept visible so the user sees why a known cube is not selectable.
            item->setFlags(item->flags() & ~Qt::ItemIsEnabled);
            item->setToolTip(u"Shape %1×%2×%3 differs from the reference %4×%5×%6, so it "
                             u"cannot be stacked with it."_s
                                     .arg(e.width).arg(e.height).arg(e.depth)
                                     .arg(ref.width).arg(ref.height).arg(ref.depth)
                             + (e.path.isEmpty() ? QString() : u"\n"_s + e.path));
            item->setCheckState(Qt::Unchecked);
        } else {
            const bool on = firstFill ? e.datasetId == m_currentId : checked.contains(e.datasetId);
            item->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        }
        ++cubes;
    }
    if (cubes == 0) {
        auto *empty = new QListWidgetItem(
                tr("No cube is open in this session: open two or more first."), m_list);
        empty->setFlags(Qt::NoItemFlags);
    }
    updateSelection();
}

void StackBlock::setListError(const QString &error)
{
    const QSignalBlocker block(m_list);
    m_list->clear();
    auto *item = new QListWidgetItem(tr("Could not list the session's cubes: %1").arg(error),
                                     m_list);
    item->setFlags(Qt::NoItemFlags);
    updateSelection();
}

int StackBlock::checkedCount() const
{
    int n = 0;
    for (int i = 0; i < m_list->count(); ++i)
        if (m_list->item(i)->checkState() == Qt::Checked
            && !m_list->item(i)->data(Qt::UserRole).toString().isEmpty())
            ++n;
    return n;
}

void StackBlock::updateSelection()
{
    const int n = checkedCount();
    m_selection->setText(n == 1 ? tr("1 cube checked: check at least one more.")
                                : tr("%1 cubes checked.").arg(n));
    m_stack->setEnabled(!m_busy && sp::stackReady(n));
    m_stack->setToolTip(sp::stackReady(n) ? QString() : tr("Check two or more cubes."));
}

void StackBlock::setBusy(bool busy)
{
    m_busy = busy;
    m_list->setEnabled(!busy);
    m_output->setEnabled(!busy);
    m_method->setEnabled(!busy);
    m_weightBy->setEnabled(!busy && m_method->currentData().toString() == u"weighted_mean"_s);
    updateSelection();
}

std::optional<StackBlock::Request> StackBlock::request()
{
    Request r;
    QVector<sp::StackEntry> checked;
    for (int i = 0; i < m_list->count(); ++i) {
        const QListWidgetItem *item = m_list->item(i);
        const QString id = item->data(Qt::UserRole).toString();
        if (id.isEmpty() || item->checkState() != Qt::Checked)
            continue;
        r.datasetIds << id;
        r.paths << item->data(Qt::UserRole + 1).toString();
        for (const sp::StackEntry &e : std::as_const(m_entries))
            if (e.datasetId == id) {
                checked.append(e);
                break;
            }
    }
    if (!sp::stackReady(static_cast<int>(r.datasetIds.size()))) {
        setStatus(tr("Check at least two cubes to stack."), /*error=*/true);
        return std::nullopt;
    }
    r.output = static_cast<sp::StackOutput>(m_output->currentData().toInt());
    if (r.output == sp::StackOutput::Cube) {
        // Said now what is already known against it; the grid and WCS only the backend reads.
        if (const QString why = sp::stackCubeRefusal(checked); !why.isEmpty()) {
            setStatus(why, /*error=*/true);
            return std::nullopt;
        }
    }
    setStatus({});
    r.method = m_method->currentData().toString();
    r.weightBy = m_weightBy->currentData().toString();
    return r;
}
