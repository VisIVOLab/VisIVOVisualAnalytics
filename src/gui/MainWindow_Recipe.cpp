#include "MainWindow.h"

#include "FileSheet.h"
#include "Settings.h"
#include "ToolResultDialog.h"
#include "app/BackendClient.h"
#include "app/RecipeReplay.h"

#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonDocument>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QStatusBar>
#include <QtConcurrent>

using namespace Qt::StringLiterals;
namespace rec = visivo::recipe;

namespace {

/// What the replay brought back, step by step, for the report and the saved file.
struct ReplayOutcome
{
    QString error;                       ///< the dataset could not be opened
    QStringList status;                  ///< one per plan step
    QStringList detail;
    QJsonArray answers;                  ///< the JSON answer of each step that ran, null otherwise
};

ReplayOutcome runReplay(const rec::Plan &plan, const QString &url, const QString &token)
{
    ReplayOutcome out;
    BackendClient client(url, token);
    const BackendOpenDatasetResult opened = client.openDataset(plan.datasetPath);
    if (!opened.valid) {
        out.error = opened.error.isEmpty() ? u"The dataset could not be opened."_s : opened.error;
        return out;
    }
    // Whatever happens below, the dataset opened for the replay is closed again: it is
    // the replay's own, nobody else holds it.
    for (const rec::Step &step : plan.steps) {
        if (step.kind != rec::StepKind::Replayable) {
            out.status << u"not replayed"_s;
            out.detail << step.reason;
            out.answers.append(QJsonValue());
            continue;
        }
        const BackendRouteAnswer reply = client.postRoute(
                rec::resolvedRoute(step, opened.datasetId),
                rec::resolvedRequest(step, opened.datasetId));
        out.status << (reply.ok ? u"done"_s : u"failed"_s);
        out.detail << (reply.ok ? rec::summarise(reply.answer) : reply.error);
        out.answers.append(reply.ok ? QJsonValue(reply.answer) : QJsonValue());
    }
    QString closeError;
    client.closeDataset(opened.datasetId, closeError);
    return out;
}

}   // namespace

void MainWindow::replayRecipe()
{
    const QString path = visivo::runFileSheet(
            this, visivo::FileSheetKind::OpenFile, u"Replay Recipe"_s, QString(),
            u"VisIVO recipes (*.json);;All files (*)"_s);
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, u"Replay Recipe"_s, u"Cannot open file:\n%1"_s.arg(path));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    file.close();
    if (!doc.isObject()) {
        QMessageBox::warning(this, u"Replay Recipe"_s,
                             u"%1 is not a recipe: %2"_s.arg(QFileInfo(path).fileName(),
                                                             parseError.errorString()));
        return;
    }
    const rec::Plan plan = rec::parseRecipe(doc.object());
    if (!plan.valid) {
        QMessageBox::warning(this, u"Replay Recipe"_s, plan.error);
        return;
    }
    if (plan.replayable() == 0) {
        QMessageBox::information(
                this, u"Replay Recipe"_s,
                u"None of the recipe's steps can be replayed from the record alone:\n\n%1"_s.arg(
                        rec::confirmationText(plan)));
        return;
    }

    // Nothing is sent before the user has seen every step.
    QMessageBox confirm(QMessageBox::Question, u"Replay Recipe"_s,
                        u"Replay %1 of %2 recorded step(s) of \"%3\"?"_s
                                .arg(plan.replayable())
                                .arg(plan.steps.size())
                                .arg(plan.productLabel.isEmpty() ? QFileInfo(path).fileName()
                                                                 : plan.productLabel),
                        QMessageBox::NoButton, this);
    confirm.setInformativeText(
            u"The steps are posted to the backend in use, on the dataset opened again from the "
            u"recipe. The answers are shown, not added to Session Data."_s);
    confirm.setDetailedText(rec::confirmationText(plan));
    QPushButton *go = confirm.addButton(u"Replay"_s, QMessageBox::AcceptRole);
    confirm.addButton(QMessageBox::Cancel);
    confirm.exec();
    if (confirm.clickedButton() != go)
        return;

    this->statusBar()->showMessage(u"Replaying the recipe…"_s, 0);
    const QString url = this->settings->getBackendUrl();
    const QString token = this->settings->getBackendToken();
    auto *watcher = new QFutureWatcher<ReplayOutcome>(this);
    QPointer<MainWindow> self(this);
    QObject::connect(watcher, &QFutureWatcher<ReplayOutcome>::finished, this,
                     [self, watcher, plan, path]() {
        const ReplayOutcome outcome = watcher->result();
        watcher->deleteLater();
        if (!self)
            return;
        self->statusBar()->clearMessage();
        if (!outcome.error.isEmpty()) {
            QMessageBox::warning(self, u"Replay Recipe"_s,
                                 u"The dataset of the recipe could not be opened:\n%1\n\n%2"_s.arg(
                                         plan.datasetPath, outcome.error));
            return;
        }
        QList<QPair<QString, QString>> rows;
        int number = 0;
        for (const rec::Step &step : plan.steps) {
            rows.append({ u"%1. %2"_s.arg(++number).arg(step.route),
                          u"%1: %2"_s.arg(outcome.status.value(number - 1),
                                          outcome.detail.value(number - 1)) });
        }
        auto *dialog = new ToolResultDialog(self);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setTitle(u"Recipe replay"_s);
        dialog->setSubtitle(u"%1  ·  %2"_s.arg(QFileInfo(path).fileName(), plan.datasetPath));
        dialog->addSection(u"Steps"_s, rows);
        dialog->show();

        // The answers are the result of a replay; offer them as a file.
        QMessageBox save(QMessageBox::Question, u"Replay Recipe"_s,
                         u"Save the answers of the replayed steps as a JSON file?"_s,
                         QMessageBox::NoButton, self);
        QPushButton *yes = save.addButton(u"Save…"_s, QMessageBox::AcceptRole);
        save.addButton(u"Not now"_s, QMessageBox::RejectRole);
        save.exec();
        if (!self || save.clickedButton() != yes)
            return;
        const QString target = visivo::runFileSheet(
                self, visivo::FileSheetKind::SaveFile, u"Save Replay Answers"_s,
                QFileInfo(path).completeBaseName() + u"_replay.json"_s, u"JSON (*.json)"_s);
        if (target.isEmpty() || !self)
            return;
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly)) {
            QMessageBox::warning(self, u"Replay Recipe"_s, u"Cannot write %1"_s.arg(target));
            return;
        }
        QJsonArray steps;
        for (int i = 0; i < plan.steps.size(); ++i)
            steps.append(QJsonObject{ { u"route"_s, plan.steps.at(i).route },
                                      { u"status"_s, outcome.status.value(i) },
                                      { u"answer"_s, outcome.answers.at(i) } });
        out.write(QJsonDocument(QJsonObject{ { u"schema"_s, u"visivo-recipe-replay/1"_s },
                                             { u"recipe"_s, QFileInfo(path).fileName() },
                                             { u"steps"_s, steps } })
                          .toJson());
    });
    watcher->setFuture(QtConcurrent::run([plan, url, token]() { return runReplay(plan, url, token); }));
}
