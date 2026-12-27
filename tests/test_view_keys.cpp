// VTK's default keys the app does not offer never reach a VTK view (issue #1091). The filter is
// the app's own (ViewResetKey); the view is a stand-in carrying the VTK widget's class name,
// which is all the filter reads.

#include "gui/ViewResetKey.h"

#include <QKeyEvent>
#include <QLineEdit>
#include <QtTest>

class QVTKOpenGLNativeWidget : public QWidget
{
    Q_OBJECT
public:
    using QWidget::QWidget;
    QStringList typed;

protected:
    void keyPressEvent(QKeyEvent *event) override { typed << event->text(); }
};

class TestViewKeys : public QObject
{
    Q_OBJECT
private slots:
    void initTestCase() { visivo::installViewKeys(); }

    void aVtkViewNeverSeesAKeyTheAppDoesNotOffer()
    {
        QVTKOpenGLNativeWidget view;
        QTest::keyClick(&view, Qt::Key_3);
        for (const Qt::Key key : { Qt::Key_W, Qt::Key_S, Qt::Key_P, Qt::Key_E, Qt::Key_Q,
                                   Qt::Key_J, Qt::Key_T, Qt::Key_F, Qt::Key_U })
            QTest::keyClick(&view, key);
        QCOMPARE(view.typed, QStringList());
        QTest::keyClick(&view, Qt::Key_R);
        QTest::keyClick(&view, Qt::Key_R, Qt::ShiftModifier);
        QTest::keyClick(&view, Qt::Key_Plus);
        QTest::keyClick(&view, Qt::Key_Minus);
        view.typed.removeAll(QString());   // the Shift press itself
        QCOMPARE(view.typed.size(), 4);
    }

    /// The cube's 2-D panes undo a region edit from the key press itself.
    void undoAndRedoReachTheView()
    {
        QVTKOpenGLNativeWidget view;
        for (const QKeySequence::StandardKey standard : { QKeySequence::Undo, QKeySequence::Redo }) {
            const QKeyCombination chord = QKeySequence(standard)[0];
            QKeyEvent press(QEvent::KeyPress, chord.key(), chord.keyboardModifiers());
            QApplication::sendEvent(&view, &press);
        }
        QCOMPARE(view.typed.size(), 2);
    }

    void otherWidgetsKeepTheirLetters()
    {
        QWidget window;
        auto *field = new QLineEdit(&window);
        QTest::keyClicks(field, QStringLiteral("3wsp"));
        QCOMPARE(field->text(), QStringLiteral("3wsp"));
    }
};

QTEST_MAIN(TestViewKeys)
#include "test_view_keys.moc"
