#pragma once
// ResultPlotRowModel.h
// Pure rules of the image window's result-plot row (#862): the full-width row under the image
// that holds every result plot of the window (row / column profile, path profile, histogram,
// extracted spectrum, power spectrum...) as tabs that can be popped out and docked back. The
// row's chrome and height rules are the cube window's spectrum row (#843); this file keeps what
// is new: how tabs are named. Header-only, no Qt Widgets, no VTK, so the rules are unit-tested
// (TestResultPlotRow). The widget side is ResultPlotRow.cpp.

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>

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

/// The key of the tab that holds the statistics of region @p regionId: one tab per region, so a
/// new measurement of it replaces the tab and deleting the region closes it.
inline QString regionStatisticsKey(int regionId)
{
    return QStringLiteral("region-stats:%1").arg(regionId);
}

/// The region id in a statistics tab's key, or -1 for any other key.
inline int regionIdOfStatisticsKey(const QString &key)
{
    const QString prefix = QStringLiteral("region-stats:");
    if (!key.startsWith(prefix))
        return -1;
    bool ok = false;
    const int id = key.mid(prefix.size()).toInt(&ok);
    return ok ? id : -1;
}

/// The note a region's statistics tab carries once the region was moved or resized after the
/// measurement, or empty while the numbers are of the shape on screen. The image and the cube
/// window show the same words.
inline QString staleRegionNote(bool stale)
{
    return stale ? QStringLiteral("The region was moved or resized after this measurement: "
                                  "these numbers are of the earlier shape. Analyse it again.")
                 : QString();
}

/// Why the numbers of a region's statistics tab are not of the channel the slice shows.
enum class ChannelStale
{
    RefreshesWhenShown,    ///< another tab is on show: this one is measured when it is shown
    SurfaceUnavailable,    ///< the channel cannot be measured now (see @c reason)
};

/// The note of such a tab, channels counted from 1 as the window shows them. A tab never keeps
/// numbers of another channel without saying so.
inline QString staleChannelNote(ChannelStale why, int measuredChannel, int nowChannel,
                                const QString &reason)
{
    const QString head = QStringLiteral("These numbers are of channel %1; the slice is now at "
                                        "channel %2").arg(measuredChannel).arg(nowChannel);
    if (why == ChannelStale::RefreshesWhenShown)
        return head + QStringLiteral(". Stale: they are measured again when this tab is shown.");
    return head + QStringLiteral(" and %1, so they cannot be measured again. Analyse the region "
                                 "when the slice is on screen.").arg(reason);
}

/// The key of the tab that holds a recorded result (a number result such as the noise estimate):
/// one tab per product, so running the tool again, or reopening the product from Session Data,
/// replaces or finds that tab instead of stacking a copy (#948).
inline QString resultKey(const QString &productId)
{
    return QStringLiteral("result:%1").arg(productId);
}

// ── One key per product for every result a tool opens (#1005) ───────────────

/// The key of the tab that holds a result of kind @p kind ("power-spectrum", "lte",
/// "channelmaps", "imagefit", "sed", "diagnostics", "bh-history", "object-properties",
/// "bulk-flow") of product @p productId: running the tool again, or reopening the product from
/// Session Data, finds this tab instead of opening a second one.
inline QString productTabKey(const QString &kind, const QString &productId)
{
    return kind + QLatin1Char(':') + productId;
}

/// The product id in a key made by productTabKey for @p kind, or empty for any other key.
inline QString productOfTabKey(const QString &kind, const QString &key)
{
    const QString prefix = kind + QLatin1Char(':');
    return key.startsWith(prefix) ? key.mid(prefix.size()) : QString();
}

/// The stem of the product id of an angular power spectrum of @p sourceId (the moment map it
/// was computed on; empty for a window with one image). One id per source, so computing it
/// again replaces the Session Data row and the tab instead of adding a second pair; another
/// source map has its own.
inline QString powerSpectrumStem(const QString &sourceId)
{
    return sourceId.isEmpty() ? QStringLiteral("powerspectrum")
                              : QStringLiteral("powerspectrum-") + sourceId;
}

/// What opening a product's result must do, from what the row holds for it.
enum class ReopenStep
{
    Raise,      ///< its tab is open: select it
    Restore,    ///< its tab was put away (Session Data box unticked): bring it back as it was
    Recreate,   ///< its tab was closed (its X): build the plot again from what the window kept
};

inline ReopenStep reopenStep(bool tabOpen, bool tabParked)
{
    return tabOpen ? ReopenStep::Raise : (tabParked ? ReopenStep::Restore : ReopenStep::Recreate);
}

/// Position of the plot of @p key among @p keys (one per open plot, in tab order), or -1. An
/// empty key never matches: a plot with no subject is never replaced.
inline int indexOfKey(const QStringList &keys, const QString &key)
{
    return key.isEmpty() ? -1 : static_cast<int>(keys.indexOf(key));
}

// ── What the Results menu offers (#883) ────────────────────────────────────────

/// A plot the window can open, listed in the row's menu next to the ones that are open. A plot that
/// cannot be opened now stays in the list, greyed, with the reason, so the user learns what
/// the window can do and what it waits for.
struct PlotOffer
{
    QString title;
    /// Key prefix of the plot once open (the key the window gives it, e.g. "histogram" or
    /// "power-spectrum:"): the offer is left out while such a plot is open, the menu lists it above.
    QString openKey;
    /// More than one of them may be open (extracted spectra): the offer stays.
    bool several{ false };
    /// Empty: it can be opened. Else why not, in a few words.
    QString reason;
    std::function<void()> open;

    bool possible() const { return reason.isEmpty(); }
};

/// The offers to list: those whose plot is not open (a plot that may be opened several times is
/// always offered), in the window's order.
inline QList<PlotOffer> offersToList(const QList<PlotOffer> &offers, const QStringList &openKeys)
{
    QList<PlotOffer> out;
    for (const PlotOffer &o : offers) {
        bool isOpen = false;
        if (!o.several && !o.openKey.isEmpty()) {
            for (const QString &k : openKeys)
                if (k == o.openKey || (o.openKey.endsWith(QLatin1Char(':')) && k.startsWith(o.openKey))) {
                    isOpen = true;
                    break;
                }
        }
        if (!isOpen)
            out.push_back(o);
    }
    return out;
}

/// Why the cube window's Results menu cannot open the pixel histogram now: no slice drawn yet,
/// else the reason the Tools entry is greyed (empty while it is usable).
inline QString sliceHistogramReason(bool haveSlice, const QString &gateReason)
{
    return haveSlice ? gateReason : QStringLiteral("no slice yet");
}

/// The same for "Region statistics", which is Analyse Region on the selected region.
inline QString regionStatsReason(bool regionSelected, const QString &gateReason)
{
    return regionSelected ? gateReason : QStringLiteral("select a region");
}

/// The menu text of an offer: its title, and for one that cannot be opened the reason after it.
inline QString offerText(const PlotOffer &offer)
{
    return offer.possible() ? offer.title
                            : QStringLiteral("%1 (%2)").arg(offer.title, offer.reason);
}

// ── Several plots in one tab: side by side or stacked (#883) ─────────────────

/// How the plots of a multi-plot tab are arranged. Auto is "no choice made yet": the shape of
/// the place they are in decides.
enum class Arrangement { Auto, SideBySide, Stacked };

inline QString arrangementToken(Arrangement a)
{
    return a == Arrangement::Stacked ? QStringLiteral("stacked")
                                     : (a == Arrangement::SideBySide ? QStringLiteral("side") : QString());
}

/// An unknown or empty token is no choice.
inline Arrangement arrangementFromToken(const QString &token)
{
    const QString t = token.trimmed().toLower();
    if (t == QLatin1String("stacked"))
        return Arrangement::Stacked;
    if (t == QLatin1String("side"))
        return Arrangement::SideBySide;
    return Arrangement::Auto;
}

/// Stacked or not for a tab @p width by @p height pixels. The user's choice wins; with none, a
/// place that is wide and short (the row under the image) puts them side by side and a tall one
/// (a popped-out window dragged tall) stacks them.
inline bool stackedFor(Arrangement choice, int width, int height)
{
    if (choice != Arrangement::Auto)
        return choice == Arrangement::Stacked;
    return width > 0 && height * 4 >= width * 3;
}

}   // namespace visivo::resultrow
