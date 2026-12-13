#ifndef RgbToolBlock_h
#define RgbToolBlock_h

// RgbToolBlock.h
// The parameters of "Colour by wavelength" (ex "Make RGB Composite", issues #45,
// #685, #881) as a block of the right Inspector, built on ToolParamBlock like the
// other image-window tools: the layers to colour, ticked and dragged into colour
// order, and Apply. It holds no blend logic: Apply reports the ticked rows in
// list order (the first is red, then green and blue, or red through blue by hue)
// and the rows left out, and the window gives each its colour map; the Blend
// mode that is already on sums them. Images are added with "+ Add layer…" of the
// layer list, not here.
//
// The list follows the window's layer list while the block is open: a removed
// layer leaves, a renamed one is renamed, a layer added joins ticked; the user's
// order and ticks are never rebuilt under them. Where an added layer goes: while
// the user has not dragged a row, the list stays in the longest-wavelength-first
// order it started in (the new layer is placed by its own header, when every
// layer has one); once the user has reordered it, the new layer joins at the end
// and the order is theirs.

#include "ToolParamBlock.h"

#include <QList>
#include <QPersistentModelIndex>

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
    /// @p tickedAtStart whether a layer starts ticked: the window says true for
    /// the layers that overlap the base image (an image of another field would
    /// only add an empty channel) and when it cannot tell. Asked again for a
    /// layer added while the block is open.
    RgbToolBlock(QAbstractItemModel *layers, std::function<double(int)> wavelengthOf,
                 std::function<bool(int)> tickedAtStart, QWidget *parent = nullptr);

    /// The ticked rows in list order, and the rows left out.
    void rows(std::vector<int> *chosen, std::vector<int> *left) const;

signals:
    /// Apply with at least two images ticked.
    void applyRequested(const std::vector<int> &chosen, const std::vector<int> &left);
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
    /// Fills the list from every layer, ticked as tickedAtStart says.
    void fillFromLayers();
    /// Puts the items in the longest-wavelength-first order when every layer's
    /// header gives a wavelength; otherwise leaves them where they are.
    void sortByWavelength();
    /// The same, once the event loop is back (see the .cpp for why not at once).
    void queueSort();
    /// Asks the predicate again for the layers added since, once the event loop is back
    /// (their images were not placed yet when they were added), and unticks those that
    /// turn out not to overlap the base.
    void queueTickCheck();
    static int rowOf(const QListWidgetItem *item);

    QAbstractItemModel *m_layers;
    QListWidget *m_list{ nullptr };
    std::function<double(int)> m_wavelengthOf;
    std::function<bool(int)> m_tickedAtStart;
    bool m_sortQueued{ false };
    bool m_tickCheckQueued{ false };
    QList<QPersistentModelIndex> m_ticksToCheck;   ///< layers added, their tick not yet confirmed
    bool m_userOrdered{ false };   ///< a row was dragged: the order is the user's now
    std::vector<int> m_rowsBeforeReset;   ///< each item's layer row when a reset began
};

#endif   // RgbToolBlock_h
