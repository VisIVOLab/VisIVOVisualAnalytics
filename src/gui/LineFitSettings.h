#ifndef LINEFITSETTINGS_H
#define LINEFITSETTINGS_H
// LineFitSettings.h
// The controls of the spectral line fit (issue #492), shown in Inspector ▸
// Parameters through the viewer's tool-settings stack like every other
// analysis tool: how many components, each one's shape and the parameters the
// user types, fixes or drags out on the profile, the baseline. Below them the
// result of the last fit as a table.
//
// The widget holds no fit logic. It builds a visivo::linefit::MultiFitSpec,
// asks for a fit, and shows the MultiFitResult it is given; the profile does
// the fitting, the overlay and the drag.

#include "app/LineFitRequest.h"

#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QFrame;
class QLabel;
class QLineEdit;
class QPushButton;
class QResizeEvent;
class QSpinBox;
class QTableWidget;

class LineFitSettings : public QWidget
{
    Q_OBJECT
public:
    explicit LineFitSettings(QWidget *parent = nullptr);

    /// What the controls ask for. Empty text is "found by the fit".
    visivo::linefit::MultiFitSpec spec() const;
    /// Why the typed values cannot be used (not a number, ...), or empty.
    QString inputProblem() const;

    /// What is fitted ("Spectrum @ (10, 8), channels 12-95").
    void setSourceText(const QString &text);
    /// The axis titles, which say what centre and FWHM and peak are in.
    void setAxisLabels(const QString &xLabel, const QString &yLabel);
    /// Greys Fit out with the reason when there is no spectrum to fit.
    void setAvailable(bool available, const QString &reason = {});
    void setBusy(bool busy);
    void setHasFit(bool hasFit);
    /// The "Show residual" check box: the strip under the profile (kept between sessions).
    bool showResidual() const;

    /// A range dragged out on the profile for component @p index (0-based).
    void setRange(int index, double lo, double hi);
    /// Which component is waiting for a drag (-1: none), so its button shows it.
    void setPicking(int index);
    int picking() const { return m_picking; }

    /// Show a fit. An invalid one clears the table and shows its error.
    void setResult(const visivo::linefit::MultiFitResult &result);
    void clearResult();
    bool hasResult() const;

signals:
    void fitRequested();
    void clearRequested();
    void saveRequested();
    /// "Show residual" was ticked or cleared.
    void showResidualChanged(bool shown);
    /// The user asked to drag a range for component @p index (on) or let go (off).
    void pickRequested(int index, bool on);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Row
    {
        QPointer<QFrame> frame;
        QPointer<QComboBox> type;
        QPointer<QLineEdit> center, fwhm, amplitude;
        QPointer<QCheckBox> fixCenter, fixFwhm, fixAmplitude;
        QPointer<QPushButton> pick;
        QPointer<QLabel> range;
        double lo{ visivo::linefit::kUnset };
        double hi{ visivo::linefit::kUnset };
    };

    void refreshButtons();
    void refreshRows();
    void showRange(int index);
    void fitTableHeight();
    static double typed(const QLineEdit *edit, bool *ok);

    QPointer<QLabel> m_source;
    QPointer<QSpinBox> m_count;
    QPointer<QComboBox> m_baseline;
    Row m_rows[visivo::linefit::kMaxComponents];
    QPointer<QPushButton> m_fit;
    QPointer<QPushButton> m_clear;
    QPointer<QPushButton> m_save;
    QPointer<QCheckBox> m_showResidual;
    QPointer<QLabel> m_summary;
    QPointer<QLabel> m_warning;
    QPointer<QTableWidget> m_table;
    QString m_xLabel, m_yLabel;
    bool m_available{ true };
    bool m_busy{ false };
    bool m_hasFit{ false };
    int m_picking{ -1 };
    /// The viewport width and first column width the rows were last fitted for.
    QSize m_fittedFor{ -1, -1 };
};

#endif   // LINEFITSETTINGS_H
