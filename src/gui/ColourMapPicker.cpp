#include "ColourMapPicker.h"

#include "ColorMaps.h"
#include "ColormapIcon.h"

#include <algorithm>
#include <cstdlib>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QEvent>
#include <QKeyEvent>
#include <QListWidget>
#include <QSignalBlocker>
#include <QVBoxLayout>
#include <QWheelEvent>

using namespace Qt::StringLiterals;

namespace visivo::colourmap {

namespace {

QIcon swatch(const QString &name, int w, int h)
{
    return makeColormapIcon(name.toStdString(), w, h);
}

// A wheel turn or a step key on a closed combo must not land on "More maps…": that entry
// is a request that opens a dialog, and passing over it by accident is not asking.
// The step is done here instead of by the combo, over the real maps only, and clamps at
// the first and the last of them. Like the combo's own, it signals activated.
class StepGuard : public QObject
{
public:
    explicit StepGuard(QComboBox *combo) : QObject(combo), m_combo(combo) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_combo)
            return false;
        int step = 0;   // +1 / -1 one map, +-2 the end of the list
        if (event->type() == QEvent::Wheel) {
            const int dy = static_cast<QWheelEvent *>(event)->angleDelta().y();
            if (dy == 0)
                return false;
            step = dy > 0 ? -1 : 1;
        } else if (event->type() == QEvent::KeyPress) {
            switch (static_cast<QKeyEvent *>(event)->key()) {
            case Qt::Key_Up:       step = -1; break;
            case Qt::Key_Down:     step = 1; break;
            case Qt::Key_PageUp:
            case Qt::Key_Home:     step = -2; break;
            case Qt::Key_PageDown:
            case Qt::Key_End:      step = 2; break;
            default:               return false;
            }
        } else {
            return false;
        }
        const int target = targetIndex(step);
        if (target >= 0 && target != m_combo->currentIndex()) {
            m_combo->setCurrentIndex(target);
            emit m_combo->activated(target);
            emit m_combo->textActivated(m_combo->itemText(target));
        }
        event->accept();
        return true;
    }

private:
    bool isMap(int i) const
    {
        const QString t = m_combo->itemText(i);
        return !t.isEmpty() && !isMoreMaps(t);
    }

    int targetIndex(int step) const
    {
        const int n = m_combo->count();
        const int cur = m_combo->currentIndex();
        if (std::abs(step) == 2) {
            const int dir = step > 0 ? -1 : 1;
            for (int i = step > 0 ? n - 1 : 0; i >= 0 && i < n; i += dir)
                if (isMap(i))
                    return i;
            return -1;
        }
        for (int i = cur + step; i >= 0 && i < n; i += step)
            if (isMap(i))
                return i;
        return -1;   // already on the first or last real map
    }

    QComboBox *m_combo;
};

}   // namespace

const QStringList &curated()
{
    static const QStringList k{ u"Inferno"_s,  u"Magma"_s,    u"Plasma"_s,
                               u"Viridis"_s, u"CoolWarm"_s, u"Gray"_s };
    return k;
}

QString moreMapsLabel()
{
    return u"More maps…"_s;
}

bool isMoreMaps(const QString &text)
{
    return text == moreMapsLabel();
}

bool isListable(const QString &name)
{
    return !name.isEmpty() && name != u"MinMax"_s;
}

namespace {

bool inRegistry(const QString &name)
{
    const auto names = ColorMaps::GetColorMapNames();
    return std::find(names.cbegin(), names.cend(), name.toStdString()) != names.cend();
}

}   // namespace

void fill(QComboBox *combo)
{
    if (!combo)
        return;
    combo->setIconSize(QSize(48, 12));
    combo->installEventFilter(new StepGuard(combo));
    for (const QString &qn : curated())
        combo->addItem(swatch(qn, 48, 12), qn);
    combo->insertSeparator(combo->count());
    combo->addItem(moreMapsLabel());
}

void show(QComboBox *combo, const QString &current, const QString &custom)
{
    // A name the list cannot hold (MinMax, or a map the registry does not know) leaves
    // the combo as it is: showing nothing beats showing a wrong map.
    if (!combo || !isListable(current) || !inRegistry(current))
        return;
    // Only the list changes here: the caller is showing a state, not choosing one.
    const QSignalBlocker block(combo);
    // Drop a previously inserted custom entry (at most one, always on top).
    if (combo->count() && !isMoreMaps(combo->itemText(0)) && !combo->itemText(0).isEmpty()
        && !curated().contains(combo->itemText(0)))
        combo->removeItem(0);
    // The map on show is the entry on top; otherwise the one the caller keeps there.
    const bool currentIsCustom = isListable(current) && !curated().contains(current);
    const QString top = currentIsCustom ? current : custom;
    if (isListable(top) && !curated().contains(top))
        combo->insertItem(0, swatch(top, 48, 12), top);
    combo->setCurrentText(current);
}

QString pickFromRegistry(QWidget *parent, const QString &current)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(u"Color Maps"_s);
    auto *lay = new QVBoxLayout(&dlg);
    auto *list = new QListWidget(&dlg);
    list->setIconSize(QSize(64, 12));
    for (const auto &nm : ColorMaps::GetColorMapNames()) {
        const QString qn = QString::fromStdString(nm);
        if (!isListable(qn))
            continue;
        auto *it = new QListWidgetItem(swatch(qn, 64, 12), qn, list);
        if (qn == current)
            list->setCurrentItem(it);
    }
    lay->addWidget(list, 1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    lay->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(list, &QListWidget::itemDoubleClicked, &dlg,
                     [&dlg](QListWidgetItem *) { dlg.accept(); });
    dlg.resize(280, 440);
    if (dlg.exec() == QDialog::Accepted && list->currentItem())
        return list->currentItem()->text();
    return QString();
}

}   // namespace visivo::colourmap
