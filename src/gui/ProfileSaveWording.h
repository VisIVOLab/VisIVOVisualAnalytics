#ifndef ProfileSaveWording_h
#define ProfileSaveWording_h

#include <QString>

// What the Save buttons and dialogs of a ProfileWidget call what they save: a spectrum of a
// pixel, or a profile along a path (#963). Pure text, so a test can read it and the widget
// has one place that switches between the two.
namespace visivo {

struct ProfileSaveWording
{
    QString pngButton, csvButton;       ///< the footer buttons
    QString fitsButton;                 ///< empty for a profile: only a spectrum has a FITS table
    QString pngTitle, csvTitle;         ///< the file dialogs' titles
    QString fitsTitle;
    QString pngName;                    ///< default file name of the PNG
    QString csvName;                    ///< default file name of the CSV
    QString fitsName;                   ///< default file name of the FITS table
    QString noDataText;                 ///< said when there is nothing to save yet
};

/// px, py: the pixel a spectrum is of (-1 when none); a profile is named by its path, not a pixel.
inline ProfileSaveWording profileSaveWording(bool spatialProfile, int px = -1, int py = -1)
{
    ProfileSaveWording w;
    if (spatialProfile) {
        w.pngButton = QStringLiteral("Save profile as PNG…");
        w.csvButton = QStringLiteral("Save profile as CSV…");
        w.pngTitle = QStringLiteral("Save profile as PNG");
        w.csvTitle = QStringLiteral("Save profile as CSV");
        w.pngName = QStringLiteral("profile.png");
        w.csvName = QStringLiteral("profile.csv");
        w.noDataText = QStringLiteral("No profile to export yet.");
    } else {
        w.pngButton = QStringLiteral("Save spectrum as PNG…");
        w.csvButton = QStringLiteral("Save spectrum as CSV…");
        w.pngTitle = QStringLiteral("Save spectrum as PNG");
        w.csvTitle = QStringLiteral("Save spectrum as CSV");
        w.pngName = QStringLiteral("spectrum.png");
        w.fitsButton = QStringLiteral("Save spectrum as FITS (1-D)…");
        w.fitsTitle = QStringLiteral("Save spectrum as FITS (1-D)");
        const QString stem = px >= 0 && py >= 0
                ? QStringLiteral("spectrum_x%1_y%2").arg(px).arg(py)
                : QStringLiteral("spectrum");
        w.csvName = stem + QStringLiteral(".csv");
        w.fitsName = stem + QStringLiteral(".fits");
        w.noDataText = QStringLiteral(
                "No spectrum to export yet. Pick a pixel on the slice first.");
    }
    return w;
}

}  // namespace visivo

#endif  // ProfileSaveWording_h
