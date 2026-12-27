#ifndef COLOUR_SHEET_H
#define COLOUR_SHEET_H
// ColourSheet.h
// A colour picker that is a sheet of the window it was asked from.
//
// QColorDialog::getColor is application modal: when the picker ends the system picks the
// window to give the key to, and the Data Hub (the application's main window) came to the
// front instead of the viewer the picker was opened from (#886), the problem the file
// panels had in #836, #855 and #878. This is the colour counterpart of runFileSheet
// (FileSheet.h): a window-modal dialog of the host, kept synchronous by a local event loop,
// and the host's window is raised and activated after it whatever the platform did.
//
// The picker is the Qt-drawn one, not the native panel: the native colour panel on macOS is
// a shared floating panel that cannot be a sheet of one window. Every colour a viewer asks
// for goes through here, so the picker looks and behaves the same in all of them.

#include "FileSheet.h"

#include <QColor>
#include <QColorDialog>
#include <QEventLoop>
#include <QPointer>
#include <QString>
#include <QWidget>

namespace visivo {

/// The picker as runColourSheet() shows it, starting on @p initial.
inline QColorDialog *makeColourPicker(QWidget *host, const QColor &initial, const QString &title,
                                      bool withAlpha = false)
{
    auto *dlg = new QColorDialog(host);
    dlg->setWindowTitle(title);
    dlg->setOption(QColorDialog::DontUseNativeDialog, true);
    dlg->setOption(QColorDialog::ShowAlphaChannel, withAlpha);
    // The colour comes after the options (#1114): one given to the constructor goes to the
    // native panel only (macOS has one), and the Qt-drawn picker built by the option above
    // then opens on black.
    if (initial.isValid())
        dlg->setCurrentColor(initial);
    return dlg;
}

/// Runs the picker as a sheet of @p host, starting on @p initial, and returns the colour the
/// user chose, or an invalid QColor when they cancelled; then raises @p host's window.
/// @p withAlpha adds the opacity slider (the colour then carries its alpha). A host that is
/// not on screen cannot carry a sheet; the picker is then an ordinary modal dialog.
///
/// The sheet runs a local event loop, so @p host can be closed from elsewhere while it is
/// up (its product removed in the Data Hub, say). Then the answer is an invalid colour, as
/// if cancelled: a caller that returns on an invalid colour (every caller does) never
/// touches its deleted `this`. While another file or colour sheet is up the answer is an
/// invalid colour too, and that sheet is raised.
inline QColor runColourSheet(QWidget *host, const QColor &initial, const QString &title,
                             bool withAlpha = false)
{
    if (anotherSheetIsUp())
        return QColor();   // one sheet at a time (FileSheet.h): the open one is raised
    const QPointer<QWidget> hostGuard(host);
    const QPointer<QColorDialog> dlg(makeColourPicker(host, initial, title, withAlpha));
    openSheet() = dlg;
    const bool sheet = host && host->isVisible() && !host->isMinimized();
    bool accepted = false;
    if (sheet) {
        // open() shows it window-modal; a local loop keeps the call synchronous like the
        // static picker it replaces.
        QEventLoop loop;
        QObject::connect(dlg.data(), &QDialog::finished, &loop, &QEventLoop::quit);
        QObject::connect(dlg.data(), &QObject::destroyed, &loop, &QEventLoop::quit);
        dlg->open();
        loop.exec();
        accepted = dlg && dlg->result() == QDialog::Accepted;
    } else {
        accepted = dlg->exec() == QDialog::Accepted;
    }
    openSheet() = nullptr;
    const QColor chosen = accepted && dlg ? dlg->selectedColor() : QColor();
    if (dlg)
        dlg->deleteLater();
    if (!hostGuard)
        return QColor();   // the host went while the sheet was up: nothing to give back to
    raiseHostWindow(hostGuard);
    return chosen;
}

}   // namespace visivo

#endif   // COLOUR_SHEET_H
