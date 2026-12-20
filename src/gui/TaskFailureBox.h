#ifndef TASK_FAILURE_BOX_H
#define TASK_FAILURE_BOX_H
// TaskFailureBox.h
// The reason a backend task failed, put in front in a warning box.
//
// The box is not blocking (a completion handler that waits in a box of its own
// can outlive its window): it is modal to @p parent, deletes itself, and has a
// title. @p title is the window's (Qt keeps none on a message box on macOS),
// and @p headline (what failed, in a few words, naming the tool) is the bold
// line there, so it stands on its own. @p detail is the backend's own message.
// Progress itself is the run strip's business (ToolRunStrip.h), never a box.

#include <QMessageBox>
#include <QString>
#include <QWidget>

namespace visivo {

inline QMessageBox *showTaskFailure(QWidget *parent, const QString &title,
                                    const QString &headline, const QString &detail)
{
    auto *box = new QMessageBox(QMessageBox::Warning, title, headline, QMessageBox::Ok, parent);
    if (!detail.isEmpty())
        box->setInformativeText(detail);
    box->setWindowModality(parent ? Qt::WindowModal : Qt::ApplicationModal);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->open();
    box->raise();
    return box;
}

}   // namespace visivo

#endif   // TASK_FAILURE_BOX_H
