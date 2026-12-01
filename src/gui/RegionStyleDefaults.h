#ifndef RegionStyleDefaults_h
#define RegionStyleDefaults_h

// RegionStyleDefaults.h
// The default style of a newly drawn region (#583), read where a window
// commits a region it has just drawn. Preferences writes it through
// Settings::setRegionDefaultStyle; the windows read the same file with a plain
// QSettings, as the other window-side settings do: Settings is made once, by
// the main window, and its constructor does more than read a file.

#include "Settings.h"
#include "RegionModel.h"

#include <QCoreApplication>
#include <QDir>
#include <QSettings>

namespace visivo::regions {

inline RegionStyle loadDefaultRegionStyle()
{
    const QString ini = QDir(QDir::home().absoluteFilePath(QCoreApplication::applicationName()))
                                .absoluteFilePath(QStringLiteral("Settings.ini"));
    const QSettings raw(ini, QSettings::IniFormat);
    return styleFromText(raw.value(Settings::regionDefaultStyleKey()).toString());
}

}   // namespace visivo::regions

#endif   // RegionStyleDefaults_h
