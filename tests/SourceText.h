#pragma once

// SourceText.h
// The text of a function of a window's source file. The windows are not built in the tests
// (they need the whole app), so a rule that lives in their wiring is read.
// VISIVO_REPO_ROOT is defined by tests/CMakeLists.txt for the targets that include this.

#include <QFile>
#include <QString>

namespace visivo::test {

/// From the definition @p signature in @p file (a path under the repository root) to the
/// closing brace at the start of a line. Empty when the file or the function is not found.
inline QString functionBody(const QString &file, const QString &signature)
{
    QFile source(QStringLiteral(VISIVO_REPO_ROOT) + QLatin1Char('/') + file);
    if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QString text = QString::fromUtf8(source.readAll());
    const qsizetype from = text.indexOf(signature);
    const qsizetype to = from < 0 ? -1 : text.indexOf(QStringLiteral("\n}\n"), from);
    return to < 0 ? QString() : text.mid(from, to - from);
}

} // namespace visivo::test
