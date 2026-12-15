#ifndef IMAGEFITWIDGETS_H
#define IMAGEFITWIDGETS_H
// ImageFitWidgets.h
// The two widgets of the 2-D Gaussian component fit (issue #493), shared by the
// image viewer and the cube viewer:
//
//   * ImageFitSettings: the tool's parameters, shown in Inspector > Parameters
//     through the viewer's tool-settings stack (never a dock of its own): the
//     components to start from (typed, or from the point regions drawn with the
//     ordinary Point tool), which of their values are held fixed (right-click a cell), the
//     background, how errors are measured;
//   * ImageFitResultsWindow: the answer as a table (value and error of every
//     quantity per component), with the CSV export.

#include "app/ImageFitRequest.h"

#include <QPointer>
#include <QWidget>

class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;

class ImageFitSettings : public QWidget
{
    Q_OBJECT
public:
    explicit ImageFitSettings(QWidget *parent = nullptr);

    /// The components typed or filled in; empty = find `autoComponents` peaks.
    QList<visivo::imagefit::Guess> guesses() const;
    int autoComponents() const;
    visivo::imagefit::Background background() const;
    QString errorMethod() const;

    void setGuesses(const QList<visivo::imagefit::Guess> &guesses);
    void appendGuesses(const QList<visivo::imagefit::Guess> &guesses);
    void setBackground(const visivo::imagefit::Background &background);
    /// Show as changed the unit brightnesses are typed in: the peaks in the table and
    /// the background a refit starts from keep their physical value (#920).
    void rescaleBrightness(double factor);

    /// What the tool will fit ("this image", "Moment 0, channels 12-80").
    void setSourceText(const QString &text);
    /// Greys Fit out with the reason when there is no map to fit.
    void setAvailable(bool available, const QString &reason = {});
    void setBusy(bool busy);
    void setResultText(const QString &text);
    /// What Fit will do, said before it is pressed: "region Box 1" or the
    /// reason there is none.
    void setRegionText(const QString &text);
    void setHasRun(bool hasRun);

signals:
    void runRequested();
    void addPointRegionsRequested();
    void keepRegionsRequested();
    void showTableRequested();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void refreshRun();
    void appendRow(const visivo::imagefit::Guess &guess);
    void queueFontFit();
    void fitTableFont();

    QPointer<QLabel> m_source;
    QPointer<QLabel> m_region;
    QPointer<QSpinBox> m_auto;
    QPointer<QTableWidget> m_table;
    QPointer<QComboBox> m_background;
    QPointer<QComboBox> m_errors;
    QPointer<QPushButton> m_run;
    QPointer<QPushButton> m_keep;
    QPointer<QPushButton> m_show;
    QPointer<QLabel> m_hint;
    QPointer<QLabel> m_result;
    bool m_available{ true };
    bool m_busy{ false };
    bool m_hasRun{ false };
    bool m_filling{ false };
    bool m_fontFitQueued{ false };
    bool m_fittingFont{ false };
    /// The cell font of the components table, in pixels (see fitTableFont).
    int m_tableFontPx{ 11 };
    /// The background the last fit returned: a refit starts from its values.
    visivo::imagefit::Background m_lastBackground;
};

class ImageFitResultsWindow : public QWidget
{
    Q_OBJECT
public:
    /// @p provenance lines head the CSV (what was fitted, on what, when).
    ImageFitResultsWindow(const visivo::imagefit::Result &result, const QString &title,
                          const QList<QPair<QString, QString>> &provenance,
                          QWidget *parent = nullptr);

signals:
    void keepRegionsRequested();

private:
    void exportCsv();

    visivo::imagefit::Result m_result;
    QList<QPair<QString, QString>> m_provenance;
};

#endif   // IMAGEFITWIDGETS_H
