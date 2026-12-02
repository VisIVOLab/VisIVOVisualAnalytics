#pragma once

#include "LteParamBlock.h"

#include <QDialog>
#include <QPointer>
#include <QVariantMap>

class QCloseEvent;
class QTabWidget;

/**
 * The LTE analysis of CO isotopologues (issue #416) as a window of its own, for
 * the image window, which has no Inspector tool block for it yet. The cube
 * window mounts LteParamBlock in the Inspector instead. This dialog is only a
 * frame for the same two parts: the parameters (LteParamBlock, with its Run) in
 * one tab and the answer (LteResultView) in the other.
 *
 * Non-modal; a result that arrives after the dialog is gone is dropped.
 */
class LteCoDialog : public QDialog
{
    Q_OBJECT

public:
    using RegionChoice = LteParamBlock::RegionChoice;
    using Context = LteParamBlock::Context;

    explicit LteCoDialog(const Context &context, QWidget *parent = nullptr);
    /// The host's regions and spectral range as they are now, for a dialog
    /// raised again: a region drawn since is offered, a deleted one is gone. A
    /// window the user typed is kept. Ignored while a run is in flight.
    void refreshHostContext(const Context &context);

signals:
    /// Open one of the maps the run wrote, in a viewer of its own.
    void openMapRequested(const QString &path, const QString &label);
    /// A run finished: the host records it in its Session Data.
    void runRecorded(const QString &label, const QVariantMap &params);

protected:
    void closeEvent(QCloseEvent *event) override;

private:
    QPointer<QTabWidget> m_tabs;
    QPointer<LteParamBlock> m_block;
    QPointer<LteResultView> m_results;
};
