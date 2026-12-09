#include "TestDatasetName.h"

#include "app/DatasetName.h"

#include <QFileInfo>
#include <QtTest>

void TestDatasetName::aFileKeepsItsName()
{
    const QString path = QStringLiteral("/data/cubes/hcg44.fits");
    QVERIFY(!visivo::isFieldReference(path));
    QCOMPARE(visivo::datasetFilePath(path), path);
    QCOMPARE(visivo::datasetDisplayName(path), QStringLiteral("hcg44.fits"));
    QCOMPARE(visivo::datasetExportStem(path), path);
}

void TestDatasetName::aFieldIsShownAsVolumeAndField()
{
    const QString data = QStringLiteral("/sim/run1/volume.bin");
    const QString first = data + QStringLiteral("::vbt-field=0");
    const QString second = data + QStringLiteral("::vbt-field=1");
    QVERIFY(visivo::isFieldReference(second));
    QCOMPARE(visivo::datasetFilePath(second), data);
    // Before the backend listed the fields, the index; after, the name.
    QCOMPARE(visivo::datasetDisplayName(second), QStringLiteral("volume · field 1"));
    visivo::rememberFieldNames({ { QStringLiteral("Density"), first },
                                 { QStringLiteral("Gas temperature"), second } });
    QCOMPARE(visivo::datasetDisplayName(first), QStringLiteral("volume · Density"));
    QCOMPARE(visivo::datasetDisplayName(second), QStringLiteral("volume · Gas temperature"));
}

void TestDatasetName::aFieldNamesItsExportsAfterVolumeAndField()
{
    const QString ref = QStringLiteral("/sim/run2/clumps.bin::vbt-field=0");
    visivo::rememberFieldNames({ { QStringLiteral("CDM/Density"), ref } });
    const QFileInfo stem(visivo::datasetExportStem(ref));
    QCOMPARE(stem.absolutePath(), QStringLiteral("/sim/run2"));
    // No separator or colon from the reference reaches a file name.
    QCOMPARE(stem.completeBaseName(), QStringLiteral("clumps_CDM_Density"));
}

void TestDatasetName::aParticleTypeIsShownAsSnapshotAndType()
{
    // A particle type of a Gadget snapshot (#31): the first file, then the type.
    const QString file = QStringLiteral("/runs/zoom/snapdir_010/snap_010.0");
    const QString gas = file + QStringLiteral("::gadget-type=0");
    const QString stars = file + QStringLiteral("::gadget-type=4");
    QVERIFY(visivo::isFieldReference(gas));
    // The phase diagram of all the gas (#594) is offered for type 0 only.
    QVERIFY(visivo::isGadgetGasReference(gas));
    QVERIFY(!visivo::isGadgetGasReference(stars));
    QVERIFY(!visivo::isGadgetGasReference(file + QStringLiteral("::gadget-type=01")));
    QVERIFY(!visivo::isGadgetGasReference(file));
    QVERIFY(!visivo::isGadgetGasReference(QStringLiteral("/runs/out_001::ramses-family=0")));
    QCOMPARE(visivo::datasetFilePath(stars), file);
    QCOMPARE(visivo::datasetDisplayName(stars), QStringLiteral("snap_010.0 · type 4"));
    visivo::rememberFieldNames({ { QStringLiteral("gas"), gas },
                                 { QStringLiteral("stars"), stars } });
    QCOMPARE(visivo::datasetDisplayName(gas), QStringLiteral("snap_010.0 · gas"));
    const QFileInfo stem(visivo::datasetExportStem(stars));
    QCOMPARE(stem.absolutePath(), QStringLiteral("/runs/zoom/snapdir_010"));
    // The file's dot does not cut the name short.
    QCOMPARE(stem.completeBaseName(), QStringLiteral("snap_010_0_stars"));

    // A family of a RAMSES output (#549): the output's folder, then the family.
    const QString output = QStringLiteral("/runs/zoom/output_00185");
    const QString dm = output + QStringLiteral("::ramses-family=dm");
    QVERIFY(visivo::isFieldReference(dm));
    QCOMPARE(visivo::datasetFilePath(dm), output);
    QCOMPARE(visivo::datasetDisplayName(dm), QStringLiteral("output_00185 · family dm"));

    // A family of a Tipsy file, an array and the points of a VTK file, a species of
    // an importer XML table (#553).
    const QString tipsy = QStringLiteral("/runs/cosmo.000128::tipsy-family=dark");
    QVERIFY(visivo::isFieldReference(tipsy));
    QCOMPARE(visivo::datasetFilePath(tipsy), QStringLiteral("/runs/cosmo.000128"));
    QCOMPARE(visivo::datasetDisplayName(tipsy), QStringLiteral("cosmo.000128 · family dark"));
    const QString hecuba = QStringLiteral("/runs/stream.hecuba::hecuba-family=star");
    QVERIFY(visivo::isFieldReference(hecuba));
    QCOMPARE(visivo::datasetFilePath(hecuba), QStringLiteral("/runs/stream.hecuba"));
    QCOMPARE(visivo::datasetDisplayName(hecuba), QStringLiteral("stream.hecuba · family star"));
    const QString vtkCube = QStringLiteral("/runs/out/data.0061.vtk::vtk=rho");
    QCOMPARE(visivo::datasetFilePath(vtkCube), QStringLiteral("/runs/out/data.0061.vtk"));
    QCOMPARE(visivo::datasetDisplayName(vtkCube), QStringLiteral("data.0061.vtk · rho"));
    const QString vtkPoints = QStringLiteral("/runs/p.vtp::vtk-points=points");
    QCOMPARE(visivo::datasetFilePath(vtkPoints), QStringLiteral("/runs/p.vtp"));
    QCOMPARE(visivo::datasetDisplayName(vtkPoints), QStringLiteral("p.vtp · points"));
    const QString species = QStringLiteral("/runs/run.xml::xml-species=gas");
    QCOMPARE(visivo::datasetFilePath(species), QStringLiteral("/runs/run.xml"));
    QCOMPARE(visivo::datasetDisplayName(species), QStringLiteral("run.xml · species gas"));

    // A dataset of a generic HDF5 file (#552): the file, then the dataset's
    // name (a hyperslab stays with it); a table is told from a volume.
    const QString cube = QStringLiteral("/data/run.h5::hdf5=/grid/rho[0:8,:,:]");
    QVERIFY(visivo::isFieldReference(cube));
    QCOMPARE(visivo::datasetFilePath(cube), QStringLiteral("/data/run.h5"));
    QCOMPARE(visivo::datasetDisplayName(cube), QStringLiteral("run.h5 · /grid/rho[0:8,:,:]"));
    const QString table = QStringLiteral("/data/run.h5::hdf5-table=/halos");
    QVERIFY(visivo::isFieldReference(table));
    QCOMPARE(visivo::datasetFilePath(table), QStringLiteral("/data/run.h5"));
    QCOMPARE(visivo::datasetDisplayName(table), QStringLiteral("run.h5 · /halos"));
}

void TestDatasetName::everyReferenceTheBackendMakesNamesItsFile()
{
    // A Recent Datasets entry of a PLUTO variable looked for a file named
    // "data.0061.dbl::pluto-var=rho" and called it deleted: every reference the
    // backend makes (backend/app: pluto_source, raw_descriptor, yt_output, ...)
    // must lead back to its file.
    const struct { const char *ref; const char *file; const char *shown; } cases[] = {
        { "/runs/jet/data.0061.dbl::pluto-var=rho", "/runs/jet/data.0061.dbl", "data.0061.dbl · rho" },
        { "/raw/points.txt::raw-points=2", "/raw/points.txt", "points.txt · file 2" },
        { "/raw/grids.txt::raw-grid=0", "/raw/grids.txt", "grids.txt · file 0" },
        { "/sims/DD0046/DD0046::yt-family=cells", "/sims/DD0046/DD0046", "DD0046 · family cells" },
    };
    for (const auto &c : cases) {
        const QString ref = QString::fromUtf8(c.ref);
        QVERIFY2(visivo::isFieldReference(ref), c.ref);
        QCOMPARE(visivo::datasetFilePath(ref), QString::fromUtf8(c.file));
        QCOMPARE(visivo::datasetDisplayName(ref), QString::fromUtf8(c.shown));
    }
    // A file whose own name holds a raw separator without an index is a file.
    const QString plain = QStringLiteral("/data/model::raw-grid=old.fits");
    QVERIFY(!visivo::isFieldReference(plain));
    QCOMPARE(visivo::datasetFilePath(plain), plain);
}
