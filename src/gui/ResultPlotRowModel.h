#pragma once
// ResultPlotRowModel.h
// Pure rules of the image window's result-plot row (#862): the full-width row under the image
// that holds every result plot of the window (row / column profile, path profile, histogram,
// extracted spectrum, power spectrum...) as tabs that can be popped out and docked back. The
// row's chrome and height rules are the cube window's spectrum row (#843); this file keeps what
// is new: how tabs are named. Header-only, no Qt Widgets, no VTK, so the rules are unit-tested
// (TestResultPlotRow). The widget side is ResultPlotRow.cpp.

#include <QString>
#include <QStringList>

namespace visivo::resultrow {

/// A tab title that does not repeat one already open: "Histogram", "Histogram (2)", ...
/// Two profiles of different paths are told apart by the number, never merged.
inline QString uniqueTitle(const QStringList &open, const QString &wanted)
{
    const QString base = wanted.trimmed().isEmpty() ? QStringLiteral("Plot") : wanted.trimmed();
    if (!open.contains(base))
        return base;
    for (int n = 2; n < 1000; ++n) {
        const QString candidate = QStringLiteral("%1 (%2)").arg(base).arg(n);
        if (!open.contains(candidate))
            return candidate;
    }
    return base;
}

}   // namespace visivo::resultrow
