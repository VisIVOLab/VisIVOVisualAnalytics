#pragma once

// SupportedFormats.h
// The kinds of file the application opens, by name, for the file browser's
// type drop-down (issue #153). One table, so the Open dialog and every caller
// that asks for one kind of file read the same lists instead of six copies of
// them, some of which had forgotten `.fz`.
//
// The lists follow what the backend opens (backend/app/classify.py and the
// openers behind it):
//   - FITS: `.fits .fit .fts` and the compressed names the backend opens from a
//     decompressed copy (compressed_fits.COMPRESSED_FITS_SUFFIXES). Velocity
//     fields are FITS too; the classifier tells them apart by their axes.
//   - Catalogues: what /v1/catalogue/open reads (CSV, VOTable, IPAC `.tbl`,
//     `.speck`, FITS tables) under the names CatalogueFormat.h maps to those
//     readers. Delimited text is `.csv`, `.tsv` or `.txt`: the classifier takes
//     it by content and the reader splits it on the separator the classifier
//     saw, comma, tab or semicolon (backend/app/text_table.py, issue #155).
//   - VisIVO Binary Tables: the `.bin.head` header, or either half of the pair
//     (the classifier resolves a picked `.bin` to the header beside it).
//   - HDF5: the names hdf5_dynspec.is_hdf5_path accepts.
//   - Gadget snapshots (#31): no suffix of their own (`snap_010`, `snap_010.3`,
//     `snap_010.0.hdf5`), so the group matches the names Gadget writes by
//     default, by their beginning (`snap_`, `snapshot_`). A snapshot under
//     another name opens all the same: the classifier reads its header.
//   - RAMSES outputs (#549): any file of a folder `output_NNNNN` (the dialog
//     opens files, not folders) of `info_NNNNN.txt`, `amr_NNNNN.out00001`,
//     `hydro_...`, `part_...`: no suffix of their own, so by the beginning of
//     the name.
//   - Tipsy/ChaNGa snapshots and VTK files (#553): `.tipsy`, `.std` (Tipsy files
//     have no suffix of their own; the classifier tells one by its header counts
//     and size) and the VTK suffixes `.vtk .vti .vtr .vts .vtp .vtu`. The
//     importer's XML table is a `.xml` VOTable, listed with the catalogues.
//   - Hecuba stores (#553): a store is no file, so it opens through a small
//     descriptor, `<name>.hecuba`, that names the alias of its particle dict.
//   - CASA images and MIRIAD datasets (#495): directories, not files. The backend
//     lists them as entries of type "directory" with a `dataset` kind, which the
//     browser lets you pick as a file; they match "CASA and MIRIAD images" and
//     "All supported files" (fileTypeMatchesEntry, by the entry, not by a name).
//   - Legacy VisIVO Importer raw formats (#551): the `rawPointsDesc` and
//     `rawGridsDesc` descriptors (`.desc`) and FLY particle files (`.fly`, or
//     their descriptor); the classifier reads the descriptor's first word.
//
// These are a VIEW filter. The backend classifies a file by its content, so a
// FITS or a CSV under some other name still opens: it is listed under
// "All files". A FITS the backend recognised by its first card (no extension)
// is also listed under the groups that take FITS (fileTypeMatchesEntry).

#include <QLatin1StringView>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QStringList>
#include <QStringView>

#include <optional>

namespace visivo {

enum class FileType {
    AllSupported,     ///< the union of the specific groups below
    Fits,
    Catalogue,
    Vbt,
    Hdf5,
    DelimitedText,    ///< comma, tab or semicolon text tables, for readers that take nothing else
    Pluto,            ///< PLUTO simulation output (binary data files; the .out/grid.out beside them)
    Gadget,           ///< Gadget particle snapshots (binary or HDF5, one file or several)
    Ramses,           ///< RAMSES outputs (a file of an `output_NNNNN` folder: info, amr, hydro, part)
    RawDescriptor,    ///< legacy importer raw points/grids and FLY (descriptor or .fly)
    Tipsy,            ///< Tipsy/ChaNGa binary snapshots
    Vtk,              ///< VTK legacy and XML files (grids as cubes, polydata as points)
    Hecuba,           ///< descriptors of a Hecuba store (the alias of a particle dict)
    RadioImage,       ///< CASA image / MIRIAD dataset directories (no suffix: the backend says which)
    AllFiles,         ///< every file, dotfiles included; stays LAST (the tests walk up to it)
};

struct FileTypeInfo
{
    FileType type;
    /// Stable name for QSettings: the remembered choice must survive a
    /// reordering of the enum.
    QLatin1StringView key;
    QString label;
    /// Lower case, with the leading dot. Multi-part ones (`.fits.gz`,
    /// `.bin.head`) are matched whole. Empty for AllSupported (computed) and
    /// AllFiles (no restriction).
    QStringList suffixes;
    /// Lower case beginnings of the names a group matches whatever their
    /// suffix (a Gadget snapshot has none of its own: `snap_010.3`).
    QStringList prefixes{};
};

/// Every group, in the order a drop-down lists them.
inline const QList<FileTypeInfo> &fileTypes()
{
    using namespace Qt::StringLiterals;
    static const QList<FileTypeInfo> table = {
        { FileType::AllSupported, "all-supported"_L1, u"All supported files"_s, {} },
        { FileType::Fits, "fits"_L1, u"FITS images and cubes"_s,
          { u".fits"_s, u".fit"_s, u".fts"_s, u".fits.gz"_s, u".fit.gz"_s, u".fts.gz"_s,
            u".fz"_s } },
        { FileType::Catalogue, "catalogue"_L1, u"Catalogues"_s,
          { u".csv"_s, u".tsv"_s, u".txt"_s, u".vot"_s, u".votable"_s, u".xml"_s, u".tbl"_s, u".speck"_s,
            u".fits"_s, u".fit"_s } },
        { FileType::Vbt, "vbt"_L1, u"VisIVO Binary Tables"_s,
          { u".bin.head"_s, u".head"_s, u".bin"_s } },
        { FileType::Hdf5, "hdf5"_L1, u"HDF5"_s,
          { u".h5"_s, u".hdf5"_s, u".hdf"_s, u".bfdata"_s } },
        // The key stays "csv": it is the remembered choice in QSettings.
        { FileType::DelimitedText, "csv"_L1, u"Delimited text tables"_s,
          { u".csv"_s, u".tsv"_s, u".txt"_s } },
        // PLUTO's binary output (#315): the data files, single precision or
        // double; the dbl.out/flt.out and grid.out beside them describe it.
        { FileType::Pluto, "pluto"_L1, u"PLUTO simulation output"_s,
          { u".flt"_s, u".dbl"_s } },
        // Gadget snapshots (#31), by the names Gadget writes: the classifier
        // tells a snapshot by its header, whatever its name.
        { FileType::Gadget, "gadget"_L1, u"Gadget snapshots"_s, {},
          { u"snap_"_s, u"snapshot_"_s } },
        // RAMSES outputs (#549), by the names RAMSES writes; the classifier
        // reads the folder's info file, whatever a file is called.
        { FileType::Ramses, "ramses"_L1, u"RAMSES outputs"_s, {},
          { u"info_"_s, u"amr_"_s, u"hydro_"_s, u"part_"_s } },
        // Raw points, raw grids and FLY of the legacy VisIVO Importer (#551).
        { FileType::RawDescriptor, "raw-descriptor"_L1, u"Raw points, grids and FLY"_s,
          { u".desc"_s, u".fly"_s } },
        // Tipsy/ChaNGa snapshots (#553): no suffix of their own, the classifier
        // reads the header; these are the names people give them.
        { FileType::Tipsy, "tipsy"_L1, u"Tipsy/ChaNGa snapshots"_s, { u".tipsy"_s, u".std"_s } },
        // VTK legacy and XML files (#553): grids open as cubes, polydata and
        // unstructured grids as points; PLUTO's .vtk output is one.
        { FileType::Vtk, "vtk"_L1, u"VTK files"_s,
          { u".vtk"_s, u".vti"_s, u".vtr"_s, u".vts"_s, u".vtp"_s, u".vtu"_s } },
        // Hecuba stores (#553): a descriptor file names the alias of the particle
        // dict; the backend needs the Hecuba client to read the store.
        { FileType::Hecuba, "hecuba"_L1, u"Hecuba store descriptors"_s, { u".hecuba"_s } },
        // CASA images and MIRIAD datasets (#495): directories the backend recognises by
        // their content, so the group has no names of its own.
        { FileType::RadioImage, "radio-image"_L1, u"CASA and MIRIAD images"_s, {} },
        { FileType::AllFiles, "all-files"_L1, u"All files"_s, {} },
    };
    return table;
}

inline const FileTypeInfo &fileTypeInfo(FileType type)
{
    for (const FileTypeInfo &info : fileTypes()) {
        if (info.type == type)
            return info;
    }
    return fileTypes().back();   // unreachable: every enumerator has a row
}

/// The suffixes a group matches; for AllSupported, the union of the others
/// without repeats, in table order. Empty for AllFiles.
inline QStringList fileTypeSuffixes(FileType type)
{
    if (type != FileType::AllSupported)
        return fileTypeInfo(type).suffixes;
    // Built once: the browser asks for it for every file of a folder.
    static const QStringList all = [] {
        QStringList union_;
        for (const FileTypeInfo &info : fileTypes()) {
            for (const QString &suffix : info.suffixes) {
                if (!union_.contains(suffix))
                    union_.append(suffix);
            }
        }
        return union_;
    }();
    return all;
}

/// The name beginnings a group matches. Only the group's own: a name
/// beginning says too little about a file (`snap_notes.txt`) to list it among
/// "All supported files", which go by suffix.
inline QStringList fileTypePrefixes(FileType type)
{
    return fileTypeInfo(type).prefixes;
}

/// A name the platforms hide: `.DS_Store`, `.git`, `._image.fits`.
inline bool isHiddenFileName(QStringView name)
{
    return name.startsWith(u'.');
}

/// A file of a multi-file snapshot by the exact names its code writes: Gadget's
/// `snap_010`, `snap_010.3`, `snapshot_004.12.hdf5`, RAMSES's `amr_00185.out00001`.
/// Their groups match by the name's beginning (too little to list `snap_notes.txt`
/// under "All supported files"), but these full patterns say what the file is, and
/// "All supported files" hid the snapshots of a cluster until a group was chosen
/// (issue #723).
inline bool isSnapshotFileName(QStringView name)
{
    static const QRegularExpression gadget(
            QStringLiteral("^snap(shot)?_\\d+(\\.\\d+)?(\\.hdf5)?$"),
            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression ramses(
            QStringLiteral("^(amr|hydro|part|grav|sink)_\\d{5}\\.out\\d+$"),
            QRegularExpression::CaseInsensitiveOption);
    return gadget.match(name).hasMatch() || ramses.match(name).hasMatch();
}

/// Whether a FILE called `name` (no directory part) is listed under `type`.
/// Dotfiles are listed only under AllFiles. Case-insensitive, so
/// `M31.FITS.GZ` is a FITS like `m31.fits.gz`.
inline bool fileTypeMatches(QStringView name, FileType type)
{
    if (type == FileType::AllFiles)
        return true;
    if (name.isEmpty() || isHiddenFileName(name))
        return false;
    for (const QString &suffix : fileTypeSuffixes(type)) {
        if (name.endsWith(suffix, Qt::CaseInsensitive))
            return true;
    }
    for (const QString &prefix : fileTypePrefixes(type)) {
        if (name.startsWith(prefix, Qt::CaseInsensitive))
            return true;
    }
    return type == FileType::AllSupported && isSnapshotFileName(name);
}

/// Like fileTypeMatches, for a file the backend has already read: `isFits` is
/// its verdict (is_fits in /v1/files/list: the extension, else the first card
/// `SIMPLE  = T`, issue #501). A FITS under a name that does not say so (the
/// ATCA images `AGN_SHORES_I`) belongs to every group that lists FITS names:
/// the FITS group, the catalogues (FITS tables) and "All supported files".
///
/// Whether a directory's `dataset` kind is an image the backend converts to FITS
/// ("casa", "miriad"), as against a directory that opens as it is ("bh_details").
inline bool isImageDirectoryKind(QStringView dataset)
{
    using namespace Qt::StringLiterals;
    return dataset == u"casa"_s || dataset == u"miriad"_s;
}

/// `dataset` is the entry's `dataset` kind ("casa", "miriad", "bh_details", or
/// empty): a directory that is one image (#495) is listed under its own group,
/// "All supported files" and "All files", whatever it is called; a run's
/// `blackhole_details` folder (#729) under the Gadget group and the same two.
inline bool fileTypeMatchesEntry(QStringView name, bool isFits, FileType type,
                                 QStringView dataset = {})
{
    using namespace Qt::StringLiterals;
    if (dataset == u"bh_details"_s) {
        return type == FileType::Gadget || type == FileType::AllSupported
                || type == FileType::AllFiles;
    }
    if (!dataset.isEmpty()) {
        return type == FileType::RadioImage || type == FileType::AllSupported
                || type == FileType::AllFiles;
    }
    if (fileTypeMatches(name, type))
        return true;
    return isFits && !name.isEmpty() && !isHiddenFileName(name)
            && fileTypeSuffixes(type).contains(u".fits"_s);
}

/// The group stored under `key`, if any.
inline std::optional<FileType> fileTypeFromKey(QStringView key)
{
    for (const FileTypeInfo &info : fileTypes()) {
        if (info.key == key)
            return info.type;
    }
    return std::nullopt;
}

/// The drop-down's text: the label, then its patterns as native dialogs show
/// them ("FITS images and cubes (*.fits *.fit …)"). The two catch-alls carry
/// no list: one would be every pattern, the other has none.
inline QString fileTypeDisplayLabel(FileType type)
{
    const FileTypeInfo &info = fileTypeInfo(type);
    if (info.suffixes.isEmpty() && info.prefixes.isEmpty())
        return info.label;
    QStringList patterns;
    patterns.reserve(info.suffixes.size() + info.prefixes.size());
    for (const QString &suffix : info.suffixes)
        patterns.append(QLatin1Char('*') + suffix);
    for (const QString &prefix : info.prefixes)
        patterns.append(prefix + QLatin1Char('*'));
    return info.label + QLatin1String(" (") + patterns.join(QLatin1Char(' ')) + QLatin1Char(')');
}

/// The kinds the unified Open offers: every kind the application opens.
/// DelimitedText is left out, a subset of Catalogue kept for readers that
/// take nothing else.
inline QList<FileType> openableFileTypes()
{
    return { FileType::AllSupported, FileType::Fits, FileType::Catalogue, FileType::Vbt,
             FileType::Hdf5, FileType::Pluto, FileType::Gadget, FileType::Ramses,
             FileType::RawDescriptor, FileType::Tipsy, FileType::Vtk, FileType::Hecuba,
             FileType::RadioImage };
}

/// What a caller offers, in table order, with AllFiles always there: whatever
/// a caller expects, the user can still reach a file it did not foresee.
inline QList<FileType> offeredFileTypes(const QList<FileType> &requested)
{
    QList<FileType> offered;
    for (const FileTypeInfo &info : fileTypes()) {
        if (info.type == FileType::AllFiles || requested.contains(info.type))
            offered.append(info.type);
    }
    return offered;
}

/// The group a browser opens on: the one remembered for this kind of open when
/// it is still offered, else the caller's preference when offered, else the
/// first one offered.
inline FileType initialFileType(const QList<FileType> &offered, FileType preferred,
                                QStringView rememberedKey)
{
    if (const auto remembered = fileTypeFromKey(rememberedKey);
        remembered && offered.contains(*remembered))
        return *remembered;
    if (offered.contains(preferred))
        return preferred;
    return offered.isEmpty() ? FileType::AllFiles : offered.front();
}

} // namespace visivo
