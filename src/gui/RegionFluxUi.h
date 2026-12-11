#ifndef REGION_FLUX_UI_H
#define REGION_FLUX_UI_H
// RegionFluxUi.h
// The distance an HI mass of a region is computed at (issue #401), shared by
// the cube and image viewers and kept between sessions. It is typed in the
// Parameters tab of the Inspector (HiMassBlock, Tools ▸ Regions ▸ HI Mass).

#include "RegionFlux.h"

#include <QSettings>
#include <QString>

namespace visivo::flux {

inline QString hiDistanceSettingsKey()
{
    return QStringLiteral("regionFlux/hiDistance");
}

/// The distance set in the Parameters tab; not ok when none is.
inline TypedDistance storedHiDistance()
{
    return parseDistance(QSettings().value(hiDistanceSettingsKey()).toString());
}

/// Keep @p text ("25", "25 Mpc", "z=0.0046") as the distance; empty clears it. The caller
/// has checked it parses.
inline void storeHiDistance(const QString &text)
{
    if (text.trimmed().isEmpty())
        QSettings().remove(hiDistanceSettingsKey());
    else
        QSettings().setValue(hiDistanceSettingsKey(), text.trimmed());
}

} // namespace visivo::flux

#endif // REGION_FLUX_UI_H
