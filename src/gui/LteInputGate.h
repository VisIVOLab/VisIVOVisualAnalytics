#ifndef LteInputGate_h
#define LteInputGate_h
// LteInputGate.h
// Keeps "CO Isotopologues (LTE)" greyed until the session holds two inputs (issue #885):
// two cubes, or line maps in K km/s or K, counted with the same test the Parameters block
// uses to fill its lists (visivo::lte::countInputs).
//
// One per window that has the command (image and cube viewer). It lists the backend session
// in the background and asks again, after a short wait, whenever a dataset is opened or
// closed anywhere (SessionDatasetEvents), so the command follows the session and not only
// this window's own dataset. The gate itself is CommandGate::lteInputs, the same words on
// the tooltip of the Tools menu and of Inspector > Analysis.

#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>

class QAction;

class LteInputGate : public QObject
{
    Q_OBJECT
public:
    explicit LteInputGate(QAction *action, QObject *parent = nullptr);
    ~LteInputGate() override;

    /// The backend session to list. Looks again when it changes.
    void setSession(const QString &backendUrl, const QString &backendToken,
                    const QString &sessionId);

    /// Applies the gate to the action: greyed without a backend dataset in this window
    /// (@p hasDataset false) or without two inputs in the session. A tool that is on stays
    /// clickable, to switch it off.
    void apply(bool hasDataset);

    /// Inputs the last listing found; -1 while not known (no answer yet, or the listing
    /// failed): the command is then left on, and the block does the real check.
    int inputCount() const { return m_inputs; }

private slots:
    void listNow();

private:
    QPointer<QAction> m_action;
    QString m_url, m_token, m_session;
    int m_inputs = -1;
    bool m_hasDataset = false;
    quint64 m_generation = 0;   ///< an answer older than the last request is dropped
    int m_subscription = 0;
    bool m_retried = false;     ///< a failed listing is asked once more
    QTimer m_debounce;
};

#endif   // LteInputGate_h
