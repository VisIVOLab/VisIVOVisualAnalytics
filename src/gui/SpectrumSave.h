#ifndef SpectrumSave_h
#define SpectrumSave_h

// SpectrumSave.h
// Saving one spectrum as a 1-D FITS table or a CSV: the one path of every Save command
// (the plot's buttons and menu, the spectrum row's right-click menu, Session Data's), so a
// spectrum is written the same whichever way it was asked for.

#include <QString>
#include <QVector>

class QWidget;

namespace visivo::spectrumsave {

struct Curve
{
    QVector<double> key;       ///< spectral axis
    QVector<double> values;
    QString xLabel, yLabel;    ///< axis titles: "VRAD (km/s)", "Intensity (Jy/beam)"
    int px{ -1 }, py{ -1 };    ///< line of sight; -1 for a region or a stack
    QString wcsLabel;          ///< where that pixel is
    QString datasetLabel;      ///< what the data come from (the cube, or the stack and its cubes)
};

/// The file picker (application modal, the folder last used remembered), or "" when cancelled.
/// @p fits chooses the FITS filters and suffix, else the CSV ones.
QString choosePath(QWidget *context, const QString &title, const QString &suggestedName,
                   bool fits);

/// Ask for a file and write @p curve to it; a failure is said in a message box, a cancel is
/// quiet. @p profile: a profile along a path (no FITS table; its own wording).
void saveCurve(QWidget *parent, bool fits, const Curve &curve, bool profile = false);

}   // namespace visivo::spectrumsave

#endif   // SpectrumSave_h
