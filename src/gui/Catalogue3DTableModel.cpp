#include "Catalogue3DTableModel.h"

#include <cmath>

Catalogue3DTableModel::Catalogue3DTableModel(QObject *parent) : QAbstractTableModel(parent) {}

void Catalogue3DTableModel::setCatalogue(const SharedRows<Catalogue3DEntry> *newEntries,
                                         const Catalogue3DSchema *newSchema)
{
    beginResetModel();
    this->entries = newEntries;
    this->schema = newSchema;
    this->m_detected.reset();
    endResetModel();
}

const Catalogue3DTableModel::Detected &Catalogue3DTableModel::detected() const
{
    // The headers are the key: a schema that changed under the model finds its columns
    // again (comparing two lists that share their data is a pointer test).
    if (!this->m_detected || this->m_detected->headers != this->schema->headers) {
        this->m_detected = Detected{ this->schema->headers,
                                     Catalogue3DParser::detail::detectedNameField(*this->schema),
                                     Catalogue3DParser::detail::detectedMorphologyField(*this->schema),
                                     Catalogue3DParser::detail::DistanceFields(*this->schema) };
    }
    return *this->m_detected;
}

int Catalogue3DTableModel::rowCount(const QModelIndex &parent) const
{
    if (parent.isValid() || !this->entries) {
        return 0;
    }
    return static_cast<int>(this->entries->size());
}

int Catalogue3DTableModel::columnCount(const QModelIndex &parent) const
{
    if (parent.isValid()) {
        return 0;
    }
    return FixedColumnCount + (this->schema ? this->schema->headers.size() : 0);
}

QVariant Catalogue3DTableModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || !this->entries || !this->schema || index.row() < 0
        || index.row() >= static_cast<int>(this->entries->size())) {
        return {};
    }

    const Catalogue3DEntry &entry = this->entries->at(static_cast<std::size_t>(index.row()));
    if (role == Qt::TextAlignmentRole) {
        return static_cast<int>((index.column() < 2 || index.column() >= FixedColumnCount)
                                        ? (Qt::AlignLeft | Qt::AlignVCenter)
                                                    : (Qt::AlignRight | Qt::AlignVCenter));
    }
    if (role != Qt::DisplayRole) {
        return {};
    }

    switch (index.column()) {
    case NameColumn:
        return Catalogue3DParser::detail::entryDisplayName(entry, *this->schema,
                                                           this->detected().name);
    case TypeColumn:
        return Catalogue3DParser::detail::entryMorphology(entry, *this->schema,
                                                          this->detected().morphology);
    case RaColumn:
        // A catalogue given as X/Y/Z has no sky position: nothing, not 0.0000.
        return std::isfinite(entry.raDeg) ? QVariant(QString::number(entry.raDeg, 'f', 4))
                                          : QVariant(QStringLiteral("—"));
    case DecColumn:
        return std::isfinite(entry.decDeg) ? QVariant(QString::number(entry.decDeg, 'f', 4))
                                           : QVariant(QStringLiteral("—"));
    case DistanceColumn: {
        // On the sky sphere (a catalogue of positions only) the radius is not
        // a distance (issue #265): none is shown.
        const auto d = Catalogue3DParser::detail::entryDistance(entry, *this->schema,
                                                                this->detected().distance);
        if (d.origin == Catalogue3DParser::detail::DistanceOrigin::SkySphere)
            return QStringLiteral("—");
        return QString::number(d.mpc, 'f', 1);
    }
    case XColumn:
        return QString::number(entry.sceneX, 'f', 3);
    case YColumn:
        return QString::number(entry.sceneY, 'f', 3);
    case ZColumn:
        return QString::number(entry.sceneZ, 'f', 3);
    default:
        break;
    }

    const int rawColumn = index.column() - FixedColumnCount;
    if (!this->schema || rawColumn < 0 || rawColumn >= this->schema->headers.size()) {
        return {};
    }
    if (rawColumn >= 0 && rawColumn < entry.fields.size()) {
        const QVariant &value = entry.fields.at(rawColumn);
        // "Missing" and -9999 are the archive's way of saying there is no value:
        // shown as such, not as a number that looks like one. The schema's types
        // are "int", "float", "string" and "bool" (backend field typing). In a
        // text column only the archive's own word is masked ("NA" can be a
        // name), and -9999 in a position column is a position.
        const QString &type = this->schema->fields[static_cast<std::size_t>(rawColumn)].type;
        const bool numeric = type == QLatin1String("float") || type == QLatin1String("int");
        bool missing = Catalogue3DParser::detail::isMissingValue(value);
        if (missing && numeric && !value.isNull()) {
            // A -9999 only: NaN is a gap wherever it is.
            missing = !(value.toDouble() == -9999.0
                        && Catalogue3DParser::detail::isPositionField(
                                *this->schema, this->schema->headers.at(rawColumn)));
        } else if (missing && !numeric) {
            missing = value.metaType().id() == QMetaType::QString
                    && QStringView(value.toString()).trimmed().compare(
                               u"missing", Qt::CaseInsensitive) == 0;
        }
        return missing ? QVariant(QStringLiteral("—")) : value;
    }
    return {};
}

QVariant Catalogue3DTableModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    // Rows are numbered as in the original table (from 1, as the status line
    // and TOPCAT count them), not by their place among the rows loaded here:
    // a filtered, sampled or paged-in subset skips numbers.
    if (orientation == Qt::Vertical && role == Qt::DisplayRole && this->entries && section >= 0
        && section < static_cast<int>(this->entries->size())) {
        const qint64 row = this->entries->at(static_cast<std::size_t>(section)).sourceRow;
        return row >= 0 ? QVariant(row + 1) : QVariant(section + 1);
    }
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return QAbstractTableModel::headerData(section, orientation, role);
    }

    switch (section) {
    case NameColumn:
        return QStringLiteral("Name");
    case TypeColumn:
        return QStringLiteral("Type");
    case RaColumn:
        return QStringLiteral("RA");
    case DecColumn:
        return QStringLiteral("Dec");
    case DistanceColumn:
        return QStringLiteral("Distance");
    case XColumn:
        return QStringLiteral("X");
    case YColumn:
        return QStringLiteral("Y");
    case ZColumn:
        return QStringLiteral("Z");
    default:
        break;
    }

    const int rawColumn = section - FixedColumnCount;
    if (this->schema && rawColumn >= 0 && rawColumn < this->schema->headers.size()) {
        return this->schema->headers.at(rawColumn);
    }
    return {};
}
