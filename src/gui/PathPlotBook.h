#ifndef PATHPLOTBOOK_H
#define PATHPLOTBOOK_H
// PathPlotBook.h
// Which plot window shows which path's profile, and which Session Data row it
// belongs to (issue #494). Header-only and generic over the plot widget, so
// the rules can be tested without the backend or the plotting library.
//
// The rules:
//   * one plot per path: a new one replaces the old;
//   * a path deleted from the list takes its PLOT with it, but not its Session
//     Data row: the row is the record of a measurement, as a region's statistics
//     row is, and its origin puts the path back;
//   * removing the ROW closes the plot that shows its numbers (only that
//     row's: an older row of the same path leaves the newer plot alone), so
//     nothing of it stays on screen or in memory.

#include <QHash>
#include <QPointer>
#include <QString>

#include <set>

template <class Plot>
class PathPlotBook
{
public:
    /// The plot of path @p regionId. A plot already there is closed.
    void adopt(int regionId, Plot *plot)
    {
        if (QPointer<Plot> old = m_plots.take(regionId))
            old->close();
        m_plots.insert(regionId, plot);
        m_product.remove(regionId);
    }

    /// The numbers of path @p regionId's plot were kept as Session Data row @p productId.
    void keptAs(int regionId, const QString &productId)
    {
        if (!productId.isEmpty() && m_plots.contains(regionId))
            m_product.insert(regionId, productId);
    }

    /// Close the plots of paths that are not in @p liveRegionIds any more.
    void closeExcept(const std::set<int> &liveRegionIds)
    {
        for (auto it = m_plots.begin(); it != m_plots.end();) {
            if (it.value() && liveRegionIds.count(it.key()) != 0) {
                ++it;
                continue;
            }
            if (it.value())
                it.value()->close();   // WA_DeleteOnClose: the arrays go with the window
            m_product.remove(it.key());
            it = m_plots.erase(it);
        }
    }

    /// Row @p productId was removed from Session Data: its plot goes with it.
    void forgetProduct(const QString &productId)
    {
        for (auto it = m_product.begin(); it != m_product.end();) {
            if (it.value() != productId) {
                ++it;
                continue;
            }
            if (QPointer<Plot> plot = m_plots.take(it.key()))
                plot->close();
            it = m_product.erase(it);
        }
    }

    /// Is a plot still open for path @p regionId?
    bool hasPlot(int regionId) const { return !m_plots.value(regionId).isNull(); }

private:
    QHash<int, QPointer<Plot>> m_plots;   ///< by region id
    QHash<int, QString> m_product;        ///< region id -> the row its plot belongs to
};

#endif // PATHPLOTBOOK_H
