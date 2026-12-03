#ifndef Catalogue3DTableModel_h
#define Catalogue3DTableModel_h

#include "Catalogue3DParser.h"
#include "SharedRows.h"

#include <QAbstractTableModel>
#include <QStringList>

#include <optional>
#include <vector>

class Catalogue3DTableModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    explicit Catalogue3DTableModel(QObject *parent = nullptr);

    void setCatalogue(const SharedRows<Catalogue3DEntry> *entries, const Catalogue3DSchema *schema);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

private:
    enum Column
    {
        NameColumn = 0,
        TypeColumn,
        RaColumn,
        DecColumn,
        DistanceColumn,
        XColumn,
        YColumn,
        ZColumn,
        FixedColumnCount
    };

    /// The schema's name, morphology, redshift and distance columns, found once per set of
    /// headers: each detection maps every header, which per cell made a pane's table (#625)
    /// the slowest part of opening it.
    struct Detected
    {
        QStringList headers;
        QString name;
        QString morphology;
        Catalogue3DParser::detail::DistanceFields distance;
    };
    const Detected &detected() const;

    const SharedRows<Catalogue3DEntry> *entries{ nullptr };
    const Catalogue3DSchema *schema{ nullptr };
    mutable std::optional<Detected> m_detected;
};

#endif
