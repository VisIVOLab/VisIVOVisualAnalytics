#ifndef MeasurementStyleDefaults_h
#define MeasurementStyleDefaults_h

// MeasurementStyleDefaults.h
// The style a new ruler or angle starts with: the last one the user set in Measurement
// Properties (#964), kept in the same Settings.ini as the annotation one
// (AnnotationStyleDefaults.h, whose settingsFile() this uses).

#include "AnnotationStyleDefaults.h"
#include "MeasurementStyle.h"

#include <QJsonDocument>
#include <QSettings>

namespace visivo::meas {

inline MeasurementStyle loadLastMeasurementStyle()
{
    const QSettings raw(visivo::annot::settingsFile(), QSettings::IniFormat);
    const QByteArray text = raw.value(QStringLiteral("measurements/lastStyle")).toString().toUtf8();
    return fromJson(QJsonDocument::fromJson(text).object());
}

inline void saveLastMeasurementStyle(const MeasurementStyle &style)
{
    QSettings raw(visivo::annot::settingsFile(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("measurements/lastStyle"),
                 QString::fromUtf8(QJsonDocument(toJson(style)).toJson(QJsonDocument::Compact)));
}

}   // namespace visivo::meas

#endif   // MeasurementStyleDefaults_h
