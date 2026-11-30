#ifndef LinkedDatasetSky_h
#define LinkedDatasetSky_h

// LinkedDatasetSky.h
// The sky of a dataset for Link Views between an image window and a cube
// window (issue #522) and for the image window's axes and readout (issue #575):
// the celestial WCS of the file, read once from the header cards the backend
// serves (so it works whether the file is on this machine or not) into
// AstroUtils, which then places a pixel of one dataset on another's
// (AstroUtils::pixelToPixel, matchView) or on the sky (pixelToNative).

#include "SkyHeaderGate.h"

#include <QElapsedTimer>
#include <QString>

#include <functional>
#include <memory>

class AstroUtils;
class QObject;
struct BackendFileHeaderResult;

class LinkedDatasetSky
{
public:
    LinkedDatasetSky();
    ~LinkedDatasetSky();
    LinkedDatasetSky(const LinkedDatasetSky &) = delete;
    LinkedDatasetSky &operator=(const LinkedDatasetSky &) = delete;

    /// The dataset's sky; null when its header has no celestial solution (or
    /// could not be read). The header is fetched on the first call, with a wait
    /// cursor, and not again whether it gave a solution or not; a failed request
    /// is repeated after ten seconds. Waits on the network: only for an action the
    /// user asked for (Link Views), never from a paint or a readout (use ready()).
    AstroUtils *get(const QString &backendUrl, const QString &token, const QString &sessionId,
                    const QString &filepath);

    /// The sky if its header has arrived, null otherwise (not yet, no solution,
    /// or a failed request). Never touches the network.
    AstroUtils *ready() const { return m_astro.get(); }

    /// Starts reading the header off the GUI thread, once (and again ten seconds
    /// after a failure), if it is wanted; cheap otherwise, so a paint may call it.
    /// @p onReady runs on the GUI thread when a sky arrives, and not at all if
    /// @p owner (the window this member belongs to) is gone by then.
    void request(const QString &backendUrl, const QString &token, const QString &sessionId,
                 const QString &filepath, QObject *owner, std::function<void()> onReady);

private:
    void adopt(const BackendFileHeaderResult &header);

    std::unique_ptr<AstroUtils> m_astro;
    SkyHeaderGate m_gate;
    QElapsedTimer m_clock;   ///< the gate's time, from construction
};

#endif   // LinkedDatasetSky_h
