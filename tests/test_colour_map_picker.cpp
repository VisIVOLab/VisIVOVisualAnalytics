// test_colour_map_picker.cpp
// The one colour-map list (issue #997): the six curated maps, a separator and
// "More maps…"; the current map on top when it is not one of the six; MinMax
// never listed.

#include "ColourMapPicker.h"

#include <QApplication>
#include <QComboBox>
#include <QSignalSpy>
#include <QTest>

using namespace Qt::StringLiterals;
namespace cm = visivo::colourmap;

namespace {

QStringList texts(const QComboBox &c)
{
    QStringList t;
    for (int i = 0; i < c.count(); ++i)
        t << c.itemText(i);
    return t;
}

}   // namespace

class TestColourMapPicker : public QObject
{
    Q_OBJECT
private slots:
    void fillGivesSixSeparatorMoreMaps()
    {
        QComboBox c;
        cm::fill(&c);
        QCOMPARE(c.count(), 8);   // six maps, the separator, More maps…
        for (int i = 0; i < 6; ++i)
            QCOMPARE(c.itemText(i), cm::curated().at(i));
        QVERIFY(c.itemText(6).isEmpty());   // the separator
        QCOMPARE(c.itemText(7), cm::moreMapsLabel());
        QVERIFY(!texts(c).contains(u"MinMax"_s));
    }

    void aCuratedMapAddsNothing()
    {
        QComboBox c;
        cm::fill(&c);
        cm::show(&c, u"Viridis"_s);
        QCOMPARE(c.count(), 8);
        QCOMPARE(c.currentText(), u"Viridis"_s);
    }

    void aCustomMapIsOnTopAndReplacedByTheNext()
    {
        QComboBox c;
        cm::fill(&c);
        cm::show(&c, u"Rainbow"_s);
        QCOMPARE(c.count(), 9);
        QCOMPARE(c.itemText(0), u"Rainbow"_s);
        QCOMPARE(c.currentText(), u"Rainbow"_s);
        cm::show(&c, u"Glow"_s);   // a newer pick replaces it
        QCOMPARE(c.count(), 9);
        QCOMPARE(c.itemText(0), u"Glow"_s);
        cm::show(&c, u"Gray"_s);   // a curated map: the list goes back to eight rows
        QCOMPARE(c.count(), 8);
        QCOMPARE(c.currentText(), u"Gray"_s);
    }

    void aKeptCustomEntryStaysWhileACuratedMapShows()
    {
        QComboBox c;
        cm::fill(&c);
        cm::show(&c, u"Plasma"_s, u"Rainbow"_s);
        QCOMPARE(c.itemText(0), u"Rainbow"_s);
        QCOMPARE(c.currentText(), u"Plasma"_s);
    }

    void minMaxIsNeverAnEntry()
    {
        QComboBox c;
        cm::fill(&c);
        cm::show(&c, u"MinMax"_s, u"MinMax"_s);
        QCOMPARE(c.count(), 8);
        QVERIFY(!texts(c).contains(u"MinMax"_s));
        QVERIFY(!cm::isListable(u"MinMax"_s));
        QVERIFY(!cm::isListable(QString()));
    }

    void aNameTheListCannotHoldLeavesTheComboAlone()
    {
        QComboBox c;
        cm::fill(&c);
        cm::show(&c, u"Magma"_s);
        cm::show(&c, u"MinMax"_s);
        cm::show(&c, u"NoSuchMap"_s);
        QCOMPARE(c.count(), 8);
        QCOMPARE(c.currentText(), u"Magma"_s);
    }

    void showingAMapEmitsNothing()
    {
        QComboBox c;
        cm::fill(&c);
        QSignalSpy spy(&c, &QComboBox::currentTextChanged);
        cm::show(&c, u"Rainbow"_s);
        cm::show(&c, u"Magma"_s);
        QCOMPARE(spy.count(), 0);
    }

    void wheelAndStepKeysStopAtTheLastRealMap()
    {
        QComboBox c;
        cm::fill(&c);
        c.show();
        cm::show(&c, u"Gray"_s);   // the last real map, More maps… is next
        QSignalSpy activated(&c, &QComboBox::textActivated);

        // Wheel down, Down, PageDown and End: nothing past Gray.
        QWheelEvent down(QPointF(5, 5), QPointF(5, 5), QPoint(), QPoint(0, -120), Qt::NoButton,
                         Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(&c, &down);
        QCOMPARE(c.currentText(), u"Gray"_s);
        for (const Qt::Key k : { Qt::Key_Down, Qt::Key_PageDown, Qt::Key_End }) {
            QTest::keyClick(&c, k);
            QCOMPARE(c.currentText(), u"Gray"_s);
        }
        QCOMPARE(activated.count(), 0);

        // Up still steps, over the real maps, and says so as the combo does.
        QTest::keyClick(&c, Qt::Key_Up);
        QCOMPARE(c.currentText(), u"CoolWarm"_s);
        QCOMPARE(activated.count(), 1);
        QTest::keyClick(&c, Qt::Key_End);   // the end is the last real map, not More maps…
        QCOMPARE(c.currentText(), u"Gray"_s);
        QTest::keyClick(&c, Qt::Key_Home);
        QCOMPARE(c.currentText(), u"Inferno"_s);
        QTest::keyClick(&c, Qt::Key_Up);    // and the first is a stop too
        QCOMPARE(c.currentText(), u"Inferno"_s);
    }

    void moreMapsIsARequestNotAMap()
    {
        QVERIFY(cm::isMoreMaps(u"More maps…"_s));
        QVERIFY(!cm::isMoreMaps(u"Inferno"_s));
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    TestColourMapPicker t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_colour_map_picker.moc"
