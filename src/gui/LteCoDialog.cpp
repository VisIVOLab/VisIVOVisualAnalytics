#include "LteCoDialog.h"

#include "ToolDialogClose.h"
#include "WindowCloseShortcut.h"
#include "theme/ToolDialogStyle.h"

#include <QCloseEvent>
#include <QHBoxLayout>
#include <QPushButton>
#include <QScrollArea>
#include <QTabWidget>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {
const QString kTitle = u"CO Isotopologues (LTE)"_s;
}

LteCoDialog::LteCoDialog(const Context &context, QWidget *parent) : QDialog(parent)
{
    setWindowTitle(kTitle);
    setStyleSheet(ToolDialogStyle::inputCss());
    resize(760, 720);
    visivo::installCloseWindowShortcut(this);

    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(16, 14, 16, 14);
    root->setSpacing(8);
    root->addWidget(ToolDialogStyle::makeBreadcrumb(this, kTitle));

    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    auto *scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    m_block = new LteParamBlock(context, scroll);
    scroll->setWidget(m_block);
    m_tabs->addTab(scroll, u"Parameters"_s);
    m_results = new LteResultView(m_tabs);
    m_tabs->addTab(m_results, u"Results"_s);

    auto *closeBtn = new QPushButton(u"Close"_s, this);
    auto *buttons = new QHBoxLayout;
    buttons->addStretch(1);
    buttons->addWidget(closeBtn);
    root->addLayout(buttons);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::close);

    connect(m_results, &LteResultView::openMapRequested, this, &LteCoDialog::openMapRequested);
    connect(m_block, &LteParamBlock::runFinished, this, [this](const LteRun &run) {
        m_results->showRun(run);
        m_tabs->setCurrentIndex(1);
        emit runRecorded(LteResultView::recordedLabel(run), LteResultView::recordedParams(run));
    });
}

void LteCoDialog::refreshHostContext(const Context &context)
{
    m_block->refreshHostContext(context);
}

void LteCoDialog::closeEvent(QCloseEvent *event)
{
    if (m_block && m_block->isBusy()
        && !visivo::confirmAbandonRunningCompute(this, kTitle, u"The LTE analysis"_s)) {
        event->ignore();
        return;
    }
    event->accept();
}
