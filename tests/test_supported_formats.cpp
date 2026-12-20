#include "TestSupportedFormats.h"

#include "app/BackendClient.h"
#include "app/SupportedFormats.h"

#include <QSet>
#include <QtTest>

using visivo::FileType;
using namespace Qt::StringLiterals;

void TestSupportedFormats::everyTypeHasARowAndAStableKey()
{
    // Every enumerator up to AllFiles (the last one): a value added without a
    // row gets fileTypeInfo's fallback, whose type is not the one asked for.
    QList<FileType> all;
    for (int i = 0; i <= static_cast<int>(FileType::AllFiles); ++i)
        all.append(static_cast<FileType>(i));
    QCOMPARE(visivo::fileTypes().size(), all.size());
    QCOMPARE(visivo::fileTypes().back().type, FileType::AllFiles);
    QSet<QString> keys;
    for (const FileType type : all) {
        const visivo::FileTypeInfo &info = visivo::fileTypeInfo(type);
        QCOMPARE(info.type, type);
        QVERIFY(!info.label.isEmpty());
        QVERIFY(!info.key.isEmpty());
        keys.insert(QString(info.key));
        // The key read back is the type it was written for.
        QCOMPARE(visivo::fileTypeFromKey(QString(info.key)), std::optional<FileType>(type));
        // Suffixes are stored lower case, with their dot; name beginnings
        // lower case.
        for (const QString &suffix : info.suffixes) {
            QVERIFY(suffix.startsWith(u'.'));
            QCOMPARE(suffix, suffix.toLower());
        }
        for (const QString &prefix : info.prefixes) {
            QVERIFY(!prefix.isEmpty());
            QCOMPARE(prefix, prefix.toLower());
        }
    }
    QCOMPARE(keys.size(), all.size());
    QVERIFY(!visivo::fileTypeFromKey(u"no-such-type").has_value());
    QVERIFY(!visivo::fileTypeFromKey(u"").has_value());
}

void TestSupportedFormats::allSupportedIsTheUnionWithoutRepeats()
{
    const QStringList all = visivo::fileTypeSuffixes(FileType::AllSupported);
    for (const FileType type : { FileType::Fits, FileType::Catalogue, FileType::Vbt,
                                 FileType::Hdf5, FileType::DelimitedText, FileType::Pluto,
                                 FileType::Gadget, FileType::Ramses,
                                 FileType::RawDescriptor, FileType::Tipsy, FileType::Vtk }) {
        for (const QString &suffix : visivo::fileTypeSuffixes(type))
            QVERIFY2(all.contains(suffix), qPrintable(suffix));
    }
    // .fits is both a FITS image and a FITS table: listed once.
    QCOMPARE(all.count(u".fits"_s), 1);
    QCOMPARE(QSet<QString>(all.begin(), all.end()).size(), all.size());
    QVERIFY(visivo::fileTypeSuffixes(FileType::AllFiles).isEmpty());
    // Legacy importer descriptors and FLY files (#551) are offered by name.
    QVERIFY(visivo::fileTypeMatches(u"points.desc", FileType::RawDescriptor));
    QVERIFY(visivo::fileTypeMatches(u"snap.fly", FileType::RawDescriptor));
    QVERIFY(visivo::fileTypeMatches(u"grid.desc", FileType::AllSupported));
}

void TestSupportedFormats::multiPartSuffixesMatchWhole()
{
    QVERIFY(visivo::fileTypeMatches(u"m31.fits.gz", FileType::Fits));
    QVERIFY(visivo::fileTypeMatches(u"cube.fts.gz", FileType::Fits));
    QVERIFY(visivo::fileTypeMatches(u"cube.fits.fz", FileType::Fits));
    QVERIFY(visivo::fileTypeMatches(u"snap.bin.head", FileType::Vbt));
    QVERIFY(visivo::fileTypeMatches(u"snap.bin", FileType::Vbt));
    // A gzipped FITS table is not offered as a catalogue: the catalogue
    // opener is asked for it by its last suffix, which says nothing.
    QVERIFY(!visivo::fileTypeMatches(u"table.fits.gz", FileType::Catalogue));
    QVERIFY(visivo::fileTypeMatches(u"table.fits", FileType::Catalogue));
    // Any gzip is not a FITS.
    QVERIFY(!visivo::fileTypeMatches(u"notes.csv.gz", FileType::Fits));
    QVERIFY(!visivo::fileTypeMatches(u"notes.csv.gz", FileType::AllSupported));
    // A suffix inside the name is not its suffix.
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits.bak", FileType::Fits));
    QVERIFY(!visivo::fileTypeMatches(u"fits", FileType::Fits));
}

void TestSupportedFormats::matchingIgnoresCase()
{
    QVERIFY(visivo::fileTypeMatches(u"M31.FITS.GZ", FileType::Fits));
    QVERIFY(visivo::fileTypeMatches(u"Gaia.VOT", FileType::Catalogue));
    QVERIFY(visivo::fileTypeMatches(u"Snap.Bin.Head", FileType::Vbt));
    QVERIFY(visivo::fileTypeMatches(u"PSR.H5", FileType::Hdf5));
    // PLUTO output (#364): the data files, in the group and in All supported.
    QVERIFY(visivo::fileTypeMatches(u"rho.0000.flt", FileType::Pluto));
    QVERIFY(visivo::fileTypeMatches(u"data.0042.dbl", FileType::Pluto));
    QVERIFY(visivo::fileTypeMatches(u"rho.0000.flt", FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"rho.0000.flt", FileType::Fits));
    QVERIFY(visivo::fileTypeMatches(u"SOURCES.CSV", FileType::DelimitedText));
    QVERIFY(visivo::fileTypeMatches(u"Sources.TSV", FileType::DelimitedText));
}

void TestSupportedFormats::dotfilesAreListedOnlyUnderAllFiles()
{
    QVERIFY(visivo::isHiddenFileName(u".DS_Store"));
    QVERIFY(!visivo::isHiddenFileName(u"m31.fits"));
    // macOS resource forks keep the name they shadow.
    for (const FileType type : { FileType::AllSupported, FileType::Fits, FileType::Catalogue,
                                 FileType::Vbt, FileType::Hdf5, FileType::DelimitedText, FileType::Pluto,
                                 FileType::Gadget, FileType::Ramses,
                                 FileType::RawDescriptor, FileType::Tipsy, FileType::Vtk }) {
        QVERIFY(!visivo::fileTypeMatches(u"._m31.fits", type));
        QVERIFY(!visivo::fileTypeMatches(u".snap_010", type));
        QVERIFY(!visivo::fileTypeMatches(u".DS_Store", type));
        QVERIFY(!visivo::fileTypeMatches(u".fits", type));
    }
    QVERIFY(visivo::fileTypeMatches(u"._m31.fits", FileType::AllFiles));
    QVERIFY(visivo::fileTypeMatches(u".DS_Store", FileType::AllFiles));
}

void TestSupportedFormats::allFilesListsAnything()
{
    QVERIFY(visivo::fileTypeMatches(u"README", FileType::AllFiles));
    QVERIFY(visivo::fileTypeMatches(u"run.log", FileType::AllFiles));
    QVERIFY(visivo::fileTypeMatches(u"data.tsv", FileType::AllFiles));
}

void TestSupportedFormats::otherKindsAreNotListed()
{
    QVERIFY(!visivo::fileTypeMatches(u"sources.csv", FileType::Fits));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::Vbt));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::Hdf5));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::DelimitedText));
    QVERIFY(!visivo::fileTypeMatches(u"gaia.vot", FileType::DelimitedText));
    QVERIFY(!visivo::fileTypeMatches(u"README", FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"run.log", FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"", FileType::AllSupported));
}

void TestSupportedFormats::tabSeparatedTextIsACatalogue()
{
    // The backend reads comma, tab or semicolon text with the separator the
    // classifier saw (issue #155), so .tsv is offered wherever .csv is.
    QVERIFY(visivo::fileTypeMatches(u"data.tsv", FileType::Catalogue));
    QVERIFY(visivo::fileTypeMatches(u"data.tsv", FileType::DelimitedText));
    QVERIFY(visivo::fileTypeMatches(u"data.tsv", FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"data.tsv.gz", FileType::DelimitedText));
}

void TestSupportedFormats::displayLabelShowsPatterns()
{
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::Vbt),
             u"VisIVO Binary Tables (*.bin.head *.head *.bin)"_s);
    QVERIFY(visivo::fileTypeDisplayLabel(FileType::Fits).contains(u"*.fz"));
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::DelimitedText),
             u"Delimited text tables (*.csv *.tsv *.txt)"_s);
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::AllSupported), u"All supported files"_s);
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::AllFiles), u"All files"_s);
}

void TestSupportedFormats::allFilesIsAlwaysOffered()
{
    QCOMPARE(visivo::offeredFileTypes({ FileType::Fits }),
             (QList<FileType>{ FileType::Fits, FileType::AllFiles }));
    QCOMPARE(visivo::offeredFileTypes({}), QList<FileType>{ FileType::AllFiles });
    // Table order, whatever order the caller wrote, and no repeats.
    QCOMPARE(visivo::offeredFileTypes({ FileType::AllFiles, FileType::Hdf5, FileType::Fits,
                                        FileType::Hdf5 }),
             (QList<FileType>{ FileType::Fits, FileType::Hdf5, FileType::AllFiles }));
    const QList<FileType> open = visivo::offeredFileTypes(visivo::openableFileTypes());
    QCOMPARE(open.front(), FileType::AllSupported);
    QCOMPARE(open.back(), FileType::AllFiles);
    QVERIFY(!open.contains(FileType::DelimitedText));
}

void TestSupportedFormats::initialTypePrefersTheRememberedOne()
{
    const QList<FileType> offered = { FileType::Fits, FileType::AllFiles };
    QCOMPARE(visivo::initialFileType(offered, FileType::Fits, u"all-files"), FileType::AllFiles);
    // Nothing remembered, or a key from another build: the caller's choice.
    QCOMPARE(visivo::initialFileType(offered, FileType::Fits, u""), FileType::Fits);
    QCOMPARE(visivo::initialFileType(offered, FileType::Fits, u"bogus"), FileType::Fits);
    // A remembered type this caller does not offer is not imposed on it.
    QCOMPARE(visivo::initialFileType(offered, FileType::Fits, u"hdf5"), FileType::Fits);
    // A preference that is not offered falls back to the first offered.
    QCOMPARE(visivo::initialFileType(offered, FileType::Vbt, u""), FileType::Fits);
    QCOMPARE(visivo::initialFileType({}, FileType::Vbt, u""), FileType::AllFiles);
}

void TestSupportedFormats::gadgetSnapshotsMatchByTheirNames()
{
    // Gadget writes `snap_NNN`, `snap_NNN.K` (one file of several) and
    // `snap_NNN.K.hdf5` (#31): no suffix of their own, the name's beginning.
    for (const auto name : { u"snap_010"_s, u"snap_010.3"_s, u"snap_010.0.hdf5"_s,
                             u"snapshot_004"_s, u"SNAP_010.0"_s }) {
        QVERIFY2(visivo::fileTypeMatches(name, FileType::Gadget), qPrintable(name));
    }
    // "All supported files" go by suffix, and by the exact names a snapshot's files
    // have (`snap_NNN.K`): a name beginning alone says too little (`snap_notes.txt`),
    // but the multi-file snapshot of a cluster was hidden until "Gadget snapshots" or
    // "All files" was chosen (issue #723).
    for (const auto name : { u"snap_010"_s, u"snap_010.3"_s, u"snap_010.0.hdf5"_s,
                             u"snapshot_004.12"_s, u"SNAP_010.0"_s }) {
        QVERIFY2(visivo::fileTypeMatches(name, FileType::AllSupported), qPrintable(name));
    }
    QVERIFY(!visivo::fileTypeMatches(u"snap_notes"_s, FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"snap_010.3.bak"_s, FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"mysnap_010.0"_s, FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u".snap_010.0"_s, FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::Gadget));
    QVERIFY(!visivo::fileTypeMatches(u"mysnap_010", FileType::Gadget));
    QVERIFY(!visivo::fileTypeMatches(u"snapdir_010", FileType::Gadget));
    QVERIFY(visivo::openableFileTypes().contains(FileType::Gadget));
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::Gadget),
             u"Gadget snapshots (snap_* snapshot_*)"_s);
    QVERIFY(visivo::fileTypePrefixes(FileType::AllSupported).isEmpty());
    QVERIFY(visivo::fileTypePrefixes(FileType::Fits).isEmpty());
}

void TestSupportedFormats::ramsesOutputsMatchByTheirNames()
{
    // RAMSES writes `info_NNNNN.txt`, `amr_NNNNN.out00001`, `hydro_...`, `part_...`
    // (#549): the files of one `output_NNNNN` folder.
    for (const auto name : { u"info_00185.txt"_s, u"amr_00185.out00001"_s,
                             u"hydro_00185.out00016"_s, u"part_00185.out00003"_s }) {
        QVERIFY2(visivo::fileTypeMatches(name, FileType::Ramses), qPrintable(name));
    }
    // The files of an output folder are listed under "All supported files" too.
    QVERIFY(visivo::fileTypeMatches(u"amr_00185.out00001"_s, FileType::AllSupported));
    QVERIFY(visivo::fileTypeMatches(u"hydro_00185.out00016"_s, FileType::AllSupported));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::Ramses));
    QVERIFY(!visivo::fileTypeMatches(u".part_00185.out00003", FileType::Ramses));
    QVERIFY(visivo::openableFileTypes().contains(FileType::Ramses));
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::Ramses),
             u"RAMSES outputs (info_* amr_* hydro_* part_*)"_s);
}

void TestSupportedFormats::tipsyAndVtkFilesAreOffered()
{
    // Tipsy files have no suffix of their own (the backend reads the header);
    // VTK writes six (#553), PLUTO's output among them.
    for (const auto name : { u"cosmo.tipsy"_s, u"run.std"_s })
        QVERIFY2(visivo::fileTypeMatches(name, FileType::Tipsy), qPrintable(name));
    for (const auto name : { u"data.0061.vtk"_s, u"g.VTI"_s, u"g.vtr"_s, u"g.vts"_s, u"p.vtp"_s,
                             u"m.vtu"_s })
        QVERIFY2(visivo::fileTypeMatches(name, FileType::Vtk), qPrintable(name));
    QVERIFY(!visivo::fileTypeMatches(u"m31.fits", FileType::Vtk));
    QVERIFY(visivo::fileTypeMatches(u"data.0061.vtk", FileType::AllSupported));
    QVERIFY(visivo::openableFileTypes().contains(FileType::Tipsy));
    QVERIFY(visivo::openableFileTypes().contains(FileType::Vtk));
    // A Hecuba store opens through its descriptor.
    QVERIFY(visivo::fileTypeMatches(u"stream.hecuba"_s, FileType::Hecuba));
    QVERIFY(visivo::fileTypeMatches(u"Stream.HECUBA"_s, FileType::AllSupported));
    QVERIFY(visivo::openableFileTypes().contains(FileType::Hecuba));
    QCOMPARE(visivo::fileTypeFromKey(u"vtk"), std::optional<FileType>(FileType::Vtk));
    // The importer's XML table is a VOTable: listed with the catalogues.
    QVERIFY(visivo::fileTypeMatches(u"run.xml", FileType::Catalogue));
}

void TestSupportedFormats::aCasaOrMiriadDirectoryIsListedAsOneImage()
{
    // A CASA image or MIRIAD dataset (#495) is a directory the backend calls
    // "casa" or "miriad": no name tells it, so the entry does, and it is listed
    // under its own group, All supported and All files, under any name.
    for (const QString kind : { u"casa"_s, u"miriad"_s }) {
        QVERIFY(visivo::fileTypeMatchesEntry(u"cube.image", false, FileType::RadioImage, kind));
        QVERIFY(visivo::fileTypeMatchesEntry(u"obs42", false, FileType::AllSupported, kind));
        QVERIFY(visivo::fileTypeMatchesEntry(u"obs42", false, FileType::AllFiles, kind));
        QVERIFY(!visivo::fileTypeMatchesEntry(u"obs42", false, FileType::Fits, kind));
        QVERIFY(!visivo::fileTypeMatchesEntry(u"obs42", false, FileType::Hdf5, kind));
    }
    // A name alone lists nothing under that group, and a FITS is not one.
    QVERIFY(!visivo::fileTypeMatchesEntry(u"cube.image", false, FileType::RadioImage));
    QVERIFY(!visivo::fileTypeMatchesEntry(u"cube.fits", true, FileType::RadioImage));
    QVERIFY(visivo::openableFileTypes().contains(FileType::RadioImage));
    QCOMPARE(visivo::fileTypeDisplayLabel(FileType::RadioImage), u"CASA and MIRIAD images"_s);
    // A directory the browser listed as a dataset is converted like a compressed
    // FITS; so is one named as CASA and MIRIAD name theirs. A plain folder is not.
    BackendClient::rememberDatasetDirectory(u"/data/obs42"_s);
    QVERIFY(BackendClient::isCompressedFitsName(u"/data/obs42"_s));
    QVERIFY(BackendClient::isDatasetDirectory(u"/data/other.image"_s));
    QVERIFY(BackendClient::isDatasetDirectory(u"/data/other.MIR"_s));
    QVERIFY(!BackendClient::isCompressedFitsName(u"/data/folder"_s));
    QVERIFY(!BackendClient::isCompressedFitsName(u"/data/cube.fits"_s));
    // An fpack file named "cube.gz.fits" is decompressed by content on the backend: the name
    // check alone sent its open down the request that has no progress (#1013). Any FITS or
    // .gz name is asked about; a catalogue, a VBT or an HDF5 file is not.
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/fornax.gz.fits"_s));
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/CUBE.FITS"_s));
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/cube.fts"_s));
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/cube.gz"_s));
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/cube.fits.gz"_s));
    QVERIFY(BackendClient::mayBeCompressedFits(u"/data/obs42"_s));   // a dataset directory
    QVERIFY(!BackendClient::mayBeCompressedFits(u"/data/table.csv"_s));
    QVERIFY(!BackendClient::mayBeCompressedFits(u"/data/snap_000.hdf5"_s));
    QVERIFY(!BackendClient::mayBeCompressedFits(u"/data/volume.vbt"_s));

    // A run's blackhole_details folder (#729) is a directory that opens as it is: listed under
    // the Gadget group and the two catch-alls, never converted like an image.
    QVERIFY(visivo::fileTypeMatchesEntry(u"blackhole_details", false, FileType::Gadget,
                                         u"bh_details"));
    QVERIFY(visivo::fileTypeMatchesEntry(u"blackhole_details", false, FileType::AllSupported,
                                         u"bh_details"));
    QVERIFY(visivo::fileTypeMatchesEntry(u"blackhole_details", false, FileType::AllFiles,
                                         u"bh_details"));
    QVERIFY(!visivo::fileTypeMatchesEntry(u"blackhole_details", false, FileType::RadioImage,
                                          u"bh_details"));
    QVERIFY(!visivo::fileTypeMatchesEntry(u"blackhole_details", false, FileType::Fits,
                                          u"bh_details"));
    QVERIFY(visivo::isImageDirectoryKind(u"casa"));
    QVERIFY(visivo::isImageDirectoryKind(u"miriad"));
    QVERIFY(!visivo::isImageDirectoryKind(u"bh_details"));
    QVERIFY(!visivo::isImageDirectoryKind(u""));
    QVERIFY(!BackendClient::isCompressedFitsName(u"/data/run/blackhole_details"_s));
}

void TestSupportedFormats::aFitsTheBackendRecognisedByContentIsListedWithTheFitsGroups()
{
    // An extension-less FITS (the ATCA images, issue #501): the backend says
    // is_fits, and the groups that take FITS names list it.
    QVERIFY(!visivo::fileTypeMatches(u"AGN_SHORES_I", FileType::Fits));
    QVERIFY(visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::Fits));
    QVERIFY(visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::AllSupported));
    QVERIFY(visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::Catalogue));
    QVERIFY(visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::AllFiles));
    // Not FITS to the backend: only All files lists it. Other groups are untouched.
    QVERIFY(!visivo::fileTypeMatchesEntry(u"README", false, FileType::Fits));
    QVERIFY(visivo::fileTypeMatchesEntry(u"README", false, FileType::AllFiles));
    QVERIFY(!visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::Hdf5));
    QVERIFY(!visivo::fileTypeMatchesEntry(u"AGN_SHORES_I", true, FileType::Vbt));
    // Dotfiles stay hidden outside All files.
    QVERIFY(!visivo::fileTypeMatchesEntry(u".hidden", true, FileType::Fits));
}
