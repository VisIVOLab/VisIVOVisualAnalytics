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
//     behind is only the plot window, which the tool closes (the Session Data
//     row stays, as a region's statistics row does; removing it closes its plot).
//
// What differs between the viewers (how a pixel is labelled on the sky, how a
// product is registered) comes in through the Request's callbacks.

#include "PathPlotBook.h"
#include "RegionModel.h"
#include "app/BackendClient.h"

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>
#include <QWidget>

#include <functional>
#include <set>

class QLabel;
class QPushButton;
class QSpinBox;
class ProfileWidget;

class PathProfileSettings : public QWidget
{
    Q_OBJECT
public:
    /// @p cube adds the Plane row; the PV button cuts in this cube, or (an image) in the linked cubes.
    explicit PathProfileSettings(bool cube, QWidget *parent = nullptr);

    /// The sampling width, in pixels.
    int widthPixels() const;
    /// The path being profiled ("Polyline 1: 4 vertices, 120.4 px"), or what to do.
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

signals:
    void measureRequested();
    void pvRequested();
    void widthChanged(int widthPixels);

private:
    void refreshWidthText();
    void refreshButtons();

    bool m_cube;
    QPointer<QLabel> m_path;
    QPointer<QLabel> m_channel;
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
    };

    /// @p cube chooses the settings page (image or cube); @p parent owns it all.
    PathProfileTool(bool cube, QWidget *parent);

    PathProfileSettings *settings() const { return m_settings; }

    /// Run the profile. A request still running is superseded: its answer is dropped.
    void measure(const Request &request);

    /// Close the plot windows of paths that are no longer in the list. The kept
    /// profile row stays in Session Data, like a region's statistics row: it is
    /// the record of a measurement, and its origin puts the path back (Undo of
    /// a deleted region likewise brings the region, not the plot, back).
    void closePlotsExcept(const std::set<int> &liveRegionIds);
    /// The profile row @p productId was removed from Session Data: the plot that
    /// shows its numbers goes with it, and its arrays are freed.
    void forgetProduct(const QString &productId);
    /// Close every plot window (the window is closing, or the dataset changed).
    void closeAllPlots();

private:
    void show(const Request &request, const BackendRegionProfileResult &p);

    QPointer<PathProfileSettings> m_settings;
    PathPlotBook<ProfileWidget> m_plots;
    QWidget *m_plotParent{ nullptr };
    int m_generation{ 0 };
};

#endif // PATHPROFILETOOL_H
