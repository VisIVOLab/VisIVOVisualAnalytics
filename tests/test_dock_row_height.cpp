// test_dock_row_height.cpp
// A value made of several lines in an Inspector row (the Unit row: the unit over its
// Set unit / Clear buttons) takes the height of its lines, also when a line shows after
// the row was sized: the buttons of that row were cut off in the cube window's Properties.

#include "theme/DockWidgets.h"

#include <QApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QTest>
#include <QToolButton>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace {

/// The shape of DatasetUnitControl: a label, and under it a line of buttons that is
/// shown only when there is something to press.
class TwoLineValue : public QWidget
{
public:
    explicit TwoLineValue(QWidget *parent = nullptr) : QWidget(parent)
    {
        auto *column = new QVBoxLayout(this);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(2);
        m_label = new QLabel(u"Jy/beam"_s, this);
        column->addWidget(m_label);
        setProperty("inspectorFillRow", true);
        m_buttons = new QWidget(this);
        auto *line = new QHBoxLayout(m_buttons);
        line->setContentsMargins(0, 0, 0, 0);
        line->addStretch(1);
        auto *button = new QToolButton(m_buttons);
        button->setText(u"Set unit…"_s);
        line->addWidget(button);
        column->addWidget(m_buttons);
        m_buttons->setVisible(false);
    }
    void showButtons(bool on) { m_buttons->setVisible(on); }

private:
    QLabel *m_label{ nullptr };
    QWidget *m_buttons{ nullptr };
};

}   // namespace

class TestDockRowHeight : public QObject
{
    Q_OBJECT
private slots:
    void aRowGrowsWhenTheValueShowsItsSecondLine()
    {
        QWidget page;
        auto *value = new TwoLineValue;
        QWidget *row = visivo::dock::makeKeyValueRow(u"Unit"_s, value, &page);
        auto *layout = new QVBoxLayout(&page);
        layout->addWidget(row);
        page.resize(320, 200);
        page.show();
        QCoreApplication::processEvents();
        const int oneLine = row->minimumHeight();
        QVERIFY(oneLine > 0);

        // The line of buttons shows after the row was sized (a unit typed or cleared).
        value->showButtons(true);
        QCoreApplication::processEvents();
        QVERIFY2(row->minimumHeight() > oneLine,
                 qPrintable(u"row min height %1 did not grow from %2"_s.arg(row->minimumHeight())
                                    .arg(oneLine)));
        QVERIFY(row->minimumHeight() >= value->minimumSizeHint().height());

        // And back: no empty line left under the unit.
        value->showButtons(false);
        QCoreApplication::processEvents();
        QCOMPARE(row->minimumHeight(), oneLine);
    }

    void aRowBuiltWithTheSecondLineAlreadyShownFitsIt()
    {
        QWidget page;
        auto *value = new TwoLineValue;
        value->showButtons(true);
        QWidget *row = visivo::dock::makeKeyValueRow(u"Unit"_s, value, &page);
        QVERIFY(row->minimumHeight() >= value->minimumSizeHint().height());
    }
};

QTEST_MAIN(TestDockRowHeight)
#include "test_dock_row_height.moc"
