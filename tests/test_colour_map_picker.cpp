// test_colour_map_picker.cpp
// The one colour-map list (issue #997): the six curated maps, a separator and
// "More maps…"; the current map on top when it is not one of the six; MinMax
// never listed.

#include "ColourMapPicker.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QProxyStyle>
#include <QSignalSpy>
#include <QWheelEvent>
#include <QTest>

using namespace Qt::StringLiterals;
namespace cm = visivo::colourmap;

namespace {

// A style that turns wheel scrolling on, as Linux and Windows have it.
class WheelStyle : public QProxyStyle
{
public:
    int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr,
                  QStyleHintReturn *returnData = nullptr) const override
    {
        if (hint == SH_ComboBox_AllowWheelScrolling)
            return 1;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }
};

void sendWheel(QWidget *w, int dy)
{
    QWheelEvent ev(QPointF(5, 5), w->mapToGlobal(QPointF(5, 5)), QPoint(), QPoint(0, dy),
                   Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QApplication::sendEvent(w, &ev);
}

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

    void aWheelTurnStopsAtTheLastRealMap()
    {
        QComboBox c;
        c.setStyle(new WheelStyle);   // the platform's own choice is off on macOS
        cm::fill(&c);
        int asked = 0;
        cm::bindMoreMaps(&c, &c, [&asked]() { ++asked; });
        c.show();
        cm::show(&c, u"Gray"_s);   // the last real map, More maps… is next
        QSignalSpy activated(&c, &QComboBox::textActivated);

        sendWheel(&c, -120);   // down: nothing past Gray, and the picker stays shut
        QCOMPARE(c.currentText(), u"Gray"_s);
        QCOMPARE(asked, 0);
        QVERIFY(!cm::stepping(&c));

        sendWheel(&c, 120);    // up still steps, over the real maps
        QCOMPARE(c.currentText(), u"CoolWarm"_s);
        QCOMPARE(activated.last().at(0).toString(), u"CoolWarm"_s);   // as the combo does
        sendWheel(&c, -120);
        QCOMPARE(c.currentText(), u"Gray"_s);
        QCOMPARE(asked, 0);
    }

    void stepKeysNeverOpenThePicker()
    {
        // What a key does on a closed combo is the platform's (a step, or the popup);
        // either way it must not end on More maps… nor ask for the picker.
        QComboBox c;
        cm::fill(&c);
        int asked = 0;
        cm::bindMoreMaps(&c, &c, [&asked]() { ++asked; });
        c.show();
        cm::show(&c, u"Gray"_s);
        for (const Qt::Key k : { Qt::Key_Down, Qt::Key_PageDown, Qt::Key_End }) {
            QTest::keyClick(&c, k);
            c.hidePopup();
            QVERIFY(!cm::isMoreMaps(c.currentText()));
            QCOMPARE(asked, 0);
        }
    }

    void pickingMoreMapsInThePopupAsksForThePicker()
    {
        // The popup selects the entry and then activates it, and the picker must hear it
        // although the combo's text has changed by then.
        QComboBox c;
        cm::fill(&c);
        c.show();
        cm::show(&c, u"Viridis"_s);
        int asked = 0;
        QString textWhenAsked;
        cm::bindMoreMaps(&c, &c, [&]() { ++asked; textWhenAsked = c.currentText(); });
        c.showPopup();
        QTest::keyClick(c.view(), Qt::Key_End);
        QTest::keyClick(c.view(), Qt::Key_Return);
        QCOMPARE(asked, 1);
        QVERIFY(cm::isMoreMaps(textWhenAsked));   // the opener puts the combo back itself
        c.hidePopup();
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
