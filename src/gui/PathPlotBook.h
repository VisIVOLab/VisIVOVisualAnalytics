#ifndef PATHPLOTBOOK_H
#define PATHPLOTBOOK_H
// PathPlotBook.h
// Which plot window shows which path's profile, and which Session Data row it
// belongs to (issue #494). Header-only and generic over the plot widget, so
// the rules can be tested without the backend or the plotting library.
//
// The rules:
//   * one plot per path: a new one replaces the old;
//   * a path deleted from the list takes its PLOT with it;
//   * removing the ROW closes the plot that shows its numbers (only that
//     row's: an older row of the same path leaves the newer plot alone), so
//     nothing of it stays on screen or in memory;
//   * a deleted path also takes every row kept from it (a cube keeps one row
//     per measurement), so nothing of a path that is gone stays in Session
//     Data or in memory; Undo of the deletion brings the path back, not its
//     plot or rows: measuring it again gives them anew;
//   * an answer that comes after its path was deleted (even if Undo brought the path
//     back) or after the row of its plot was removed is dropped: runs carry a
//     ticket (ticket / current) that deletion and row removal spend;
//   * a path whose geometry is edited while its plot is open is read again
//     (movedPaths), so the plot never shows a path that is not on the image.

#include "RegionModel.h"

#include <QHash>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>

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
        if (productId.isEmpty() || !m_plots.contains(regionId))
            return;
        m_product.insert(regionId, productId);
        QStringList &rows = m_rows[regionId];
        if (!rows.contains(productId))
            rows << productId;
    }

    /// The rows kept from path @p regionId (all its measurements), taken out of
    /// the book: the caller removes them from Session Data. The plot stays.
    QStringList takeRows(int regionId)
    {
        m_product.remove(regionId);
        return m_rows.take(regionId);
    }

    /// Close the plots of paths that are not in @p liveRegionIds any more.
    /// Returns the Session Data rows kept from those paths, for the caller to
    /// remove (and so free).
    QStringList closeExcept(const std::set<int> &liveRegionIds)
    {
        QStringList gone;
        for (auto it = m_plots.begin(); it != m_plots.end();) {
            // A live path keeps its entry (and rows) even when the user closed its plot window.
            if (liveRegionIds.count(it.key()) != 0) {
                ++it;
                continue;
            }
            if (it.value())
                it.value()->close();   // WA_DeleteOnClose: the arrays go with the window
            gone << takeRows(it.key());
            m_asked.remove(it.key());
            it = m_plots.erase(it);
        }
        // A run still reading a deleted path must not bring its plot or row back,
        // not even when the path returns by Undo before the answer comes.
        for (auto it = m_generation.begin(); it != m_generation.end(); ++it)
            if (liveRegionIds.count(it.key()) == 0) {
                ++it.value();
                m_asked.remove(it.key());
            }
        // Rows of a path whose plot entry is already gone (its newest row was
        // removed first): a deleted path must never leave a row behind.
        for (auto it = m_rows.begin(); it != m_rows.end();) {
            if (liveRegionIds.count(it.key()) != 0) {
                ++it;
                continue;
            }
            gone << it.value();
            m_product.remove(it.key());
            it = m_rows.erase(it);
        }
        return gone;
    }

    /// Row @p productId was removed from Session Data: its plot goes with it.
    void forgetProduct(const QString &productId)
    {
        for (auto it = m_rows.begin(); it != m_rows.end(); ++it)
            it.value().removeAll(productId);
        for (auto it = m_product.begin(); it != m_product.end();) {
            if (it.value() != productId) {
                ++it;
                continue;
            }
            if (QPointer<Plot> plot = m_plots.take(it.key()))
                plot->close();
            m_asked.remove(it.key());
            // The plot and row that a run in flight would replace are gone: the
            // user removed them, so its answer is not wanted.
            invalidate(it.key());
            it = m_product.erase(it);
        }
    }

    /// A run for path @p regionId starts: the ticket it must show to be heard.
    int ticket(int regionId) { return ++m_generation[regionId]; }
    /// Is run @p run of path @p regionId still the newest, and the path not deleted or
    /// its row removed since? An answer without a current ticket is dropped.
    bool current(int regionId, int run) const { return m_generation.value(regionId) == run; }
    /// Drop every answer still on its way for path @p regionId.
    void invalidate(int regionId)
    {
        auto it = m_generation.find(regionId);
        if (it != m_generation.end())
            ++it.value();
    }

    /// The profile of @p path was asked for (its plot, if any, shows or will show it).
    void asked(const visivo::regions::Region &path) { m_asked.insert(path.id, path); }

    /// The paths with an open plot whose geometry in the list (@p find returns
    /// it, or null) is no longer the one last asked for: their profile is out
    /// of date. Each is returned in its present geometry.
    template <class Find>
    QList<visivo::regions::Region> movedPaths(Find find) const
    {
        QList<visivo::regions::Region> moved;
        for (auto it = m_asked.cbegin(); it != m_asked.cend(); ++it) {
            if (!hasPlot(it.key()))
                continue;
            const visivo::regions::Region *now = find(it.key());
            if (now && !visivo::regions::sameGeometry(*now, it.value()))
                moved << *now;
        }
        return moved;
    }

    /// Is a plot still open for path @p regionId?
    bool hasPlot(int regionId) const { return !m_plots.value(regionId).isNull(); }

private:
    QHash<int, QPointer<Plot>> m_plots;   ///< by region id
    QHash<int, QString> m_product;        ///< region id -> the row its plot belongs to
    QHash<int, int> m_generation;         ///< region id -> newest run (never reset: tickets stay unique)
    QHash<int, QStringList> m_rows;       ///< region id -> every row kept from it
    QHash<int, visivo::regions::Region> m_asked;   ///< region id -> the path last asked for
};

#endif // PATHPLOTBOOK_H
