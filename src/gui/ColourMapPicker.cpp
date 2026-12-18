#include "ColourMapPicker.h"

#include "ColorMaps.h"
#include "ColormapIcon.h"

#include <algorithm>

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QListWidget>
#include <QSignalBlocker>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace visivo::colourmap {

namespace {

QIcon swatch(const QString &name, int w, int h)
{
    return makeColormapIcon(name.toStdString(), w, h);
}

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
