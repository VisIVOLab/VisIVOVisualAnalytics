#pragma once

#include <QDialog>
#include <QList>
#include <QPair>
#include <QSize>
#include <QString>
#include <QVector>

class QEvent;
class QKeyEvent;
class QLabel;
class QScrollArea;
class QVBoxLayout;

/// Generic result-display dialog for analytical tools.
///
/// Designed to show structured output (title, optional subtitle, multiple
/// key-value sections) in a clean, dark-themed layout consistent with the
/// VisIVO cube viewer sidebar style.
///
/// Usage (non-modal — caller must allocate on the heap):
///   auto *dlg = new ToolResultDialog(this);
///   dlg->setTitle("Noise Estimation");
///   dlg->setSubtitle("Channels 0–127  ·  region x=0..511, y=0..511");
///   dlg->addSection("Sigma", {{"Mean", "0.00123"}, {"Median", "0.00119"}, ...});
///   dlg->addSection("MAD",   {{"Mean", "0.00118"}, ...});
///   dlg->show();  // non-blocking; WA_DeleteOnClose handles cleanup
class ToolResultDialog : public QDialog
{
    Q_OBJECT
public:
    explicit ToolResultDialog(QWidget *parent = nullptr);

    /// Set the primary title shown in the header and window title bar.
    void setTitle(const QString &title);

    /// A line under the subtitle in the warning colour (the region this measurement was made on
    /// has changed since); empty hides it.
    void setStaleNote(const QString &note);

    /// Set an optional subtitle / context line shown below the title.
    /// Pass an empty string to hide the subtitle area.
    /// Hosted in the results row: tall enough for the whole of the results at the row's width,
    /// so the row opens at a height that shows them without a scroll bar (up to its own cap).
    QSize minimumSizeHint() const override;
    void setSubtitle(const QString &subtitle);

    /// Append a labeled section of key-value rows to the body.
    /// Sections are stacked vertically in the order they are added.
    /// Build the whole window from a RECORD: the exact recipe of a result
    /// window, as a plain QVariantMap that can be stored on a product and
    /// replayed later.
    ///
    /// This exists so that reopening a result from its Session Data row gives
    /// back the SAME window, not a reconstruction that resembles it. Deriving
    /// the layout from the product's provenance parameters instead produced a
    /// visibly different window — one flat list where there had been a Sigma
    /// and a MAD section, keys reading "σ mean" instead of "Mean", and the
    /// product's label in place of the tool's title (user report). One record,
    /// one code path, no second opinion.
    ///
    /// Shape:
    /// @code
    /// { "title": "Noise Estimation",
    ///   "subtitle": "Channels 0..397 …",
    ///   "sections": [ { "title": "Sigma",
    ///                   "rows": [ ["Mean", "0.0034779168"], … ] }, … ] }
    /// @endcode
    void applyRecord(const QVariantMap &record);

    /// Assemble a record. Sections are given in display order; each row is a
    /// label/value pair, also in display order (a QVariantMap would sort them).
    static QVariantMap makeRecord(
            const QString &title, const QString &subtitle,
            const QList<QPair<QString, QList<QPair<QString, QString>>>> &sections);

    void addSection(const QString &sectionTitle,
                    const QList<QPair<QString, QString>> &rows);

protected:
    /// Sees ResultPlotRow::kHostedProperty set: the result is a tab of the row under the image
    /// (#883), which closes it; it keeps no Close button, size grip or side-sheet placement.
    bool event(QEvent *event) override;
    /// A hosted result is closed by its tab, not by Esc or Enter.
    void done(int result) override;
    /// Esc and Enter go on to the window (a tool armed there) instead of closing a hosted page.
    void keyPressEvent(QKeyEvent *event) override;
    /// On first show, anchor the dialog to the right edge of the parent
    /// window so it reads as a side-sheet rather than a free-floating popup.
    void showEvent(QShowEvent *event) override;
    /// A result hosted in the row lays its sections out in the room the window has: the scroll
    /// area's viewport tells when that changes.
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    /// One section as given to addSection: the widgets are built from these, so a window that
    /// changes size can lay the same rows out again.
    struct SectionData
    {
        QString title;
        QList<QPair<QString, QString>> rows;
    };
    /// Build the body for the room there is: stacked boxes in a side sheet; side by side, in
    /// as many columns as the height asks for, with the notes as paragraphs under them in a
    /// tab or window of the row (ResultGridPlan.h). Does nothing when what it would build is
    /// what stands.
    void rebuild();
    bool hosted() const;

    QLabel      *m_titleLabel    { nullptr };
    QLabel      *m_subtitleLabel { nullptr };
    QLabel      *m_staleLabel    { nullptr };
    QWidget     *m_header        { nullptr };
    QVBoxLayout *m_bodyLayout    { nullptr };
    QWidget     *m_content       { nullptr };   ///< the sections and notes; rebuilt as a whole
    QWidget     *m_footer        { nullptr };
    QScrollArea *m_scroll        { nullptr };
    QList<SectionData> m_data;
    int          m_neededHeight { 0 };          ///< hosted: the height the whole content needs
    QString      m_builtKey;                    ///< what m_content was built for
    bool         m_anchored      { false };
};
