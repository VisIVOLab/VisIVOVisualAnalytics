#ifndef AnnotationStyleDefaults_h
#define AnnotationStyleDefaults_h

// AnnotationStyleDefaults.h
// The style a new annotation starts with: the last one the user set in Annotation
// Properties, kept in the same Settings.ini the region default style is (#949). Read where a
// window places an annotation and written where one is edited; a plain QSettings, as
// RegionStyleDefaults.h does, since Settings is made once by the main window.

#include "AnnotationStyle.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonDocument>
#include <QSettings>

namespace visivo::annot {

inline QString settingsFile()
{
    return QDir(QDir::home().absoluteFilePath(QCoreApplication::applicationName()))
            .absoluteFilePath(QStringLiteral("Settings.ini"));
}

inline AnnotationStyle loadLastAnnotationStyle()
{
    const QSettings raw(settingsFile(), QSettings::IniFormat);
    const QByteArray text = raw.value(QStringLiteral("annotations/lastStyle")).toString().toUtf8();
    return fromJson(QJsonDocument::fromJson(text).object());
}

inline void saveLastAnnotationStyle(const AnnotationStyle &style)
{
    QSettings raw(settingsFile(), QSettings::IniFormat);
    raw.setValue(QStringLiteral("annotations/lastStyle"),
                 QString::fromUtf8(QJsonDocument(toJson(style)).toJson(QJsonDocument::Compact)));
}

}   // namespace visivo::annot

#endif   // AnnotationStyleDefaults_h
