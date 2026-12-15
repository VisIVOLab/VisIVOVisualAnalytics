#ifndef FilterFitsDialog_h
#define FilterFitsDialog_h

// FilterFitsDialog.h
// Smooth and/or shrink the image in front of the user, into a new file.
//
// Ported from the legacy client's FilterFITSDialog (ViaLactea Visual Analytics
// 1.7.4). The arithmetic moved to the backend (app/compute/imutils.py), which
// is where the three corrections live: blanks no longer eat their
// neighbourhood, the beam grows with the kernel, and a per-pixel unit is summed
// rather than averaged. What stayed here is the shape of the dialog — two
// independent actions on one file — plus what the legacy could not show,
// because it never computed it: what each choice does in arcseconds, and to
// how many pixels.

#include "BackendClient.h"
#include "LayerSourceChoice.h"

#include <QDialog>
#include <QFutureWatcher>
#include <QPointer>
#include <QString>
#include <QVariantMap>

class QCheckBox;
class QComboBox;
class QDialogButtonBox;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QSpinBox;

class FilterFitsDialog : public QDialog
{
    Q_OBJECT

public:
    /// @param path       the FITS to filter, on the BACKEND's filesystem
    /// @param pixelArcsec the image's pixel scale, for the live preview of what
    ///                   a FWHM in pixels means on the sky (0 = unknown)
    FilterFitsDialog(const QString &path, double pixelArcsec, int width, int height,
                     const QString &backendUrl, const QString &backendToken,
                     QWidget *parent = nullptr);
    /// The image viewer's form: the images it can work on (its layers), with the one
    /// to start from. The dialog names the input it uses and lets the user change it.
    FilterFitsDialog(const QList<visivo::layersource::FilterInput> &inputs, int current,
                     const QString &backendUrl, const QString &backendToken,
                     QWidget *parent = nullptr);
    ~FilterFitsDialog() override;

    /// The size and pixel scale of input @p index, when they were read after the dialog
    /// opened (the image viewer reads a layer's header in the background).
    void setInputGeometry(int index, int width, int height, double pixelArcsec);

signals:
    /// The filtered file, ready to open. The caller decides what that means:
    /// the image viewer adds it as a layer, the cube viewer opens a window.
    /// @p inputLabel names the image it was made from, @p what says what was done
    /// ("smoothed 36″ · regrid ÷2"), @p parameters are the values for a provenance row.
    void filtered(const QString &backendPath, const QString &inputLabel, const QString &what,
                  const QVariantMap &parameters);

private slots:
    void onFinished();
    void updateSummary();
    void selectInput(int index);

private:
    void buildUi();
    void accept() override;

    QList<visivo::layersource::FilterInput> m_inputs;
    int m_current{ 0 };
    /// The input being worked on, copied out of m_inputs by selectInput().
    QString m_path;
    QString m_inputLabel;
    /// The input the running filter was started on: "Image to filter" may change while it
    /// works, and its result is named and recorded after the one that ran (#920).
    QString m_runPath;
    QString m_runLabel;
    double m_pixelArcsec{ 0. };
    int m_width{ 0 };
    int m_height{ 0 };
    QString m_backendUrl;
    QString m_backendToken;

    QFutureWatcher<BackendFilterFitsResult> m_watcher;

    QPointer<QLabel> m_source;
    QPointer<QLabel> m_keepNote;
    QPointer<QComboBox> m_inputBox;
    QPointer<QCheckBox> m_smoothBox;
    QPointer<QDoubleSpinBox> m_fwhm;
    QPointer<QCheckBox> m_regridBox;
    QPointer<QSpinBox> m_factor;
    QPointer<QComboBox> m_combine;
    QPointer<QLineEdit> m_outputName;
    QPointer<QLabel> m_summary;
    QPointer<QLabel> m_status;
    QPointer<QDialogButtonBox> m_buttons;
};

#endif   // FilterFitsDialog_h
