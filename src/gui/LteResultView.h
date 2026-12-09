#ifndef LteResultView_h
#define LteResultView_h

// LteResultView.h
// What an LTE run of CO isotopologues (issue #416) answers: the table per
// region, the maps it wrote, the assumptions it rests on, and Save CSV / Open
// Map. The cube window and the image window both show it in a window of their
// own (createWindow), so both read a run the same way. The parameters are
// LteParamBlock's, in the Inspector.

#include "app/LteCoRequest.h"

#include <QPointer>
#include <QStringList>
#include <QVariantMap>
#include <QWidget>

class QLabel;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QTableWidget;

/// One finished run, as plain values: what was asked, what came back, and what
/// the CSV and the Session Data row say about it.
struct LteRun
{
    visivo::lte::Inputs inputs;
    visivo::lte::Response response;
    QStringList regionNames;
    QStringList provenance;   ///< the CSV's header lines
    QString csvBase;          ///< the CSV's default file name, without extension
    QString label13;          ///< the datasets as the user saw them
    QString labelC18o;
    QString label12;
};

class LteResultView : public QWidget
{
    Q_OBJECT
public:
    explicit LteResultView(QWidget *parent = nullptr);

    /// A non-modal window (deleted when closed) around a new view, owned by
    /// @p host; the view is returned, its window() is the dialog. One place for
    /// the frame, so the two viewers do not each build their own.
    static LteResultView *createWindow(QWidget *host);

    /// Show @p run in place of the one before.
    void showRun(const LteRun &run);

    /// The parameters of @p run for its Session Data row: the lines, the window,
    /// the assumptions and the maps it wrote, so an older row says what it was.
    static QVariantMap recordedParams(const LteRun &run);
    /// The row's label.
    static QString recordedLabel(const LteRun &run);

signals:
    /// Open one of the maps the run wrote, in a viewer of its own.
    void openMapRequested(const QString &path, const QString &label);

private:
    void saveCsv();
    void openSelectedMap();

    QPointer<QLabel> m_note;
    QPointer<QTableWidget> m_table;
    QPointer<QListWidget> m_maps;
    QPointer<QPlainTextEdit> m_assumptions;
    QPointer<QPushButton> m_csvBtn;
    QPointer<QPushButton> m_openMapBtn;
    LteRun m_run;
    bool m_have{ false };
};

#endif   // LteResultView_h
