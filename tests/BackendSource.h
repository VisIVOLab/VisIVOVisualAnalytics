#pragma once
// BackendSource.h
// The backend's own source, read by the client's tests that pin a request the
// client records or sends to the route's model: a field renamed on one side
// fails the C++ suite instead of the first user to replay a recipe.

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace backendsource {

/// backend/app/<relative>, or empty when it cannot be read.
inline QString read(const QString &relative)
{
    QFile f(QString::fromUtf8(VISIVO_REPO_ROOT) + QStringLiteral("/backend/app/") + relative);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.readAll());
}

/// The fields of `class <name>(BaseModel):` in a router: one `name: type` per
/// line at four spaces of indent, up to the next blank-line-separated block.
inline QSet<QString> requestModelFields(const QString &relative, const QString &className)
{
    const QString src = read(relative);
    // The fields the class itself declares: a model may extend another one
    // (the spectral-axis fields of issue #496 come from SpectralChoice).
    const QRegularExpressionMatch declared =
            QRegularExpression(QStringLiteral("^class %1\\(\\w+\\):").arg(className),
                               QRegularExpression::MultilineOption)
                    .match(src);
    const qsizetype start = declared.hasMatch() ? declared.capturedStart() : -1;
    if (start < 0)
        return {};
    const qsizetype end = src.indexOf(QStringLiteral("\n\n\n"), start);
    const QString body = src.mid(start, end > start ? end - start : -1);
    QSet<QString> fields;
    static const QRegularExpression field(QStringLiteral("^    (\\w+): "),
                                          QRegularExpression::MultilineOption);
    for (auto it = field.globalMatch(body); it.hasNext();)
        fields.insert(it.next().captured(1));
    return fields;
}

inline QSet<QString> keysOf(const QVariantMap &map)
{
    QSet<QString> keys;
    for (const QString &k : map.keys())
        keys.insert(k);
    return keys;
}

inline QString joined(const QSet<QString> &set)
{
    return QStringList(set.begin(), set.end()).join(QStringLiteral(", "));
}

}   // namespace backendsource
