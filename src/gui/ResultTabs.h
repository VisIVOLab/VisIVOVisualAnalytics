#pragma once
// ResultTabs.h
// The products of a viewer whose result lives as a tab of its Results row (#1005): a power
// spectrum, an LTE run, the channel maps, an image-fit table, a SED, a diagnostics plot... Each
// product is bound to the key of its tab and to a function that builds the plot again from what
// the window kept, so the Session Data row of the product can show it (select the tab), put it
// away (park it), or reopen it after the tab's X deleted it, and Remove closes the tab. One
// helper for every viewer, so no window keeps its own copy of this bookkeeping.

#include "ResultPlotRow.h"

#include <QHash>
#include <QPointer>
#include <QString>

#include <functional>

class ResultTabs
{
public:
    /// The row the tabs are in (set once the window has built it).
    void setRow(ResultPlotRow *row) { m_row = row; }
    ResultPlotRow *row() const { return m_row; }

    /// Bind @p productId to @p key; @p recreate builds the plot again and adds it to the row
    /// under the same key.
    void bind(const QString &productId, const QString &key, std::function<void()> recreate);
    bool owns(const QString &productId) const { return m_bound.contains(productId); }
    QString keyOf(const QString &productId) const { return m_bound.value(productId).key; }

    /// Its tab is open.
    bool shown(const QString &productId) const;
    /// Select its tab, bring it back from where it was put away, or build it again.
    void show(const QString &productId);
    /// Put it away without deleting it (the box of the Session Data row).
    void hide(const QString &productId);
    /// The product is removed: its tab closes and what it held is freed.
    void forget(const QString &productId);

private:
    struct Binding
    {
        QString key;
        std::function<void()> recreate;
    };
    QHash<QString, Binding> m_bound;
    QPointer<ResultPlotRow> m_row;
};
