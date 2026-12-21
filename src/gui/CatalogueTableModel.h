#ifndef CatalogueTableModel_h
#define CatalogueTableModel_h

#include "CatalogueOverlayUtils.h"

#include <QAbstractItemModel>
#include <QSet>
#include <QVector>
#include <QString>
#include <QStringList>

#include <vector>

class CatalogueTableModel : public QAbstractItemModel
{
    Q_OBJECT

public:
    explicit CatalogueTableModel(QObject *parent = nullptr);

    void setEntries(const std::vector<CatalogueOverlayEntry> *entries);
    /// The sky frame the entries' positions are in ("Galactic", "FK5", …). The
    /// two sky columns are captioned from it.
    void setFrameLabel(const QString &frameLabel);
    /// The catalogue's own fields, in file order: one column each, after the
    /// ones every catalogue has. A catalogue is not eight numbers, and the
    /// fluxes and flags beside them are usually why it was opened.
    void setExtraFields(const QStringList &fields);
    /// The sources the user hid (#950), owned by the overlay: their rows stay, greyed, so
    /// they can be brought back. Null when none are. Call hiddenEntriesChanged() after the
    /// set changes.
    void setHiddenEntries(const QSet<int> *hidden);
    void hiddenEntriesChanged();
    /// The sources the window has chosen (empty for none): the one picked by a plain click and
    /// the ones picked together with Cmd-click, exactly the sources ringed on the picture. Their
    /// rows are drawn with a cyan tint and bold text, whether or not the table has the focus
    /// (#1019). The selection of the view stays what Show only / Hide selected act on.
    void setChosenEntries(const QSet<int> &entries);
    const QSet<int> &chosenEntries() const { return m_chosen; }
    /// False when no source has a size: the Size and Angle columns are then not there
    /// (a point catalogue, a cross-match).
    bool hasSizeColumns() const { return m_hasSizes; }
    /// True when the catalogue actually has parent/child relations. A plain
    /// catalogue has none, and the view must then show no expander column.
    bool isGrouped() const { return m_grouped; }

    /// @p entries and, for each that heads a group, the other bands of it: what hiding or
    /// keeping a source row of a grouped catalogue acts on.
    QSet<int> withChildren(const QSet<int> &entries) const;

    /// Entry index behind a model index, or -1. The view speaks model indices,
    /// the overlay speaks entry indices; these two translate between them.
    int entryIndexFor(const QModelIndex &index) const;
    QModelIndex indexForEntry(int entryIndex) const;

    QModelIndex index(int row, int column,
                      const QModelIndex &parent = QModelIndex()) const override;
    QModelIndex parent(const QModelIndex &child) const override;
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    static constexpr int kFixedColumns = 8;   ///< the columns of a catalogue with sizes
    /// Name..Y, plus Size and Angle when some source has a size.
    int fixedColumns() const { return m_hasSizes ? kFixedColumns : kFixedColumns - 2; }

    enum class Column
    {
        Name = 0,
        Type,
        RA,
        Dec,
        X,
        Y,
        Size,
        Angle,
    };

    /// One physical source: the row shown at top level, and the other bands of
    /// the same source under it. Built only when the catalogue says which
    /// entries belong together (CatalogueOverlayEntry::groupKey); otherwise the
    /// model stays flat and behaves exactly as the table always did.
    struct Group
    {
        int representative{ -1 };
        QVector<int> children;
    };
    void rebuildGroups();

    const std::vector<CatalogueOverlayEntry> *entries{ nullptr };
    QVector<Group> m_groups;
    bool m_grouped{ false };
    QString m_frameLabel;
    QStringList m_extraFields;
    const QSet<int> *m_hidden{ nullptr };
    QSet<int> m_chosen;
    bool m_hasSizes{ true };
};

#endif
