#include "SpectrumSave.h"

#include "FileSheet.h"
#include "FitsSpectrumTable.h"
#include "ProfileSaveWording.h"

#include <QApplication>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QLocale>
#include <QMessageBox>
#include <QPointer>
#include <QStandardPaths>
#include <QTextStream>

using namespace Qt::StringLiterals;

namespace visivo::spectrumsave {

QString choosePath(QWidget *context, const QString &title, const QString &suggestedName,
                   bool fits)
{
    QPointer<QWidget> alive(context);
    // A full default path, not a bare name: on macOS the native picker opens at $HOME for a
    // bare name. The folder last used for this kind of file comes first (#877).
    const QString folderKey = fits ? u"fits"_s : u"csv"_s;
    const QString defaultDir = visivo::filesheet::startingPath(
            QString(), visivo::filesheet::lastFolder(folderKey), QString(),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation));

    // Make the asking window the key one first, so macOS gives focus back to it on close, and
    // let the dialog stop the slice's live probe: application modal, not the window-modal sheet
    // a static getSaveFileName would be (a probe update dismisses a sheet by itself).
    if (context) {
        context->window()->raise();
        context->window()->activateWindow();
    }
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents, 50);
    QFileDialog dlg(nullptr, title);
    dlg.setAcceptMode(QFileDialog::AcceptSave);
    dlg.setFileMode(QFileDialog::AnyFile);
    dlg.setDefaultSuffix(fits ? u"fits"_s : u"csv"_s);
    if (fits)
        dlg.setNameFilters({ u"FITS files (*.fits *.fit)"_s, u"All files (*)"_s });
    else
        dlg.setNameFilters({ u"CSV files (*.csv)"_s, u"Text files (*.txt)"_s, u"All files (*)"_s });
    dlg.setDirectory(defaultDir);
    dlg.selectFile(suggestedName);
    dlg.setWindowModality(Qt::ApplicationModal);
    const int rc = dlg.exec();
    if (rc != QDialog::Accepted)
        return QString();
    QString chosen = visivo::chosenWithoutDoubledExtension(
            alive.data(), title, dlg.selectedFiles().value(0), dlg.nameFilters().join(u";;"_s),
            fits ? u"fits"_s : u"csv"_s);
    if (chosen.isEmpty())
        return QString();
    // The native macOS picker doesn't always append the filter extension; add it when there
    // is none at all (an explicit .txt stays).
    if (QFileInfo(chosen).suffix().isEmpty())
        chosen += fits ? u".fits"_s : u".csv"_s;
    visivo::filesheet::rememberFolder(folderKey, chosen);
    return chosen;
}

namespace {

void writeCsv(QTextStream &w, const Curve &c)
{
    // Provenance preamble using '#' so the file stays readable as a plain 2-column CSV in
    // pandas / astropy / TOPCAT (those tools skip lines starting with '#').
    w << u"# VisIVO spectrum export\n"_s;
    if (!c.datasetLabel.isEmpty())
        w << u"# dataset: "_s << c.datasetLabel << u"\n"_s;
    if (c.px >= 0 && c.py >= 0)   // a line of sight; a region or a stack has none
        w << u"# pixel:   ("_s << c.px << u", "_s << c.py << u")\n"_s;
    if (!c.wcsLabel.isEmpty())
        w << u"# wcs:     "_s << c.wcsLabel << u"\n"_s;
    w << u"# samples: "_s << c.key.size() << u"\n"_s;
    // Axis labels often carry units; a comma in one would add a column.
    const auto sanitise = [](QString s) {
        s.replace(u',', u';');
        return s;
    };
    w << sanitise(c.xLabel) << u","_s << sanitise(c.yLabel) << u"\n"_s;
    // The C locale, so the decimal separator is '.' whatever the regional settings: "0,123"
    // would make a 3-column file pandas / astropy cannot read.
    const QLocale cLocale = QLocale::c();
    for (int i = 0; i < c.key.size(); ++i)
        w << cLocale.toString(c.key[i], 'g', 12) << u","_s << cLocale.toString(c.values[i], 'g', 12)
          << u"\n"_s;
}

}   // namespace

void saveCurve(QWidget *parent, bool fits, const Curve &c, bool profile)
{
    QPointer<QWidget> alive(parent);
    const visivo::ProfileSaveWording wording = visivo::profileSaveWording(profile, c.px, c.py);
    const QString title = fits ? wording.fitsTitle : wording.csvTitle;
    if (c.key.isEmpty() || c.values.isEmpty() || c.key.size() != c.values.size()) {
        QMessageBox::information(parent, title, wording.noDataText);
        return;
    }
    const QString chosen =
            choosePath(parent, title, fits ? wording.fitsName : wording.csvName, fits);
    if (!alive || chosen.isEmpty())
        return;   // the window went during the dialog, or the user cancelled (not an error)

    if (fits) {
        // The table the backend's spectrum_table route writes: the app reads it back, and so
        // does astropy.
        const QByteArray bytes = visivo::buildFitsSpectrumTable(
                c.key, c.values, c.xLabel, c.yLabel, u"VisIVO Visual Analytics"_s, c.px, c.py);
        if (bytes.isEmpty()) {
            QMessageBox::warning(parent, title,
                                 u"The spectrum could not be written as a FITS table: its "
                                 u"axis and its values differ in length, or there is nothing "
                                 u"in them."_s);
            return;
        }
        QFile out(chosen);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)
            || out.write(bytes) != bytes.size())
            QMessageBox::warning(parent, title,
                                 u"Could not write the file:\n%1\n\n%2"_s.arg(chosen, out.errorString()));
        return;
    }

    QFile out(chosen);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        QMessageBox::warning(parent, title,
                             u"Could not open file for writing:\n%1\n\n%2"_s
                                     .arg(chosen, out.errorString()));
        return;
    }
    QTextStream w(&out);
    writeCsv(w, c);
}

}   // namespace visivo::spectrumsave
