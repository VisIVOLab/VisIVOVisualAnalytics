// The cube viewer's row of results (#948) — partial class of vtkWindowCube.
//
// The noise estimate and the numbers a Session Data row reopens used to open as free windows
// (ToolResultDialog placed as a side sheet). The image window already keeps such numbers as tabs
// of a row under its image (ResultPlotRow, #862); the cube uses the same row, so one widget and
// one logic path hold a tool's result in both viewers: one tab per product (a second run
// replaces it), a pop-out button, closing the tab frees the dialog.
//
// The row sits under the spectrum row, in a splitter of its own: ResultPlotRow wants an outer
// splitter with exactly the view and itself, and the spectrum row has its own height rules.

#include "vtkWindowCube.h"

#include "ResultPlotRow.h"
#include "ResultPlotRowModel.h"

#include <QSplitter>

void vtkWindowCube::buildResultRow(QSplitter *outer)
{
    if (m_resultRow || !outer)
        return;
    m_resultRow = new ResultPlotRow(outer, this);
    // A result that opens or closes (its tab's X) changes the boxes of the product rows that
    // own results.
    QObject::connect(m_resultRow, &ResultPlotRow::countChanged, this,
                     [this](int) { this->refreshProductChecks(); });
}

void vtkWindowCube::addResultPlot(QWidget *result, const QString &title, const QString &key)
{
    if (!result)
        return;
    if (m_resultRow) {
        m_resultRow->addPlot(result, title, key);
        return;
    }
    result->setWindowTitle(title);
    result->show();
}

QWidget *vtkWindowCube::recordedResultTab(const QString &productId) const
{
    return m_resultRow ? m_resultRow->plotForKey(visivo::resultrow::resultKey(productId)) : nullptr;
}

void vtkWindowCube::closeRecordedResult(const QString &productId)
{
    if (m_resultRow)
        m_resultRow->closeKey(visivo::resultrow::resultKey(productId));
}
