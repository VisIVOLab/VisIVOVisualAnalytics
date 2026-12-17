#ifndef PATHPROFILETOOL_H
#define PATHPROFILETOOL_H
// PathProfileTool.h
// "Profile along the path" (issue #494): the values of an image, or of the
// channel of a cube on screen, against the distance along a line or polyline
// region, averaged across a sampling width.
//
// ONE tool for the image viewer and the cube viewer, in two parts:
//
//   * PathProfileSettings, the controls: shown in Inspector > Parameters
//     through the viewer's tool-settings stack (never a dock or a dialog of
//     its own);
//   * PathProfileTool, the run: asks the backend (POST /v1/regions/profile,
//     which reads the file in small windows along the path, on a local or a
//     remote backend alike), shows the plot in a ProfileWidget (its footer
//     saves PNG and CSV) and hands the numbers to the window to keep in
//     Session Data. The backend holds nothing after the answer: a profile
//     opens no dataset and caches nothing, so what a removed region leaves
//     behind is the plot window and the Session Data rows kept from it, which
//     the tool closes and has the window remove; removing a row closes its
//     plot. Editing the path while its plot is open reads the profile again.
//
// What differs between the viewers (how a pixel is labelled on the sky, how a
// product is registered) comes in through the Request's callbacks.

#include "PathPlotBook.h"
#include "RegionModel.h"
#include "app/BackendClient.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QWidget>

#include <functional>
#include <set>

class QLabel;
class QPushButton;
class QSpinBox;
class ProfileWidget;
class SegmentedToggle;

class PathProfileSettings : public QWidget
{
    Q_OBJECT
public:
    /// @p cube adds the Plane row; the PV button cuts in this cube, or (an image) in the linked cubes.
    explicit PathProfileSettings(bool cube, QWidget *parent = nullptr);

    /// The sampling width, in pixels.
    int widthPixels() const;
    /// The path being profiled ("Polyline 1: 4 vertices, 120.4 px"), or what to do. Empty in an
    /// image window says how to draw one in the words of the Draw mode.
    void setPathText(const QString &text);
    /// The channel a cube's profile is taken in ("channel 12"); ignored for an image.
    void setChannelText(const QString &text);
    /// What one pixel of width is on the sky (arcsec), from the last profile; 0 = unknown.
    void setPixelScale(double arcsecPerPixel);
    /// Greys Measure out, with the reason in its tooltip, when there is no path.
    void setAvailable(bool available, const QString &reason = {});
    void setBusy(bool busy);
    /// The PV button: enabled when a PV can be cut along the path now.
    void setPvAvailable(bool available, const QString &reason = {});

    /// What the tool draws, in an image window (a cube takes its path from the list): a
    /// straight line or a polyline. The window arms the matching region tool (issue #860).
    bool drawsPolyline() const;
    void setDrawsPolyline(bool polyline);

signals:
    void drawShapeChanged(bool polyline);
    void measureRequested();
    void pvRequested();
    void widthChanged(int widthPixels);

private:
    void refreshWidthText();
    void refreshButtons();

    bool m_cube;
    QPointer<QLabel> m_path;
    QString m_pathText;   ///< the summary of the selected path; empty when none
    void refreshPathLabel();
    QPointer<QLabel> m_channel;
    QPointer<SegmentedToggle> m_draw;   ///< Line | Polyline; image windows only
    QPointer<QSpinBox> m_width;
    QPointer<QLabel> m_widthText;
    QPointer<QPushButton> m_measure;
    QPointer<QPushButton> m_pv;
    double m_scale{ 0.0 };
    bool m_available{ false };
    bool m_busy{ false };
    bool m_pvAvailable{ false };
    QString m_reason;
    QString m_pvReason;
};

class PathProfileTool : public QObject
{
    Q_OBJECT
public:
    struct Backend
    {
        QString url, token, session, dataset;
    };

    /// One profile to take. The callbacks are the window's part; any may be empty.
    struct Request
    {
        Backend backend;
        visivo::regions::Region path;   ///< a line of two or more vertices, in source pixels
        int channel{ -1 };              ///< cube channel (0-based); -1 for an image
        QString channelText;            ///< "channel 12", for the title (cube)
        /// "RA=… Dec=…" of source pixel (x, y); empty when the image has no sky axes.
        std::function<QString(double, double)> worldLabel;
        /// Is the path still the one measured (not deleted or moved meanwhile)?
        std::function<bool(const visivo::regions::Region &)> stillCurrent;
        /// Keep the result: a Session Data product. @p record is the rows as a
        /// ToolResultDialog record; @p params the provenance; @p origin the path.
        /// Returns the product's id, so removing that row can close its plot.
        std::function<QString(const QString &label, const QVariantMap &params,
                              const QVariantMap &record, const QVariantMap &origin)>
                keep;
        /// Set by the tool: this run re-reads a plot whose path was edited, so it
        /// replaces the rows kept before and stays quiet when it cannot read.
        bool refresh{ false };
    };

    /// @p cube chooses the settings page (image or cube); @p parent owns it all.
    PathProfileTool(bool cube, QWidget *parent);

    PathProfileSettings *settings() const { return m_settings; }

    /// Run the profile. A request still running is superseded: its answer is dropped.
    void measure(const Request &request);

    /// What removes Session Data rows (the window's own removal, which also
    /// frees what they hold). The tool calls it for the rows of a path that is gone.
    void setRowRemover(std::function<void(const QStringList &)> remover)
    {
        m_removeRows = std::move(remover);
    }

    /// Where a finished plot goes: (plot, tab title, key of its path). Without one the plot
    /// opens as a window of its own (the cube window); an image window puts it in its row of
    /// result plots (#862). The host owns the plot from then on; closing it frees it.
    void setPlotHost(std::function<void(QWidget *, const QString &, const QString &)> host)
    {
        m_plotHost = std::move(host);
    }

    /// Close the plot windows of paths that are no longer in the list, and
    /// remove the Session Data rows kept from them. Undo of the deletion brings
    /// the path back, not its plot or rows.
    void closePlotsExcept(const std::set<int> &liveRegionIds);
    /// Read again the profile of each open plot whose path was edited in the
    /// list (@p find returns a path by id, or null). Call it when the list
    /// changed and no drag is in progress, so a drag costs one read, not many.
    void remeasureMoved(const std::function<const visivo::regions::Region *(int)> &find);
    /// The profile row @p productId was removed from Session Data: the plot that
    /// shows its numbers goes with it, and its arrays are freed.
    void forgetProduct(const QString &productId);
    /// Close every plot window (the window is closing, or the dataset changed).
    void closeAllPlots();

private:
    void show(const Request &request, const BackendRegionProfileResult &p);

    QPointer<PathProfileSettings> m_settings;
    PathPlotBook<ProfileWidget> m_plots;
    QHash<int, Request> m_requests;   ///< the last request of each path, to read it again
    std::function<void(const QStringList &)> m_removeRows;
    std::function<void(QWidget *, const QString &, const QString &)> m_plotHost;
    QWidget *m_plotParent{ nullptr };
    int m_running{ 0 };             ///< runs not answered yet (the Measure button is busy)
};

#endif // PATHPROFILETOOL_H
