#pragma once
// ResultPlotRow.h
// The full-width row under the image of an image window that holds its result plots (#862):
// the row / column profile, the profile along a path, the pixel histogram, an extracted
// spectrum, a power spectrum. Each plot is a tab; a tab can be popped out into a floating
// window and docked back; closing a tab deletes its plot, so what it held is freed.
//
// The row is the cube window's spectrum row (#843) in the chrome it shares with every pane
// (PaneGrid::makeHeader / styleChrome), in a vertical splitter under the view, with the same
// height rule (SpectrumRowModel.h: a quarter by default, never under 150 px nor over 60 %, a
// drag remembered as a share). What differs is the content: not spectra of one cube but any
// widget that used to open a window of its own.

#include "ResultPlotRowModel.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QAction;
class QFrame;
class QMenu;
class QSplitter;
class QTabWidget;
class QToolButton;
class QWidget;

class ResultPlotRow : public QObject
{
    Q_OBJECT
public:
    /// Name of the dynamic property a hosted plot carries: the plot is shown by its host (a
    /// tab or a floating window), so it must not show() or raise() itself when it is updated.
    static constexpr const char *kHostedProperty = "resultRowHosted";
    /// A plot with this property set is put away (parkKey), not deleted, by its tab's X or
    /// Close: it holds what the user built on it, and its Session Data row reopens it.
    static constexpr const char *kParkOnCloseProperty = "resultRowParkOnClose";

    /// The row goes last into @p outer, a vertical splitter whose first widget is the view.
    /// Floating windows are children of @p floatParent, so they close with it.
    ResultPlotRow(QSplitter *outer, QWidget *floatParent);
    ~ResultPlotRow() override;

    /// Take @p plot into a tab named @p title (made unique among the open plots). A plot
    /// already open under the same non-empty @p key is closed and replaced: one plot per
    /// subject. The row owns @p plot from here: it clears its window flag, deletes it when
    /// closed. Selects the tab and opens the row.
    void addPlot(QWidget *plot, const QString &title, const QString &key = {});

    /// The look of the row's tabs, for another row of plots that is tabbed the same way (the cube
    /// window's spectrum row): document mode, closable, @p movable or not.
    static void styleTabs(QTabWidget *tabs, bool movable);

    /// The open plot of @p key, or null.
    QWidget *plotForKey(const QString &key) const;
    /// The plot whose tab is selected, or null when none is docked.
    QWidget *currentPlot() const;
    bool contains(const QWidget *plot) const;
    bool isFloating(const QWidget *plot) const;
    int count() const;

    /// Show @p plot: select its tab (docked) or bring its window forward (floating).
    void raisePlot(QWidget *plot);
    /// Close @p plot: it is deleted, with whatever it held.
    void closePlot(QWidget *plot);
    /// The tab's X or Close: closePlot, or parkKey for a plot that asks to be kept.
    void closeByUser(QWidget *plot);
    void closeKey(const QString &key);
    /// Put the plot of @p key away without deleting it (#883): its tab or window goes, its
    /// curves, zoom and fits stay in a hidden holder, and the row counts it as closed. False
    /// when none is open under that key.
    bool parkKey(const QString &key);
    /// Bring a parked plot back as it was; false when none is parked under @p key. closeKey
    /// and closeAll delete a parked plot too.
    bool restoreKey(const QString &key);
    /// A plot of @p key is put away (parkKey) and can be restored.
    bool isParked(const QString &key) const { return parkedPlot(key) != nullptr; }
    QWidget *parkedPlot(const QString &key) const;
    void closeAll();

    /// Pop @p plot out into its own window / put it back in the row.
    void detach(QWidget *plot);
    void dock(QWidget *plot);

    /// The plots the window can open, listed in the Results menu below the open ones (#883).
    /// Asked each time the menu opens, so what it says is what the window can do now.
    void setOfferProvider(std::function<QList<visivo::resultrow::PlotOffer>()> provider);
    /// The keys of the plots open now, docked or floating.
    QStringList openKeys() const;
    /// Add @p offers to @p menu: each is an action that opens its plot, or a greyed one that
    /// says why it cannot. The cube window's spectrum row uses the same.
    /// Why @p action cannot be used now: empty while it is enabled, else the reason its gate
    /// wrote as its tooltip (CommandGate::applyGate), or @p fallback when it has none.
    static QString reasonOf(const QAction *action, const QString &fallback);
    static void addOfferActions(QMenu *menu, const QList<visivo::resultrow::PlotOffer> &offers);

    /// How the plots of a tab that holds several are arranged (a button in the row's bar, kept
    /// in QSettings); Auto until the user chooses.
    visivo::resultrow::Arrangement arrangement() const { return m_arrangement; }
    void setArrangement(visivo::resultrow::Arrangement a);

    /// The tab's name, when the plot's subject changed.
    void setPlotTitle(QWidget *plot, const QString &title);

    QWidget *frame() const;

signals:
    /// The number of plots, docked or floating, changed.
    void countChanged(int count);
    /// The tab on show changed (a null plot when none is docked): what a tab measures only
    /// while it is read (the cube's region statistics) is measured now.
    void currentPlotChanged(QWidget *plot);

private:
    struct Entry
    {
        QPointer<QWidget> plot;
        QPointer<QWidget> window;   ///< the floating window while popped out
        QString key;
        QString title;
    };
    Entry *find(const QWidget *plot);
    const Entry *find(const QWidget *plot) const;
    void purge();
    void syncChrome();
    void applyHeight();
    void updateMinimumHeight(bool onlyIfChanged = false);
    /// Give every tab that holds several plots its arrangement: the user's choice, or the shape
    /// of the place it is in (the row, or its window).
    void applyArrangement();
    void syncArrangeButton();
    /// Stacked or not for a tab in @p place, from the user's choice or the place's shape.
    bool stackedAt(const QWidget *place) const;
    QStringList openTitles() const;
    bool eventFilter(QObject *watched, QEvent *event) override;

    QPointer<QSplitter> m_outer;
    QPointer<QWidget> m_floatParent;
    QPointer<QFrame> m_frame;
    QPointer<QWidget> m_header;
    QPointer<QTabWidget> m_tabs;
    QPointer<QToolButton> m_detachBtn;
    QPointer<QToolButton> m_titleBtn;
    QPointer<QToolButton> m_arrangeBtn;   ///< "Stacked": shown while the open tab has several plots
    std::function<QList<visivo::resultrow::PlotOffer>()> m_offers;
    bool m_arrangePending{ false };   ///< a pass after a resize is queued
    visivo::resultrow::Arrangement m_arrangement{ visivo::resultrow::Arrangement::Auto };
    QList<Entry> m_entries;
    struct Parked
    {
        QPointer<QWidget> plot;
        QString title;
    };
    QHash<QString, Parked> m_parked;   ///< by key: plots put away, not deleted
    void dropParked(const QString &key);
    double m_fraction{ 0.25 };
    QByteArray m_floatGeometry;   ///< where the last floating window was left
    bool m_applyingHeight{ false };
    int m_minHeight;   ///< the floor of the row's height: the common one or what the open tab needs
};
