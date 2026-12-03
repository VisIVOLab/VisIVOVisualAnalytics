#pragma once

// TypedPath.h
// What the remote file browser does with a path typed in its box (issue #723).
// The backend lists folders only, and answers "Directory not found" for a file
// path exactly as for a missing folder (it must not tell which paths exist), so
// a path to a file typed or pasted ended in an error box. The browser splits it:
// the folder to list and the name to pick in it.
//
// No widgets: tests/test_typed_path.cpp.

#include <QString>

namespace visivo {

struct TypedPath
{
    QString directory;   ///< what to list ("/" for a name at the root)
    QString name;        ///< the last component; empty for a path that ends in a separator
};

/// Splits at the last '/' (or '\\', for a backend on Windows); surrounding
/// blanks and quotes (a path copied from a shell or a file manager) are dropped.
inline TypedPath splitTypedPath(const QString &typed)
{
    QString path = typed.trimmed();
    if (path.size() >= 2
        && ((path.startsWith(u'"') && path.endsWith(u'"'))
            || (path.startsWith(u'\'') && path.endsWith(u'\''))))
        path = path.mid(1, path.size() - 2).trimmed();
    const qsizetype cut = std::max(path.lastIndexOf(u'/'), path.lastIndexOf(u'\\'));
    if (cut < 0)
        return { QString(), path };
    TypedPath out;
    out.name = path.mid(cut + 1);
    out.directory = cut == 0 ? path.left(1) : path.left(cut);
    return out;
}

/// The text the browser lists first: the typed path as typed (a folder), after the
/// quotes a shell adds are dropped.
inline QString cleanedTypedPath(const QString &typed)
{
    QString path = typed.trimmed();
    if (path.size() >= 2
        && ((path.startsWith(u'"') && path.endsWith(u'"'))
            || (path.startsWith(u'\'') && path.endsWith(u'\''))))
        path = path.mid(1, path.size() - 2).trimmed();
    return path;
}

}   // namespace visivo
