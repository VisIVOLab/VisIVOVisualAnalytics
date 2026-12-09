#ifndef RgbToolBlock_h
#define RgbToolBlock_h

// RgbToolBlock.h
// The parameters of "Make RGB Composite" (issues #45, #685) as a block of the
// right Inspector, built on ToolParamBlock like the other image-window tools:
// the layers to combine, ticked and dragged into colour order, the Add image file
// button, and Apply. It holds no blend logic: Apply reports the ticked rows in
// list order (the first is red, then green and blue, or red through blue by hue)
// and the rows left out, and the window gives each its colour map and sums them.
//
// The list follows the window's layer list while the block is open: a layer
// added joins ticked at the end, a removed one leaves, a renamed one is renamed;
// the user's order and ticks are never rebuilt under them.

#include "ToolParamBlock.h"

#include <QSet>

#include <functional>
#include <vector>

class QAbstractItemModel;
class QListWidget;
class QListWidgetItem;
class QModelIndex;

class RgbToolBlock : public ToolParamBlock
{
    Q_OBJECT

public:
    /// @p layers the window's layer list (one row per image); @p wavelengthOf
    /// the header wavelength of a row in metres, NaN when it says none;
    /// @p alreadyTicked the rows ticked for Blend on the layer cards (all of
    /// them start ticked when none is), so this list and those ticks say one thing.
    RgbToolBlock(QAbstractItemModel *layers, std::function<double(int)> wavelengthOf,
                 const QSet<int> &alreadyTicked, QWidget *parent = nullptr);

    /// The ticked rows in list order, and the rows left out.
    void rows(std::vector<int> *chosen, std::vector<int> *left) const;

signals:
    /// Apply with at least two images ticked.
    void applyRequested(const std::vector<int> &chosen, const std::vector<int> &left);
    /// A file that is not a layer yet: it joins the list when it has loaded.
    void addImageRequested();
    /// The tool window (a window without an Inspector) was closed with its X.
    void windowClosed();

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    void addRow(int row, bool ticked);
    void onRowsInserted(const QModelIndex &, int first, int last);
    void onRowsRemoved();
    void onModelReset();
    void onDataChanged(const QModelIndex &top, const QModelIndex &bottom);
    static int rowOf(const QListWidgetItem *item);

    QAbstractItemModel *m_layers;
    QListWidget *m_list{ nullptr };
    std::vector<int> m_rowsBeforeReset;   ///< each item's layer row when a reset began
};

#endif   // RgbToolBlock_h
