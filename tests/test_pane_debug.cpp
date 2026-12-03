// test_pane_debug.cpp
// The opt-in timing log of the particle panes (#625): the switch and the line format.

#include "TestPaneDebug.h"

#include "app/PaneDebug.h"

#include <QTest>

using namespace Qt::StringLiterals;
using namespace visivo::panedebug;

void TestPaneDebug::switch_isOffWhenUnsetOrFalse()
{
    QVERIFY(!parseSwitch(QByteArray()));
    QVERIFY(!parseSwitch("0"));
    QVERIFY(!parseSwitch(" 0 "));
    QVERIFY(!parseSwitch("false"));
    QVERIFY(!parseSwitch("FALSE"));
    QVERIFY(!parseSwitch("off"));
}

void TestPaneDebug::switch_isOnForAnyOtherValue()
{
    QVERIFY(parseSwitch("1"));
    QVERIFY(parseSwitch("true"));
    QVERIFY(parseSwitch("yes"));
}

void TestPaneDebug::line_namesWhoWhatAndHowLong()
{
    const QString line = formatLine(1234.5, u"win 2"_s, u"scene: colour mapping"_s, 80.25);
    QVERIFY(line.startsWith(u"[pane-debug] +"_s));
    QVERIFY(line.contains(u"1234.5 ms"_s));
    QVERIFY(line.contains(u"win 2"_s));
    QVERIFY(line.contains(u"scene: colour mapping"_s));
    QVERIFY(line.endsWith(u"80.3 ms"_s) || line.endsWith(u"80.2 ms"_s));
}

void TestPaneDebug::line_aMarkHasNoDuration()
{
    const QString line = formatLine(5.0, u"window"_s, u"click: 2-pane layout"_s, -1.0);
    QVERIFY(line.contains(u"click: 2-pane layout"_s));
    // The only "ms" is the clock's.
    QCOMPARE(line.count(u" ms"_s), 1);
}

void TestPaneDebug::phase_endedTwiceIsHarmless()
{
    // Off in the test environment (or on, printing to stderr): either way it must not
    // throw or print twice; finish() then the destructor is the normal path.
    Phase phase(u"window"_s, u"a phase"_s);
    phase.finish();
    phase.finish();
    QVERIFY(true);
}
