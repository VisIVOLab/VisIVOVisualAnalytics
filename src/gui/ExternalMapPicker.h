#pragma once

// ExternalMapPicker.h
// Runs a modal file picker for Add 2-D Map to Session and hands back what was
// picked. Kept out of the window so a test can drive it with any dialog that
// has selectedFilePaths() (the real one needs a backend to list files).

#include <QDialog>
#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <optional>

namespace visivo::externalmap {

/// Run @p dialog (a child of @p owner, allocated with new) and return the paths
/// it selected: empty when it was cancelled, nullopt when @p owner went away
/// while it was open (Qt then deleted the dialog with it, and nothing may be
/// touched). The dialog is deleted here, after its selection is read: it must
/// NOT have WA_DeleteOnClose, which deletes it inside exec() before the
/// selection can be read.
template <class Dialog>
std::optional<QStringList> runFilePicker(QWidget *owner, Dialog *dialog)
{
    const QPointer<QWidget> ownerGuard(owner);
    const QPointer<Dialog> dialogGuard(dialog);
    const bool accepted = dialog->exec() == QDialog::Accepted;
    if (!ownerGuard || !dialogGuard)
        return std::nullopt;
    const QStringList paths = accepted ? dialog->selectedFilePaths() : QStringList{};
    delete dialog;
    return paths;
}

} // namespace visivo::externalmap
