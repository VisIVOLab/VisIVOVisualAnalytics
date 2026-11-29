#include "ClusterConnectDialog.h"

#include "app/ClusterConnection.h"

#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

ClusterConnectDialog::ClusterConnectDialog(ClusterConnection *connection, QWidget *parent)
    : QDialog(parent), m_connection(connection)
{
    const QString name = connection->profile().name;
    setWindowTitle(u"VisIVO Visual Analytics — %1"_s.arg(name));
    resize(640, 360);

    auto *layout = new QVBoxLayout(this);
    m_status = new QLabel(u"Connecting to %1 (%2)…"_s.arg(name, connection->profile().sshTarget()), this);
    m_status->setWordWrap(true);
    layout->addWidget(m_status);
    m_log = new QPlainTextEdit(this);
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(2000);
    layout->addWidget(m_log, 1);
    m_cancel = new QPushButton(u"Cancel"_s, this);
    layout->addWidget(m_cancel, 0, Qt::AlignRight);

    QObject::connect(connection, &ClusterConnection::message, this,
                     [this](const QString &text) { m_log->appendPlainText(text); });
    // The step it is on, in the line above the log: the queue wait (with
    // SLURM's reason), the image pull, the start of the backend.
    QObject::connect(connection, &ClusterConnection::progress, this, [this, name](const QString &text) {
        if (!m_finished)
            m_status->setText(u"%1: %2"_s.arg(name, text));
    });
    QObject::connect(connection, &ClusterConnection::connected, this, [this]() {
        m_finished = true;
        accept();
    });
    QObject::connect(connection, &ClusterConnection::failed, this, [this, name](const QString &reason) {
        if (m_stopRequested)   // a Cancel is already closing it down
            return;
        m_finished = true;
        m_status->setText(u"Could not connect to %1.\n\n%2"_s.arg(name, reason));
        m_log->appendPlainText(reason);
        // Whatever was submitted is cancelled now, not when the window closes;
        // the window stays alive meanwhile and the button says Close once it is done.
        m_stopRequested = true;
        m_cancel->setEnabled(false);
        m_log->appendPlainText(u"Closing the tunnel and cancelling the job…"_s);
        m_connection->stop();
    });
    QObject::connect(connection, &ClusterConnection::stopped, this, [this]() {
        if (m_closeWhenStopped) {
            QDialog::reject();
            return;
        }
        m_cancel->setText(u"Close"_s);
        m_cancel->setEnabled(true);
    });
    QObject::connect(m_cancel, &QPushButton::clicked, this, &ClusterConnectDialog::reject);
}

void ClusterConnectDialog::reject()
{
    // Close, after a failure: the job is already cancelled.
    if (m_connection->isStopped()) {
        QDialog::reject();
        return;
    }
    if (m_stopRequested)
        return;   // already closing down: the window closes when that is done
    // Cancel, the title bar's close button and Esc while connecting: the
    // tunnel and the job are closed first, without freezing the window.
    m_finished = true;
    m_stopRequested = true;
    m_closeWhenStopped = true;
    m_cancel->setEnabled(false);
    m_status->setText(u"Cancelling: closing the tunnel and the job…"_s);
    m_connection->stop();
}

int ClusterConnectDialog::exec()
{
    QTimer::singleShot(0, m_connection, &ClusterConnection::start);
    return QDialog::exec();
}
