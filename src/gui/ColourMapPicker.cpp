#include "ColourMapPicker.h"

#include "ColorMaps.h"
#include "ColormapIcon.h"

#include <algorithm>
#include <functional>

#include <QApplication>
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

// A wheel turn or a step key on a closed combo must not open the dialog behind
// "More maps…": passing over that entry by accident is not asking for it. Qt decides what
// a key or a wheel does on this platform (a step, or opening the popup, or nothing), so
// the event is delivered as usual and only its outcome is checked: if the combo has
// stepped onto "More maps…" it goes back to where it was, and while the event is being
// handled stepping() says so, which is what the activation of "More maps…" listens to.
constexpr const char *kSteppingProperty = "visivoColourMapStepping";

class StepGuard : public QObject
{
public:
    explicit StepGuard(QComboBox *combo) : QObject(combo), m_combo(combo) {}

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched != m_combo || m_stepping || !isStepEvent(event))
            return false;
        const int before = m_combo->currentIndex();
        m_stepping = true;
        m_combo->setProperty(kSteppingProperty, true);
        QApplication::sendEvent(m_combo, event);   // the combo's own handling, as usual
        m_combo->setProperty(kSteppingProperty, false);
        m_stepping = false;
        if (isMoreMaps(m_combo->currentText())) {
            const QSignalBlocker block(m_combo);
            m_combo->setCurrentIndex(before);
        }
        return true;
    }

private:
    static bool isStepEvent(const QEvent *event)
    {
        if (event->type() == QEvent::Wheel)
            return true;
        if (event->type() != QEvent::KeyPress)
            return false;
        switch (static_cast<const QKeyEvent *>(event)->key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
        case Qt::Key_PageUp:
        case Qt::Key_PageDown:
        case Qt::Key_Home:
        case Qt::Key_End:
            return true;
        default:
            return false;
        }
    }

    QComboBox *m_combo;
    bool m_stepping = false;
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

bool stepping(const QComboBox *combo)
{
    return combo && combo->property(kSteppingProperty).toBool();
}

void bindMoreMaps(QComboBox *combo, QObject *context, std::function<void()> open)
{
    // textActivated, not currentTextChanged: a pick in the popup selects the entry and then
    // activates it, and only the activation says that it was chosen.
    QObject::connect(combo, &QComboBox::textActivated, context,
                     [combo, open = std::move(open)](const QString &text) {
                         if (isMoreMaps(text) && !stepping(combo))
                             open();
                     });
}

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
