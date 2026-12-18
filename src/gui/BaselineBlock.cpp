#include "BaselineBlock.h"

#include "SpectralToolParams.h"

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>

#include <algorithm>

using namespace Qt::StringLiterals;

BaselineBlock::BaselineBlock(int depth, QWidget *parent)
    : ToolParamBlock(parent)
    , m_depth(std::max(1, depth))
{
    addNote(u"Fits a baseline to the line-free channels of every pixel's spectrum and "
            u"subtracts it from the full spectrum. The result is a new cube in this "
            u"session, listed in Session Data."_s);

    addSection(u"Method"_s);
    m_method = new QComboBox;
    m_method->addItem(u"Polynomial"_s, u"polynomial"_s);
    m_method->addItem(u"Median"_s, u"median"_s);
    addRow(u"Fit"_s, m_method);
    m_order = new QSpinBox;
    m_order->setRange(0, 10);
    m_order->setValue(1);
    addRow(u"Polynomial order"_s, m_order);
    addNote(u"Median collapses the line-free range to a single per-pixel level (the same as "
            u"order 0). Higher orders chase instrumental ripples."_s);

    addSection(u"Line-free channels"_s);
    m_lineFree = new QLineEdit;
    m_lineFree->setPlaceholderText(u"e.g.  1-50, 200-300"_s);
    m_lineFree->setToolTip(u"1-based, inclusive ranges, separated by commas."_s);
    addRow(u"Ranges"_s, m_lineFree);
    addNote(u"Required. Enter spectral ranges that contain no signal: the baseline is "
            u"estimated from these channels only, and fitting on all of them would absorb "
            u"real line emission."_s);

    QPushButton *subtract = addButton(u"Subtract Baseline"_s, /*primary=*/true);
    QObject::connect(subtract, &QPushButton::clicked, this,
                     [this]() { emit subtractRequested(); });
    // Beside Subtract Baseline once a run has left its cube in Workspace Exports.
    m_open = addButton(u"Open"_s);
    m_open->hide();
    QObject::connect(m_open, &QPushButton::clicked, this, [this]() { emit openRequested(); });
    QObject::connect(m_method, &QComboBox::currentIndexChanged, this,
                     [this]() { updateOrderEnabled(); });
    updateOrderEnabled();
}

void BaselineBlock::setResultCube(const QString &path)
{
    if (!m_open)
        return;
    m_open->setVisible(!path.isEmpty());
    m_open->setToolTip(path.isEmpty()
                               ? QString()
                               : tr("Open the baseline-subtracted cube in a new cube window.\n%1")
                                         .arg(path));
}

void BaselineBlock::updateOrderEnabled()
{
    m_order->setEnabled(m_method->currentData().toString() == u"polynomial"_s);
}

std::optional<BaselineBlock::Request> BaselineBlock::request()
{
    const QString text = m_lineFree->text().trimmed();
    if (text.isEmpty()) {
        setStatus(tr("Line-free channels are required: enter at least one range with no "
                     "signal, such as 1-50, 200-300."),
                  /*error=*/true);
        m_lineFree->setFocus();
        return std::nullopt;
    }
    QString problem;
    Request r;
    r.lineFree = visivo::spectral::parseLineFreeRanges(text, m_depth, problem);
    if (problem.isEmpty() && r.lineFree.isEmpty())
        problem = tr("No channel range found in \"%1\".").arg(text);
    if (!problem.isEmpty()) {
        setStatus(problem, /*error=*/true);
        return std::nullopt;
    }
    setStatus({});
    r.method = m_method->currentData().toString();
    r.polyOrder = m_order->value();
    return r;
}

void BaselineBlock::setBusy(bool busy)
{
    setRunnable(!busy, busy ? tr("A baseline is being subtracted.") : QString());
    m_method->setEnabled(!busy);
    m_lineFree->setEnabled(!busy);
    m_order->setEnabled(!busy && m_method->currentData().toString() == u"polynomial"_s);
}
