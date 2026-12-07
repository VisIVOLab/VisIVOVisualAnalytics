#ifndef DatasetUnitControl_h
#define DatasetUnitControl_h

// DatasetUnitControl.h
// The Inspector's "Unit" value: the unit of the values and where it came from,
// with "Set unit…" when the header has no BUNIT and "Clear" for a typed one
// (POST /v1/datasets/intensity_unit, issue #742). The twin of DatasetBeamControl
// on the row below it: same placement, same keep-with-the-file semantics; the
// rules and labels live in app/DatasetBeam.h.

#include <QPointer>
#include <QString>
#include <QWidget>

class QLabel;
class QToolButton;
class QWidget;

class DatasetUnitControl : public QWidget
{
    Q_OBJECT

public:
    explicit DatasetUnitControl(QWidget *parent = nullptr);

    void setDataset(const QString &backendUrl, const QString &token, const QString &datasetId);
    /// What the window shows: the unit, the note saying how it was found and
    /// its source ("header", "user", "inferred", "none"; empty when unknown).
    void setUnit(const QString &unit, const QString &note, const QString &source);
    /// The value label, so the windows keep styling and refreshing it as before.
    QLabel *label() const { return m_label; }

signals:
    /// The backend accepted a typed unit, or forgot it.
    void unitChanged(const QString &unit, const QString &note, const QString &source);

private:
    void refresh();
    void askForUnit();
    void send(const QString &unit, bool clear);

    QString m_backendUrl;
    QString m_token;
    QString m_datasetId;
    QString m_unit;
    QString m_note;
    QString m_source;
    bool m_busy{ false };

    QPointer<QLabel> m_label;
    QPointer<QWidget> m_buttons;   ///< Set unit… / Edit… and Clear, under the unit
    QPointer<QToolButton> m_setButton;
    QPointer<QToolButton> m_clearButton;
};

#endif   // DatasetUnitControl_h
