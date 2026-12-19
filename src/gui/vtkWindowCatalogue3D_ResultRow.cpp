// The results row of the 3-D catalogue window (#1005) — partial class of vtkWindowCatalogue3D.
//
// The diagnostics results (histogram, profile, phase diagram, totals, star formation), the
// black-hole history and the object properties used to open as windows of their own. They are
// tabs of the row the cube and image windows have (ResultPlotRow), under the view, hidden until
// the first result: one tab per tool or subject, a pop-out button, and a Session Data row that
// shows the tab again and, removed, frees what it holds.

#include "vtkWindowCatalogue3D.h"

#include "ResultPlotRow.h"
#include "ui_vtkWindowCatalogue3D.h"
#include "ResultPlotRowModel.h"

#include <QBoxLayout>
#include <QScopedValueRollback>
#include <QSplitter>

using namespace Qt::StringLiterals;

void vtkWindowCatalogue3D::buildResultRow()
{
    // Under the whole view area (toolbar and grid included), whatever the window shows in it:
    // every window of this class can hold a result, with or without a pane grid. The view's
    // container goes into a vertical splitter in its place; the row is hidden until a result.
    QWidget *view = ui->viewerContainer;
    auto *box = qobject_cast<QBoxLayout *>(ui->centralwidget->layout());
    if (m_resultRow || !view || !box)
        return;
    auto *outer = new QSplitter(Qt::Vertical, ui->centralwidget);
    outer->setObjectName(u"resultSplitter"_s);
    outer->setChildrenCollapsible(false);
    outer->setSizePolicy(view->sizePolicy());
    const int stretch = box->stretch(box->indexOf(view));
    box->replaceWidget(view, outer);
    if (stretch > 0)
        box->setStretchFactor(outer, stretch);
    outer->addWidget(view);
    outer->setStretchFactor(0, 1);
    m_resultRow = new ResultPlotRow(outer, this);
    m_resultTabs.setRow(m_resultRow);
    // A tab that opens or closes (its X) changes the Session Data rows of the results.
    QObject::connect(m_resultRow, &ResultPlotRow::countChanged, this,
                     [this](int) { this->refreshPaneProducts(); });
}

void vtkWindowCatalogue3D::addResultPlot(QWidget *result, const QString &title, const QString &key)
{
    if (!result)
        return;
    vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    if (host->m_resultRow) {
        {
            const QScopedValueRollback<bool> hold(host->m_resultRefreshHeld, true);
            host->m_resultRow->addPlot(result, title, key);
        }
        host->refreshPaneProducts();
        return;
    }
    // Only a window with no central layout has no row (none exists): a window of its own.
    result->setWindowTitle(title);
    result->show();
    result->raise();
}

QString vtkWindowCatalogue3D::diagnosticsProductId(CatalogueToolGate::Tool tool) const
{
    return u"diagnostics%1@%2"_s.arg(static_cast<int>(tool)).arg(this->m_copilotRouteKey);
}

void vtkWindowCatalogue3D::showResultTab(const QString &productId, const QString &label,
                                         const QString &key, QWidget *result)
{
    vtkWindowCatalogue3D *host = this->paneHostOrSelf();
    if (host != this) {
        host->showResultTab(productId, label, key, result);
        return;
    }
    if (!result)
        return;
    if (!m_resultRow) {
        result->show();   // no row (no grid): a window, as before
        result->raise();
        result->activateWindow();
        return;
    }
    // The key was bound before the tab opens: opening refreshes the Session Data rows, which look here.
    m_resultTabs.bind(productId, key, {});
    m_resultRowLabels.insert(productId, label);
    // Replacing a tab of the same key closes the old one first, which refreshes the rows: held
    // until the new tab stands, or the row bound just above would be pruned.
    {
        const QScopedValueRollback<bool> hold(m_resultRefreshHeld, true);
        if (m_resultRow->contains(result))
            m_resultRow->raisePlot(result);
        else if (m_resultRow->parkedPlot(key) == result)
            m_resultRow->restoreKey(key);
        else
            m_resultRow->addPlot(result, label, key);
    }
    this->refreshPaneProducts();
}

void vtkWindowCatalogue3D::showBlackHoleTab(QWidget *history)
{
    // One history tab per window, however it was opened (the Tools entry, or from the
    // properties of an object): a second open replaces it.
    this->showResultTab(u"bh-history@%1"_s.arg(this->m_copilotRouteKey), u"Black-hole history"_s,
                        visivo::resultrow::productTabKey(u"bh-history"_s, this->m_copilotRouteKey),
                        history);
}

void vtkWindowCatalogue3D::showObjectPropertiesTab(QWidget *properties)
{
    this->showResultTab(u"object-properties@%1"_s.arg(this->m_copilotRouteKey),
                        u"Object properties"_s,
                        visivo::resultrow::productTabKey(u"object-properties"_s,
                                                         this->m_copilotRouteKey),
                        properties);
}

void vtkWindowCatalogue3D::releaseResultTab(const QString &productId)
{
    m_resultTabs.forget(productId);   // closes the tab, so the plot and what it holds are deleted
    m_resultRowLabels.remove(productId);
    this->refreshPaneProducts();
}
