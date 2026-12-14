#ifndef BrightnessUnitPrefs_h
#define BrightnessUnitPrefs_h

// BrightnessUnitPrefs.h
// The brightness unit a user chose for a file (issue #582), kept in QSettings so
// the next window on that file opens in it: the cube window and the image window
// share this one rule. Remembered per file, not globally: a Jy/beam map is
// shown in mJy/beam because of the source in it, not because every file should be.
// Header-only and free of widgets so the rule is tested without a window.

#include "app/PhysicalUnits.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QSettings>
#include <QString>
#include <QUrl>

namespace visivo::units::brightnessPrefs {

struct Remembered
{
    QString fileUnit;   ///< the file's own unit when the choice was made
    QString unit;       ///< the unit shown, as the backend offered it
};

/// What identifies a file for the choice: its path on the backend that serves it. The same
/// path on another machine is another file, so the backend is part of it: this computer's
/// own backend is "local" (its port changes with every run), a remote one is its host.
/// Empty when there is no path to remember.
inline QString fileId(const QString &backendUrl, bool backendIsLocal, const QString &datasetPath)
{
    if (datasetPath.isEmpty())
        return QString();
    const QString where = backendIsLocal
            ? QStringLiteral("local")
            : QUrl(backendUrl).host().toLower();
    return where + QLatin1Char('|') + datasetPath;
}

/// The settings key of a file (see fileId): the hash of its id, so no path is written out
/// and any characters are safe.
inline QString key(const QString &datasetPath)
{
    const QByteArray hash =
            QCryptographicHash::hash(datasetPath.toUtf8(), QCryptographicHash::Sha1).toHex();
    return QStringLiteral("displayUnits/brightness/") + QString::fromLatin1(hash.left(16));
}

/// Keep @p unit for the file; the file's own unit (or none) forgets the choice.
inline void save(QSettings &settings, const QString &datasetPath, const QString &fileUnit,
                 const QString &unit)
{
    if (datasetPath.isEmpty())
        return;
    const QString k = key(datasetPath);
    if (unit.isEmpty() || unit == fileUnit) {
        settings.remove(k);
        return;
    }
    settings.setValue(k + QStringLiteral("/fileUnit"), fileUnit);
    settings.setValue(k + QStringLiteral("/unit"), unit);
}

inline Remembered load(const QSettings &settings, const QString &datasetPath)
{
    Remembered r;
    if (datasetPath.isEmpty())
        return r;
    const QString k = key(datasetPath);
    r.fileUnit = settings.value(k + QStringLiteral("/fileUnit")).toString();
    r.unit = settings.value(k + QStringLiteral("/unit")).toString();
    return r;
}

/// The option to open the file in: what was chosen, only when it was chosen for
/// the unit the file has now (a unit typed or corrected since would make the
/// factor wrong) and the backend still offers it. Null: the file's own unit.
inline const BrightnessOption *toRestore(const Remembered &remembered,
                                         const BrightnessOffers &offers)
{
    if (remembered.unit.isEmpty() || !offers.offered())
        return nullptr;
    if (remembered.fileUnit != offers.fileUnit)
        return nullptr;
    const BrightnessOption *option = offers.find(remembered.unit);
    return (option && option->scale != 1.0) ? option : nullptr;
}

/// The option a window opens in: the unit it was asked to open in (a layer made the base by
/// Remove Layer keeps the unit it was shown in, #882) when the backend offers it, else what was
/// remembered for the file. Null: the file's own unit.
inline const BrightnessOption *toOpenIn(const QString &wanted, const Remembered &remembered,
                                        const BrightnessOffers &offers)
{
    if (!wanted.isEmpty() && offers.offered()) {
        const BrightnessOption *option = offers.find(wanted);
        return (option && option->scale != 1.0) ? option : nullptr;
    }
    return toRestore(remembered, offers);
}

}   // namespace visivo::units::brightnessPrefs

#endif   // BrightnessUnitPrefs_h
