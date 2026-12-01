// PlutoCompanionsDialog.cpp — see PlutoCompanionsDialog.h.

#include "PlutoCompanionsDialog.h"

#include "RemoteFileBrowserDialog.h"

#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;
namespace pc = visivo::plutocompanions;

namespace {

/// A warning on the heap and watched: the window it hangs from can close while
/// it is up, and a stack object its parent deletes would be destroyed twice.
void warn(QWidget *parent, const QString &text)
{
    QPointer<QMessageBox> box = new QMessageBox(QMessageBox::Warning, u"PLUTO files"_s, text,
                                                QMessageBox::Ok, parent);
    box->setTextFormat(Qt::PlainText);
    box->exec();
    delete box.data();
}

/// The files the user picks in the dialog, or nullopt (cancelled, or the parent
/// closed meanwhile). The dialog is on the heap and watched, and gone before
/// the caller sends anything: it is the parent's child, and a request that
/// pumps events must not find it still there to be deleted under it.
std::optional<pc::Choice> pick(const pc::Status &status, const QString &url,
                               const QString &token, const pc::Choice &preset, QWidget *parent)
{
    bool kept = false;
    for (const pc::Row &r : status.rows)
        kept = kept || r.how == u"saved"_s;
    QPointer<PlutoCompanionsDialog> dialog =
            new PlutoCompanionsDialog(status, url, token, preset, kept, parent);
    const int answer = dialog->exec();
    if (!dialog)
        return std::nullopt;
    std::optional<pc::Choice> chosen;
    if (answer == QDialog::Accepted)
        chosen = dialog->choice();
    delete dialog.data();
    return chosen;
}

}   // namespace

PlutoCompanionsDialog::PlutoCompanionsDialog(const pc::Status &status, const QString &backendUrl,
                                             const QString &backendToken, const pc::Choice &preset,
                                             bool allowForget, QWidget *parent)
    : QDialog(parent)
    , m_url(backendUrl)
    , m_token(backendToken)
{
    setWindowTitle(u"Files of this PLUTO run"_s);
    setMinimumWidth(620);
    auto *layout = new QVBoxLayout(this);

    QString intro = status.complete
            ? u"These are the files this output is read with."_s
            : u"This output does not open yet. %1"_s.arg(status.reason);
    intro += u"\n\nThe files are on the backend's file system. What you choose is kept for this "
             u"run folder: the next outputs of the run open without asking, and you can change "
             u"it later from the Inspector."_s;
    auto *hint = new QLabel(intro, this);
    hint->setWordWrap(true);
    hint->setTextFormat(Qt::PlainText);
    layout->addWidget(hint);

    auto *form = new QFormLayout();
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    for (const pc::Row &row : status.rows) {
        Line line;
        line.row = row;
        QString shown = row.path;
        if (row.role == u"out"_s && !preset.out.isEmpty())
            shown = preset.out;
        else if (row.role == u"grid"_s && !preset.grid.isEmpty())
            shown = preset.grid;
        else if (row.role == u"definitions"_s && !preset.definitions.isEmpty())
            shown = preset.definitions;
        line.edit = new QLineEdit(shown, this);
        line.edit->setPlaceholderText(row.required ? u"required"_s : u"optional"_s);
        line.edit->setClearButtonEnabled(true);
        auto *browseButton = new QPushButton(u"Browse…"_s, this);
        const int index = m_lines.size();
        connect(browseButton, &QPushButton::clicked, this, [this, index]() { browse(index); });
        auto *fieldRow = new QHBoxLayout();
        fieldRow->addWidget(line.edit, 1);
        fieldRow->addWidget(browseButton);
        auto *column = new QVBoxLayout();
        column->setSpacing(1);
        column->addLayout(fieldRow);
        line.how = new QLabel(this);
        line.how->setTextFormat(Qt::PlainText);
        line.how->setStyleSheet(u"color: gray;"_s);
        line.how->setText(pc::howText(row));
        column->addWidget(line.how);
        form->addRow(row.label + (row.required ? u" (required)"_s : u""_s), column);
        connect(line.edit, &QLineEdit::textChanged, this, [this]() { refreshOk(); });
        m_lines.append(line);
    }
    layout->addLayout(form);

    m_buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    m_buttons->button(QDialogButtonBox::Ok)->setText(u"Use these files"_s);
    if (allowForget) {
        auto *forget = m_buttons->addButton(u"Forget kept files"_s, QDialogButtonBox::ResetRole);
        forget->setToolTip(u"Drop the files kept for this run folder: the backend looks for "
                           u"them again next to the data."_s);
        connect(forget, &QPushButton::clicked, this, [this]() {
            m_forget = true;
            accept();
        });
    }
    connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    layout->addWidget(m_buttons);
    refreshOk();
}

void PlutoCompanionsDialog::refreshOk()
{
    QVector<QPair<QString, QString>> shown;
    for (const Line &line : m_lines)
        shown.append({ line.row.role, line.edit->text() });
    pc::Status status;
    for (const Line &line : m_lines)
        status.rows.append(line.row);
    const QStringList missing = pc::missingRequired(status, shown);
    QPushButton *ok = m_buttons->button(QDialogButtonBox::Ok);
    ok->setEnabled(missing.isEmpty());
    ok->setToolTip(missing.isEmpty() ? QString()
                                     : u"Still to choose: %1."_s.arg(missing.join(u", "_s)));
}

pc::Choice PlutoCompanionsDialog::choice() const
{
    pc::Choice chosen;
    chosen.forget = m_forget;
    for (const Line &line : m_lines) {
        const QString text = line.edit->text().trimmed();
        // Emptied a file the backend keeps for the run: forget that one.
        if (text.isEmpty() && line.row.how == u"saved"_s)
            chosen.cleared.append(line.row.role);
        if (text.isEmpty() || text == line.row.path)
            continue;
        if (line.row.role == u"out"_s)
            chosen.out = text;
        else if (line.row.role == u"grid"_s)
            chosen.grid = text;
        else if (line.row.role == u"definitions"_s)
            chosen.definitions = text;
    }
    return chosen;
}

void PlutoCompanionsDialog::browse(int row)
{
    if (row < 0 || row >= m_lines.size())
        return;
    // The backend's own file system: these are files next to the run, wherever
    // the backend is. Every file is listed: grid.out and definitions.h are not
    // data files any viewer opens.
    RemoteFileBrowserDialog browser(m_url, m_token, this);
    browser.setPurpose(u"Choose %1"_s.arg(m_lines[row].row.label));
    browser.setFileTypes({ visivo::FileType::AllFiles }, visivo::FileType::AllFiles);
    if (browser.exec() != QDialog::Accepted)
        return;
    const QString picked = browser.selectedFilePath();
    if (!picked.isEmpty())
        m_lines[row].edit->setText(picked);
}

std::optional<BackendClassifyResult> PlutoCompanionsDialog::askAndClassify(
        const BackendClient &client, const QString &path, const BackendClassifyResult &verdict,
        QWidget *parent)
{
    // The requests pump events: the window the dialog hangs from can close
    // meanwhile. The parent is looked at again after each one.
    const QPointer<QWidget> guard(parent);
    pc::Status status = verdict.plutoCompanions;
    pc::Choice preset;
    while (true) {
        const auto picked = pick(status, client.baseUrl(), client.token(), preset, parent);
        if (!picked || !guard)
            return std::nullopt;
        const pc::Choice chosen = *picked;
        BackendClassifyResult next = client.classifyFile(path, chosen);
        if (!guard)
            return std::nullopt;
        if (!next.valid) {
            warn(parent, next.error);
            if (!guard)
                return std::nullopt;
            preset = chosen;       // corrected, not retyped
            continue;
        }
        if (next.plutoCompanions.present() && !next.plutoCompanions.complete) {
            status = next.plutoCompanions;     // kept; something else is still missing
            preset = pc::Choice{};
            continue;
        }
        return next;
    }
}

std::optional<pc::Choice> PlutoCompanionsDialog::edit(const QString &path,
                                                      const QString &backendUrl,
                                                      const QString &backendToken,
                                                      QWidget *parent)
{
    const BackendClient client(backendUrl, backendToken);
    const QPointer<QWidget> guard(parent);
    pc::Status status = client.plutoCompanions(path);
    if (!guard)
        return std::nullopt;
    if (!status.valid) {
        warn(parent, status.error.isEmpty() ? u"The backend did not answer."_s : status.error);
        return std::nullopt;
    }
    pc::Choice preset;
    while (true) {
        const auto picked = pick(status, backendUrl, backendToken, preset, parent);
        if (!picked || !guard)
            return std::nullopt;
        const pc::Choice chosen = *picked;
        if (chosen.isEmpty())
            return std::nullopt;
        const pc::Status after = client.plutoCompanions(path, chosen);
        if (!guard)
            return std::nullopt;
        if (!after.valid) {
            warn(parent, after.error);
            if (!guard)
                return std::nullopt;
            preset = chosen;
            continue;
        }
        return chosen;
    }
}
