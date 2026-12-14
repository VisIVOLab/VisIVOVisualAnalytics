#pragma once

// ImagePanelChrome — what stands over each panel of the image window (issue #48): the
// header the panes of the cube and the particle window have (active dot, title that is a
// dropdown, qualifier, maximise), the active panel's brand-blue border, and the host
// of the panel's own colour bar. The image window's panels are viewports of ONE render
// window, so PaneGrid, whose slots are widgets that hold a view, cannot host them; the
// header and the look are PaneGrid's (PaneGrid::makeHeader, styleChrome) so a panel reads
// like a pane. Everything here is a child of the render widget, placed from the pure
// geometry of ImagePanels.h; the window keeps what the panels show.

#include "ImagePanels.h"

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QSize>
#include <QStringList>

#include <array>
#include <vector>

class QFrame;
class QLabel;
class QMenu;
class QToolButton;
class QWidget;

class ImagePanelChrome : public QObject
{
    Q_OBJECT
public:
    static constexpr int kMaxPanels = 4;

    /// @p view is the render widget the chrome stands over.
    explicit ImagePanelChrome(QWidget *view, QObject *parent = nullptr);

    /// Panels 0..count-1 may be shown (made when first needed); the others, and all of
    /// them with 0, are hidden.
    void setCount(int count);
    /// Where panel @p panel's whole frame (header and body) is, in pixels of the view; an
    /// empty rectangle hides it (a panel that is not on screen while another is maximised).
    void place(int panel, const visivo::panels::PxRect &frame);
    /// The widget that holds the panel's colour bar, over the body of its frame: the bar
    /// stands at its right edge. Null for a panel that has not been made.
    QWidget *barHost(int panel) const;

    /// What the view shows where no panel draws (the headers' rows, the bar gutters, the gaps
    /// between panels): the render window leaves those pixels as they were, so a widget over
    /// all of the view but the panels' plots paints them in @p background (the renderers').
    /// @p plots are the plots' areas in pixels of the view.
    void setPlots(const std::vector<visivo::panels::PxRect> &plots, const QColor &background);

    /// The layers a title dropdown offers, in list order.
    void setLayerNames(const QStringList &names);
    /// What panel @p panel says: the layer's name (@p row is its row, -1 for none, ticked in
    /// the dropdown), the unit beside it, whether it fills the view (the button restores) and
    /// whether it is popped out to a window of its own (the pop-out button then docks it back,
    /// and a note over its plot says where it went).
    void setPanel(int panel, const QString &title, const QString &qualifier, int row,
                  bool maximised, bool detached = false);
    /// The panel the Inspector edits: brand-blue border and dot.
    void setActive(int panel);

signals:
    /// A press on a header: the window makes that panel active.
    void panelPressed(int panel);
    /// The dropdown picked layer @p row for panel @p panel.
    void layerPicked(int panel, int row);
    /// The maximise or restore button.
    void maximiseToggled(int panel);
    /// The pop-out button: the window pops the panel out, or docks it back.
    void detachToggled(int panel);

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Panel
    {
        QPointer<QWidget> barHost;
        QPointer<QFrame> frame;
        QPointer<QWidget> header;
        QPointer<QLabel> dot;
        QPointer<QToolButton> title;
        QPointer<QLabel> qualifier;
        QPointer<QToolButton> maxBtn;
        QPointer<QToolButton> detachBtn;
        QPointer<QLabel> note;   ///< over the plot of a popped-out panel: where it went
        QPointer<QMenu> menu;
        int row{ -1 };
        bool detached{ false };
        bool shown{ false };
        visivo::panels::PxRect placed;   ///< where it stands while shown
    };
    void make(int panel);
    void restyle(int panel);

    QPointer<QWidget> m_view;
    QPointer<QWidget> m_backdrop;
    std::vector<visivo::panels::PxRect> m_plots;
    QSize m_plotsFor;
    QColor m_backdropColour;   ///< the colour last put in the backdrop's style sheet
    std::array<Panel, kMaxPanels> m_panels;
    QStringList m_layerNames;
    int m_count{ 0 };
    int m_active{ 0 };
};
