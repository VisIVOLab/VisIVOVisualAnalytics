#ifndef PvTypes_h
#define PvTypes_h

// ---------------------------------------------------------------------------
// PvTypes.h
//
// Shared result type for the backend PV (position-velocity) extraction.
// Kept in a separate header so both vtkWindowCube and PvController can
// include it without creating a circular dependency.
//
// RemotePvFetchResult carries the fully decoded, double-precision data
// produced by fetchRemotePv() — binary float32 payloads have already been
// converted to QVector<double> before this struct is returned.
// ---------------------------------------------------------------------------

#include <QVector>
#include <QString>

#include <array>
#include <vector>

struct RemotePvFetchResult
{
    bool valid{ false };
    QString errorMessage;
    /// Stopped here (a newer path replaced it, or the window went away), not
    /// failed: nothing to report.
    bool cancelled{ false };
    /// A live edit of a path whose diagram is already open (a drag, the width, the range), not
    /// a path just finished: the tool stays as it is for the first, and goes off for the second.
    bool interactive{ false };
    QVector<double> positions;        // pixel-distance offset along path
    QVector<double> positionsArcsec;  // angular offset in arcseconds (empty if unavailable)
    QVector<double> values;           // flattened [numSamples × depth] intensity grid
    int numSamples{ 0 };
    int depth{ 0 };
    QString computedOn;
    int widthPixels{ 1 };
    double widthArcsec{ 0. };                 // the band's width on the sky (0: not reported)
    QVector<double> vertexOffsetsArcsec;      // each vertex on the offset axis (empty: not reported)
    int channelStart{ 0 };                    // the channels the diagram covers, 0-based inclusive
    int channelEnd{ -1 };                     // -1: not reported (the whole band)
    int vertexCount{ 0 };
    double totalLength{ 0. };
    int validSamples{ 0 };
    QString spatialUnit;              // "arcsec" when physical coords are available
    double pixelScaleArcsecPerPixel{ 0. };
    QString spectralAxisType;
    QString spectralAxisUnit;
    QString spectralFrame;            // SPECSYS of the coordinates ("" from an older backend)
    QVector<double> spectralCoordinates;  // channel 0 first, in spectralAxisUnit (may decrease)
    QString bunit;
    QVector<double> skyMatrixArcsec;      // [a, b, c, d] pixel → sky arcsec (may be empty)

    // Vertices captured at dispatch time; passed back to the callback so
    // vtkWindowCube can build provenance strings without relying on shared
    // mutable state (pvPolylineVertices).
    std::vector<std::array<double, 2>> capturedVertices;
    // The vertices the user placed, when capturedVertices is the smooth curve
    // through them (empty: the path is its own control path). Only these are
    // numbered on the diagram.
    std::vector<std::array<double, 2>> capturedControlVertices;
    int capturedWidthPixels{ 1 };
};

#endif // PvTypes_h
