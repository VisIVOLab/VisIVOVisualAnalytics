#pragma once

// ColourMapPicker.h
// The one colour-map list of the app's colour-map fields (issue #997): the six
// curated maps, the current map on top when it is not one of them, and
// "More maps…" last, which opens the registry picker. The cube's slice and
// volume pickers and the 2-D image window's combo all fill and show through
// here, so the list is the same wherever you look.
//
// MinMax is a range mode, not a colour map: it is never listed.

#include <QObject>
#include <QString>
#include <QStringList>

#include <functional>

class QComboBox;
class QWidget;

namespace visivo::colourmap {

/// The six maps offered directly (registry casing).
const QStringList &curated();

/// The text of the last entry, which opens the full picker.
QString moreMapsLabel();

/// True when `text` is that last entry (it is a request, not a map).
bool isMoreMaps(const QString &text);

/// True when `name` is a map a list may show: not empty, not MinMax.
bool isListable(const QString &name);

/// True while the combo is handling a wheel turn or a step key and it has stepped, or may
/// step, onto "More maps…". That is not a request for the picker, and the combo is put
/// back where it was afterwards. Check it wherever "More maps…" is answered.
bool stepping(const QComboBox *combo);

/// Calls `open` when the user chooses "More maps…" (the activation, so not a step over
/// it: see stepping()). `open` must put the combo back on the active map, whatever the
/// pick, because "More maps…" is the combo's text when it is called.
void bindMoreMaps(QComboBox *combo, QObject *context, std::function<void()> open);

/// Fills an empty combo: the curated maps, a separator, "More maps…". Also guards it
/// against a wheel turn or step key landing on "More maps…".
void fill(QComboBox *combo);

/// Shows `current` in a combo filled by fill(), without emitting a signal. A name that
/// cannot be listed (MinMax, or unknown to the registry) changes nothing. A map
/// that is not one of the curated six (a pick from More maps…, an edited map's
/// new name) is a real entry on top so it can be chosen again; a newer one
/// replaces it. `custom` is a non-curated entry to keep on top while `current` is a
/// curated map (a pane's last pick from More maps…).
void show(QComboBox *combo, const QString &current, const QString &custom = QString());

/// The registry picker alone: every map but MinMax, `current` preselected.
/// Returns the pick, or an empty string when cancelled.
QString pickFromRegistry(QWidget *parent, const QString &current);

}   // namespace visivo::colourmap
