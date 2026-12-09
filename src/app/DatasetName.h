#pragma once

#include <algorithm>

// How a dataset's path is shown and named (issue #83). A field of a VisIVO
// Binary Table volume opens as a cube whose path is a reference to the field,
// "<data>.bin::vbt-field=<index>" (backend/app/volume_source.py), and a
// particle type of a Gadget snapshot as a table of points whose path is
// "<first file>::gadget-type=<type>" (issue #31, backend/app/gadget_snapshot.py),
// as a family of a RAMSES output (#549) does with
// "<output folder>::ramses-family=<family>" (backend/app/ramses_output.py):
// the viewers use any of them as a path for the backend, and show it as
// "<volume> · <field>", "<snapshot> · <particle type>", "<output> · <family>".

#include <QDir>
#include <QStringView>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QPair>
#include <QString>

namespace visivo {

inline const QString &vbtFieldSeparator()
{
    static const QString sep = QStringLiteral("::vbt-field=");
    return sep;
}

inline const QString &gadgetTypeSeparator()
{
    static const QString sep = QStringLiteral("::gadget-type=");
    return sep;
}

inline const QString &ramsesFamilySeparator()
{
    static const QString sep = QStringLiteral("::ramses-family=");
    return sep;
}

/// A dataset of a generic HDF5 file (#552, backend/app/hdf5_source.py): a volume
/// or an image, "<file>::hdf5=/group/dataset[hyperslab]", and a table (a group of
/// 1-D datasets, or a compound dataset), "<file>::hdf5-table=/group".
inline const QString &hdf5DatasetSeparator()
{
    static const QString sep = QStringLiteral("::hdf5=");
    return sep;
}

inline const QString &hdf5TableSeparator()
{
    static const QString sep = QStringLiteral("::hdf5-table=");
    return sep;
}

/// A family of a Tipsy/ChaNGa snapshot (#553, backend/app/tipsy_snapshot.py):
/// "<file>::tipsy-family=gas|dark|star".
inline const QString &tipsyFamilySeparator()
{
    static const QString sep = QStringLiteral("::tipsy-family=");
    return sep;
}

/// An array of a VTK file read as a volume, "<file>::vtk=<field>", and its points
/// as a table, "<file>::vtk-points=points" (#553, backend/app/vtk_source.py).
inline const QString &vtkVolumeSeparator()
{
    static const QString sep = QStringLiteral("::vtk=");
    return sep;
}

inline const QString &vtkPointsSeparator()
{
    static const QString sep = QStringLiteral("::vtk-points=");
    return sep;
}

/// A species of the legacy importer's XML table (#553, backend/app/xml_table.py):
/// "<file>::xml-species=<species>".
inline const QString &xmlSpeciesSeparator()
{
    static const QString sep = QStringLiteral("::xml-species=");
    return sep;
}

/// A family of a Hecuba store (#553, backend/app/hecuba_source.py):
/// "<descriptor>.hecuba::hecuba-family=gas|dark|star".
inline const QString &hecubaFamilySeparator()
{
    static const QString sep = QStringLiteral("::hecuba-family=");
    return sep;
}

/// A variable of a PLUTO output (#315, backend/app/pluto_source.py):
/// "<data file>::pluto-var=<name>".
inline const QString &plutoVariableSeparator()
{
    static const QString sep = QStringLiteral("::pluto-var=");
    return sep;
}

/// A file listed by a raw descriptor (#551, backend/app/raw_descriptor.py):
/// "<descriptor>::raw-points=<k>" and "<descriptor>::raw-grid=<k>".
inline const QString &rawPointsSeparator()
{
    static const QString sep = QStringLiteral("::raw-points=");
    return sep;
}

inline const QString &rawGridSeparator()
{
    static const QString sep = QStringLiteral("::raw-grid=");
    return sep;
}

/// A family of an output read through yt (#554, backend/app/yt_output.py):
/// "<output>::yt-family=<family>".
inline const QString &ytFamilySeparator()
{
    static const QString sep = QStringLiteral("::yt-family=");
    return sep;
}

namespace detail {
/// Where a reference's separator starts in @p path and which one it is; -1
/// for a path that is no reference.
inline int referenceAt(const QString &path, const QString **separator = nullptr)
{
    for (const QString *sep : { &vbtFieldSeparator(), &gadgetTypeSeparator(),
                                 &ramsesFamilySeparator(), &hdf5DatasetSeparator(),
                                 &hdf5TableSeparator(), &tipsyFamilySeparator(),
                                 &vtkVolumeSeparator(), &vtkPointsSeparator(),
                                 &xmlSpeciesSeparator(), &hecubaFamilySeparator(),
                                 &plutoVariableSeparator(), &rawPointsSeparator(),
                                 &rawGridSeparator(), &ytFamilySeparator() }) {
        const int at = path.lastIndexOf(*sep);
        // A raw descriptor's file is named by its place in the list: an index,
        // so a file whose own name holds the separator is not cut.
        if (at >= 0 && (sep == &rawPointsSeparator() || sep == &rawGridSeparator())) {
            const QStringView index = QStringView(path).mid(at + sep->size());
            if (index.isEmpty()
                || !std::all_of(index.begin(), index.end(),
                                [](QChar c) { return c >= u'0' && c <= u'9'; }))
                continue;
        }
        if (at >= 0) {
            if (separator)
                *separator = sep;
            return at;
        }
    }
    return -1;
}
} // namespace detail

/// The data file of a reference (a VBT field, a snapshot's particle type);
/// the path itself for any other dataset.
inline QString datasetFilePath(const QString &path)
{
    const int at = detail::referenceAt(path);
    return at < 0 ? path : path.left(at);
}

/// A reference to part of a file (a VBT field, a snapshot's particle type):
/// no file another tool could load as it is.
inline bool isFieldReference(const QString &path)
{
    return detail::referenceAt(path) >= 0;
}

/// A reference to particle type 0 of a Gadget snapshot, the gas of a run: where
/// the phase diagram of all the gas (#594) is offered before anything is open.
/// A SubFind catalogue has its FoF groups under type 0, so the backend's
/// description of the opened component has the last word.
inline bool isGadgetGasReference(const QString &path)
{
    const int at = path.lastIndexOf(gadgetTypeSeparator());
    return at >= 0 && path.mid(at + gadgetTypeSeparator().size()) == QLatin1String("0");
}

inline QHash<QString, QString> &fieldNames()
{
    static QHash<QString, QString> names;   // reference → field name (GUI thread)
    return names;
}

/// The field names of a VBT volume, or the particle types of a snapshot, as
/// the backend listed them at open: (name, reference) pairs.
inline void rememberFieldNames(const QList<QPair<QString, QString>> &fields)
{
    for (const auto &f : fields)
        fieldNames().insert(f.second, f.first);
}

/// Datasets another application sent (SAMP), staged on the backend under a
/// hashed name that means nothing to the user: path → the sender's name for
/// it (GUI thread). They are temporary copies the backend deletes later.
inline QHash<QString, QString> &receivedNames()
{
    static QHash<QString, QString> names;
    return names;
}

/// Record @p path as a received copy; @p name may be empty (a sender that
/// gave none), and then the file's name is shown.
inline void rememberReceivedName(const QString &path, const QString &name)
{
    if (!path.isEmpty())
        receivedNames().insert(path, name.trimmed());
}

inline bool isReceivedCopy(const QString &path)
{
    return receivedNames().contains(path);
}

/// What an Inspector's Path row says: the path, or for a received copy what
/// it is, then the path (elided in the middle, whole in the tooltip).
inline QString datasetPathLabel(const QString &path)
{
    return isReceivedCopy(path)
            ? QStringLiteral("temporary copy received over SAMP: %1").arg(path)
            : path;
}

/// The name a dataset is shown with: the sender's for a received copy, its
/// file name, "volume · field" or "snapshot · particle type".
inline QString datasetDisplayName(const QString &path)
{
    if (const auto it = receivedNames().constFind(path);
        it != receivedNames().constEnd() && !it.value().isEmpty())
        return it.value();
    const QString *separator = nullptr;
    const int at = detail::referenceAt(path, &separator);
    if (at < 0)
        return QFileInfo(path).fileName();
    QString volume = QFileInfo(path.left(at)).fileName();
    if (volume.endsWith(QLatin1String(".bin")))
        volume.chop(4);
    // Before the backend listed the names, the index.
    const bool named = separator == &hdf5DatasetSeparator() || separator == &hdf5TableSeparator()
            || separator == &vtkVolumeSeparator() || separator == &vtkPointsSeparator()
            || separator == &plutoVariableSeparator();
    const bool family = separator == &ramsesFamilySeparator()
            || separator == &tipsyFamilySeparator() || separator == &hecubaFamilySeparator()
            || separator == &ytFamilySeparator();
    const QString what = separator == &gadgetTypeSeparator()  ? QStringLiteral("type %1")
                         : family                             ? QStringLiteral("family %1")
                         : separator == &xmlSpeciesSeparator() ? QStringLiteral("species %1")
                         : (separator == &rawPointsSeparator() || separator == &rawGridSeparator())
                                 ? QStringLiteral("file %1")
                         : named                              ? QStringLiteral("%1")
                                                              : QStringLiteral("field %1");
    const QString field = fieldNames().value(path, what.arg(path.mid(at + separator->size())));
    return QStringLiteral("%1 · %2").arg(volume, field);
}

/// A path whose completeBaseName() names what is derived from the dataset
/// (exports): the file's own, or "volume_field" for a field ("snap_010_0_gas"
/// for a snapshot's particle type), in its folder. No dot: completeBaseName()
/// would cut the name at it.
inline QString datasetExportStem(const QString &path)
{
    if (!isFieldReference(path))
        return path;
    const QFileInfo data(datasetFilePath(path));
    QString stem = datasetDisplayName(path);
    stem.replace(QStringLiteral(" · "), QStringLiteral("_"));
    for (QChar &c : stem)
        if (!(c.isLetterOrNumber() || c == u'_' || c == u'-'))
            c = u'_';
    return data.dir().filePath(stem);
}

} // namespace visivo
