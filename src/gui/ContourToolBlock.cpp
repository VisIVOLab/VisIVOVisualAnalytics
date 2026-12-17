#include "ContourToolBlock.h"

#include "ContourSettingsPanel.h"
#include "theme/VisivoTheme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

ContourToolBlock::ContourToolBlock(const QString &exportTip, QWidget *parent)
    : QWidget(parent)
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(6);
    // No header of its own: the Parameters tab captions the section with the
    // tool's name, so a second "CONTOURS" title would just be noise.

    auto *card = new QFrame(this);
    card->setStyleSheet(VisivoTheme::sidebarCardStyleSheet());
    auto *cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(8, 8, 8, 8);
    cardLayout->setSpacing(6);

    // Shows or hides the set that is picked below, and deletes it.
    m_show = new QCheckBox(u"Show contours"_s, card);
    QObject::connect(m_show, &QCheckBox::toggled, this, &ContourToolBlock::showToggled);
    m_delete = new QPushButton(u"Delete"_s, card);
    m_delete->setToolTip(u"Delete the contours of the source picked here; the others stay."_s);
    m_delete->setEnabled(false);
    QObject::connect(m_delete, &QPushButton::clicked, this, &ContourToolBlock::deleteRequested);
    auto *showRow = new QHBoxLayout;
    showRow->setContentsMargins(0, 0, 0, 0);
    showRow->addWidget(m_show.data());
    showRow->addStretch(1);
    showRow->addWidget(m_delete.data());
    cardLayout->addLayout(showRow);

    // Which source the settings below are for. Hidden while there is only one
    // (Delete stays, as it is not part of this row).
    m_targetRow = new QWidget(card);
    auto *targetLayout = new QFormLayout(m_targetRow);
    targetLayout->setContentsMargins(0, 0, 0, 0);
    targetLayout->setHorizontalSpacing(8);
    targetLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    // The source's name goes under "Contours of", across the whole dock: a file
    // name and its "(not on screen)" tag do not fit beside the label.
    targetLayout->setRowWrapPolicy(QFormLayout::WrapAllRows);
    m_target = new QComboBox(m_targetRow);
    // A file name must not set the width of the Inspector.
    m_target->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_target->setMinimumContentsLength(10);
    m_target->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // What still does not fit is read in the tooltip, here and on each line.
    VisivoTheme::showFullTextOnHover(m_target);
    targetLayout->addRow(u"Contours of"_s, m_target.data());
    m_targetRow->setVisible(false);
    cardLayout->addWidget(m_targetRow);
    QObject::connect(m_target, &QComboBox::currentIndexChanged, this,
                     [this](int) { emit targetPicked(); });

    m_panel = new ContourSettingsPanel(card);
    cardLayout->addWidget(m_panel);

    auto *exportButton = new QPushButton(u"Export Contour Lines…"_s, card);
    exportButton->setToolTip(exportTip);
    QObject::connect(exportButton, &QPushButton::clicked, this,
                     &ContourToolBlock::exportRequested);
    cardLayout->addWidget(exportButton);

    layout->addWidget(card);
}

namespace {

/// Whether two lists would show the same box, with the same meaning for each line.
bool sameTargets(const QVector<visivo::contours::Target> &a,
                 const QVector<visivo::contours::Target> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        const auto &x = a.at(i);
        const auto &y = b.at(i);
        if (x.kind != y.kind || x.label != y.label || x.id != y.id || x.key != y.key
            || x.layerRow != y.layerRow || x.setIndex != y.setIndex || x.hasSet != y.hasSet
            || x.visible != y.visible || x.master != y.master)
            return false;
    }
    return true;
}

}   // namespace

void ContourToolBlock::setTargets(const QVector<visivo::contours::Target> &targets, int show)
{
    // A rebuild that changes nothing must not close a drop-down that is open.
    if (show == m_target->currentIndex() && sameTargets(targets, m_targets))
        return;
    m_targets = targets;
    {
        const QSignalBlocker block(m_target);
        m_target->clear();
        for (const auto &t : std::as_const(m_targets))
            m_target->addItem(t.label);
        m_target->setCurrentIndex(show);
    }
    // Nothing to choose from with one source and no other set.
    m_targetRow->setVisible(m_targets.size() > 1);
}

int ContourToolBlock::currentIndex() const
{
    return m_target ? m_target->currentIndex() : -1;
}

const visivo::contours::Target *ContourToolBlock::current() const
{
    const int at = currentIndex();
    return at >= 0 && at < m_targets.size() ? &m_targets.at(at) : nullptr;
}

void ContourToolBlock::setCurrentIndex(int index)
{
    if (m_target)
        m_target->setCurrentIndex(index);
}

void ContourToolBlock::showSettings(const visivo::contours::Settings &settings,
                                    const QString &problem, bool editable)
{
    m_panel->setEnabled(editable);
    m_panel->setSettings(settings);
    m_panel->setProblem(problem);
}

void ContourToolBlock::setShown(bool shown)
{
    const QSignalBlocker block(m_show);
    m_show->setChecked(shown);
}

void ContourToolBlock::setDeletable(bool deletable)
{
    m_delete->setEnabled(deletable);
}
