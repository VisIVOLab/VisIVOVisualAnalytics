#ifndef OVERLAY_FILE_PICKER_H
#define OVERLAY_FILE_PICKER_H
// OverlayFilePicker.h
// Picks a text file the client parses itself (a catalogue overlay, a ds9 or CRTF
// region file) from this computer or, with a remote backend, from the backend's
// side. File > Open browses the backend's filesystem; these files used to be
// read from the local disk only, so a table that lives next to a remote backend
// could not be overlaid.
//
// A file on the backend is fetched (POST /v1/files/read_text) into a temporary
// folder, so every reader that takes a path (CatalogueOverlayUtils::parseFile,
// the region import) keeps working unchanged. The folder goes with the result.

#include <QFileInfo>
#include <QString>

#include <memory>

class QTemporaryDir;
class QWidget;

namespace visivo {

struct PickedTextFile
{
    /// Readable on this computer; empty when the user cancelled or the fetch failed.
    QString path;
    /// Holds the temporary copy of a file fetched from the backend; keep the
    /// result alive until the file has been read.
    std::shared_ptr<QTemporaryDir> holder;
    bool fromBackend{ false };
    /// For a file fetched from the backend: its path there. The copy on this computer lives in
    /// a fresh temporary folder every time, so it says nothing of which file this is.
    QString backendPath;
    /// Which file this is, the same on every load of it: the path on the backend, else the
    /// absolute path here. Two overlays of one file are one overlay (a reload replaces it).
    QString identity() const
    {
        return fromBackend && !backendPath.isEmpty() ? backendPath
                                                     : QFileInfo(path).absoluteFilePath();
    }
    explicit operator bool() const { return !path.isEmpty(); }
};

/// Asks where the file is when the backend is not this computer (a sheet with
/// "This computer" / "On the backend"), then opens the matching browser.
/// @p localFilter is the usual "A (*.a);;B (*.b)" list of the local dialog;
/// @p localDir its start folder. A failed fetch is reported to the user here.
PickedTextFile pickTextFileForOverlay(QWidget *host, const QString &backendUrl,
                                      const QString &backendToken, const QString &caption,
                                      const QString &localFilter, const QString &localDir = {});

}   // namespace visivo

#endif
