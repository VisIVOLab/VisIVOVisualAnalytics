#ifndef CatalogueOverlayLayer_h
#define CatalogueOverlayLayer_h

// CatalogueOverlayLayer.h
// One catalogue overlay of the image window (#889): the sources of a file, of a
// cross-match or of a VLKB query, with everything that is drawn for it. The window
// holds a list of these, so loading VLKB filaments no longer replaces the VLKB
// compact sources. Each owns its VTK actors, and removing one gives its arrays
// back (release()).

#include "CatalogueOverlayUtils.h"

#include <QColor>
#include <QSet>
#include <QString>
#include <QStringList>

#include <vtkSmartPointer.h>

#include <array>
#include <memory>
#include <vector>

class vtkActor;
class vtkCellArray;
class vtkPlaneCollection;
class vtkPoints;
class vtkPolyData;
class vtkRenderer;
class vtkTextActor;

struct CatalogueOverlayLayer
{
    /// Never reused while the window lives: Session Data knows the row by it.
    int id{ 0 };
    QString name;            ///< "VLKB compact sources", a file name, "Cross-match (simbad)"
    /// What the overlay was made from: the file's full path, or the query's label. The same
    /// source again replaces the overlay; the same name from another folder does not.
    QString sourceKey;
    /// Set when this overlay took the place of one of the same source (a re-query keeps what
    /// the user had chosen for it, such as the bands switched on).
    bool replacedExisting{ false };
    /// Extent of the sources in image pixels (xmin, xmax, ymin, ymax): a hover or a pick
    /// skips an overlay the pointer is nowhere near.
    std::array<double, 4> bounds{ 0.0, -1.0, 0.0, -1.0 };
    bool visible{ true };
    bool labels{ true };
    QColor colour;           ///< the one colour of the sources (unused when drawn by band)

    std::vector<CatalogueOverlayEntry> entries;
    std::vector<std::array<double, 2>> pixels;
    std::vector<std::vector<std::array<double, 2>>> polylines;
    std::vector<std::array<unsigned char, 3>> polylineColors;   ///< per polyline
    std::vector<QString> polylineBand;                          ///< per polyline (VLKB band)
    QSet<QString> hiddenBands;                                  ///< bands toggled off
    /// Sources the user chose not to show (#950): not drawn, not picked, not in the figure.
    /// They stay in the table (greyed) and in the export, so they can be brought back.
    QSet<int> hiddenEntries;
    /// The sources picked together (the table's selection, Cmd-click on the image): what
    /// "Show only selected" and "Hide selected" act on. The ring of each is drawn.
    QSet<int> marked;
    std::vector<int> sourceFirstPolyline;
    std::vector<int> sourcePolylineCount;
    std::vector<int> labelIndices;
    QStringList labelTexts;
    QString summary;
    /// Sky frame of the sources ("Galactic", "ICRS", ...): the table's two sky
    /// columns are captioned from it.
    QString frameLabel;
    QStringList extraFields;   ///< the catalogue's own fields, in file order
    int hovered{ -1 };
    int selected{ -1 };

    vtkSmartPointer<vtkPoints> points;
    vtkSmartPointer<vtkCellArray> cells;
    vtkSmartPointer<vtkPolyData> data;
    vtkSmartPointer<vtkActor> actor;
    vtkSmartPointer<vtkPoints> hoverPoints;
    vtkSmartPointer<vtkCellArray> hoverCells;
    vtkSmartPointer<vtkPolyData> hoverData;
    vtkSmartPointer<vtkActor> hoverActor;
    vtkSmartPointer<vtkPoints> selectionPoints;
    vtkSmartPointer<vtkCellArray> selectionCells;
    vtkSmartPointer<vtkPolyData> selectionData;
    vtkSmartPointer<vtkActor> selectionActor;
    std::vector<vtkSmartPointer<vtkTextActor>> labelActors;

    /// A layer with its actors made (and hidden); not on a renderer yet.
    static std::unique_ptr<CatalogueOverlayLayer> create();

    bool perBand() const;
    void computeBounds();
    int sourceCount() const { return static_cast<int>(entries.size()); }
    /// The band tag of a source, from its first polyline; empty for an overlay
    /// that is not coloured by band.
    QString bandOfSource(std::size_t source) const;
    bool sourceHiddenByBand(std::size_t source) const;
    /// Hidden by its band or by the user.
    bool sourceHidden(std::size_t source) const;
    /// Hidden entries (rows; the bands of a VLKB source are rows of their own).
    int hiddenCount() const;
    /// The same in sources: the bands of one VLKB source are one source, hidden when all are.
    int sourceTotal() const;
    int hiddenSources() const;
    /// The colour its sources are drawn in (orange until given another).
    QColor effectiveColour() const;

    void addTo(vtkRenderer *renderer);
    /// Keeps the outlines (the overlay's, the hover's and the selection's) inside @p planes;
    /// null lets them reach as far as they go. The collection is shared, not copied: changing
    /// its planes moves the clip of every overlay at once.
    void setClippingPlanes(vtkPlaneCollection *planes);
    /// Takes the actors and the labels off @p renderer.
    void removeFrom(vtkRenderer *renderer);
    /// Hides what is drawn and gives back the arrays of the sources: a catalogue of
    /// a few hundred thousand sources keeps its capacity after clear().
    void release();
};

#endif   // CatalogueOverlayLayer_h
