#include "ResultTabs.h"

#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"

void ResultTabs::bind(const QString &productId, const QString &key, std::function<void()> recreate)
{
    m_bound.insert(productId, Binding{ key, std::move(recreate) });
}

bool ResultTabs::shown(const QString &productId) const
{
    const auto it = m_bound.constFind(productId);
    return it != m_bound.cend() && m_row && m_row->plotForKey(it->key) != nullptr;
}

void ResultTabs::show(const QString &productId)
{
    const auto it = m_bound.constFind(productId);
    if (it == m_bound.cend() || !m_row)
        return;
    const QString key = it->key;
    const std::function<void()> recreate = it->recreate;   // the call may bind again
    QWidget *open = m_row->plotForKey(key);
    switch (visivo::resultrow::reopenStep(open != nullptr, m_row->isParked(key))) {
    case visivo::resultrow::ReopenStep::Raise:
        m_row->raisePlot(open);
        break;
    case visivo::resultrow::ReopenStep::Restore:
        m_row->restoreKey(key);
        break;
    case visivo::resultrow::ReopenStep::Recreate:
        if (recreate)
            recreate();
        break;
    }
}

void ResultTabs::hide(const QString &productId)
{
    const auto it = m_bound.constFind(productId);
    if (it != m_bound.cend() && m_row)
        m_row->parkKey(it->key);
}

void ResultTabs::forget(const QString &productId)
{
    const auto it = m_bound.constFind(productId);
    if (it == m_bound.cend())
        return;
    const QString key = it->key;
    m_bound.erase(it);
    // Rows that share a tab (the fits of one SED) keep it until the last one goes.
    for (const Binding &other : std::as_const(m_bound))
        if (other.key == key)
            return;
    if (m_row)
        m_row->closeKey(key);
}
