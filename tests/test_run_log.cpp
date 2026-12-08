// test_run_log.cpp
// See TestRunLog.h.

#include "TestRunLog.h"

#include "app/RunLog.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>

#include <cmath>
#include <vector>

using namespace Qt::StringLiterals;
namespace rl = visivo::runlog;
namespace xy = visivo::xyplot;

namespace {

QJsonArray numbers(std::initializer_list<double> values, int nullAt = -1)
{
    QJsonArray a;
    int i = 0;
    for (const double v : values)
        a.append(i++ == nullAt ? QJsonValue() : QJsonValue(v));
    return a;
}

QJsonObject column(const QString &name, const QString &kind, const QString &label,
                   const QString &unit, bool derived = false)
{
    return QJsonObject{ { u"name"_s, name }, { u"kind"_s, kind }, { u"label"_s, label },
                        { u"unit"_s, unit }, { u"derived"_s, derived } };
}

/// What the backend answers for a star-formation log.
QJsonObject sfrAnswer(std::initializer_list<double> time, std::initializer_list<double> sfr,
                      qint64 next, bool reset = false)
{
    QJsonArray redshift;
    for (const double a : time)
        redshift.append(1.0 / a - 1.0);
    return QJsonObject{
        { u"valid"_s, true },
        { u"path"_s, u"/run/sfr.txt"_s },
        { u"rows"_s, QJsonObject{ { u"time"_s, numbers(time) }, { u"sfr_gas"_s, numbers(sfr) },
                                  { u"redshift"_s, redshift } } },
        { u"columns"_s, QJsonArray{ column(u"time"_s, u"time"_s, u"Scale factor a"_s, QString()),
                                    column(u"sfr_gas"_s, u"msun_yr"_s, u"Star formation rate"_s,
                                           u"Msun/yr"_s),
                                    column(u"redshift"_s, u"derived"_s, u"Redshift z"_s,
                                           QString(), true) } },
        { u"layout_source"_s, u"preset"_s },
        { u"preset"_s, u"sfr"_s },
        { u"next_offset"_s, double(next) },
        { u"size"_s, double(next) },
        { u"fingerprint"_s, u"20:abc"_s },
        { u"reset"_s, reset },
        { u"time_kind"_s, u"scale_factor"_s },
        { u"notes"_s, QJsonArray{ u"a note"_s } },
        { u"suggested"_s,
          QJsonArray{ QJsonObject{ { u"title"_s, u"Star formation rate against redshift"_s },
                                   { u"x"_s, u"redshift"_s },
                                   { u"y"_s, QJsonArray{ u"sfr_gas"_s, u"missing"_s } },
                                   { u"logx"_s, false }, { u"logy"_s, true } },
                      QJsonObject{ { u"title"_s, u"Nothing to draw"_s }, { u"x"_s, u"nope"_s },
                                   { u"y"_s, QJsonArray{ u"sfr_gas"_s } } } } }
    };
}

rl::Log loaded(const QString &path, const QJsonObject &answer)
{
    rl::Log log;
    log.path = path;
    log.name = QFileInfo(path).fileName();
    log.apply(rl::parse(answer), 0);
    return log;
}

}   // namespace

void TestRunLog::theRequestCarriesTheOffsetTheNamesAndOnlyTheCosmologyTyped()
{
    rl::Request r;
    r.path = u"/run/sfr.txt"_s;
    r.offset = 4096;
    r.fingerprint = u"256:ab"_s;
    r.columns = { { u"a"_s, u"time"_s, QString() }, { u"m"_s, u"mass"_s, QString() } };
    r.timeKind = u"scale_factor"_s;
    QJsonObject b = rl::body(r);
    QCOMPARE(b.value(u"path"_s).toString(), u"/run/sfr.txt"_s);
    QCOMPARE(qint64(b.value(u"offset"_s).toDouble()), qint64(4096));
    QCOMPARE(b.value(u"columns"_s).toArray().size(), 2);
    QCOMPARE(b.value(u"columns"_s).toArray()[1].toObject().value(u"kind"_s).toString(), u"mass"_s);
    QCOMPARE(b.value(u"time_kind"_s).toString(), u"scale_factor"_s);
    QVERIFY(b.value(u"physical"_s).toBool());
    // Nothing typed: no cosmology goes, so the parameter file's is used.
    QVERIFY(!b.contains(u"omega0"_s) && !b.contains(u"hubble"_s));
    r.omega0 = 0.3;
    r.omegaLambda = 0.7;
    r.hubble = 0.68;
    b = rl::body(r);
    QCOMPARE(b.value(u"omega0"_s).toDouble(), 0.3);
    QCOMPARE(b.value(u"hubble"_s).toDouble(), 0.68);
}

void TestRunLog::anAnswerIsParsedWithHolesAsNaN()
{
    QJsonObject o = sfrAnswer({ 0.5, 0.6, 0.7 }, { 1, 2, 3 }, 120);
    QJsonObject rows = o.value(u"rows"_s).toObject();
    rows.insert(u"sfr_gas"_s, numbers({ 1, 2, 3 }, 1));
    o.insert(u"rows"_s, rows);
    const rl::Answer a = rl::parse(o);
    QVERIFY(a.valid);
    QCOMPARE(a.columns.size(), 3);
    QCOMPARE(a.columns[1].axisLabel(), u"Star formation rate (Msun/yr)"_s);
    QCOMPARE(a.columns[0].axisLabel(), u"Scale factor a"_s);
    QVERIFY(a.columns[2].derived);
    QVERIFY(std::isnan(a.rows.value(u"sfr_gas"_s)[1]));
    QCOMPARE(a.rows.value(u"time"_s), (QVector<double>{ 0.5, 0.6, 0.7 }));
    QCOMPARE(a.nextOffset, qint64(120));
    QCOMPARE(a.layoutSource, u"preset"_s);
    QCOMPARE(a.timeKind, u"scale_factor"_s);
    QCOMPARE(a.suggested.size(), 2);
    QCOMPARE(a.suggested[0].y, (QStringList{ u"sfr_gas"_s, u"missing"_s }));
    QVERIFY(a.suggested[0].logY && !a.suggested[0].logX);
}

void TestRunLog::aRefusedAnswerKeepsItsReason()
{
    const rl::Answer a = rl::parse(QJsonObject{ { u"valid"_s, false },
                                                { u"error"_s, u"The log is not there"_s } });
    QVERIFY(!a.valid);
    QCOMPARE(a.error, u"The log is not there"_s);
}

void TestRunLog::anEmptyLogDoesNotFixTheTimeKind()
{
    // A log with no lines yet answers "none" for the time: it must not stay the decision
    // once the first lines come.
    QJsonObject empty = sfrAnswer({}, {}, 0);
    empty.insert(u"time_kind"_s, u"none"_s);
    rl::Log log = loaded(u"/run/sfr.txt"_s, empty);
    QVERIFY(log.timeKind.isEmpty());
    log.apply(rl::parse(sfrAnswer({ 0.5 }, { 1 }, 40)), 0);
    QCOMPARE(log.timeKind, u"scale_factor"_s);
}

void TestRunLog::linesAfterTheOffsetAreAppendedAndAFreshReadReplaces()
{
    rl::Log log = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5, 0.6 }, { 1, 2 }, 100));
    QCOMPARE(log.rowCount(), 2);
    QCOMPARE(log.offset, qint64(100));
    // The next read asks from byte 100 and gets one new line.
    log.apply(rl::parse(sfrAnswer({ 0.7 }, { 3 }, 150)), 100);
    QCOMPARE(log.rowCount(), 3);
    QCOMPARE(log.column(u"time"_s), (QVector<double>{ 0.5, 0.6, 0.7 }));
    QCOMPARE(log.column(u"redshift"_s).size(), 3);
    QCOMPARE(log.offset, qint64(150));
    // A read from the start (the user named the columns, the units changed) replaces.
    log.apply(rl::parse(sfrAnswer({ 0.5, 0.6, 0.7 }, { 1, 2, 3 }, 150)), 0);
    QCOMPARE(log.rowCount(), 3);
    // Nothing new: the same rows, the offset kept.
    log.apply(rl::parse(sfrAnswer({}, {}, 150)), 150);
    QCOMPARE(log.rowCount(), 3);
}

void TestRunLog::aReplacedFileStartsTheLogOver()
{
    rl::Log log = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5, 0.6, 0.7 }, { 1, 2, 3 }, 150));
    // The backend says the file was replaced: what is held is dropped, not added to.
    log.apply(rl::parse(sfrAnswer({ 0.1, 0.2 }, { 9, 8 }, 60, true)), 150);
    QCOMPARE(log.column(u"time"_s), (QVector<double>{ 0.1, 0.2 }));
    QCOMPARE(log.offset, qint64(60));
}

void TestRunLog::aRowTakenWithoutItsNewlineIsReplacedByTheFinishedLine()
{
    // The backend took the last line (3 of "30") without its newline: it says where the row
    // starts, and the next read asks from there.
    QJsonObject first = sfrAnswer({ 0.5, 0.6 }, { 1, 3 }, 100);
    first.insert(u"tentative_start"_s, 80.0);
    rl::Log log = loaded(u"/run/sfr.txt"_s, first);
    QCOMPARE(log.tentativeStart, qint64(80));
    QCOMPARE(log.nextRead(), qint64(80));
    QCOMPARE(log.offset, qint64(100));
    // The line was finished: the read from byte 80 holds the row again, with its value.
    log.apply(rl::parse(sfrAnswer({ 0.6, 0.7 }, { 30, 4 }, 130)), log.nextRead());
    QCOMPARE(log.column(u"sfr_gas"_s), (QVector<double>{ 1, 30, 4 }));
    QCOMPARE(log.column(u"time"_s), (QVector<double>{ 0.5, 0.6, 0.7 }));
    QCOMPARE(log.tentativeStart, qint64(-1));
    QCOMPARE(log.nextRead(), qint64(130));
    // A new line comes, again without its newline: held, and replaced when it is finished,
    // never added twice.
    QJsonObject again = sfrAnswer({ 0.8 }, { 4 }, 150);
    again.insert(u"tentative_start"_s, 140.0);
    log.apply(rl::parse(again), 130);
    QCOMPARE(log.rowCount(), 4);
    QCOMPARE(log.tentativeStart, qint64(140));
    log.apply(rl::parse(sfrAnswer({ 0.8 }, { 5 }, 152)), log.nextRead());
    QCOMPARE(log.column(u"sfr_gas"_s), (QVector<double>{ 1, 30, 4, 5 }));
    QCOMPARE(log.rowCount(), 4);
    // A read from the start forgets the tentative row with everything else.
    log.apply(rl::parse(sfrAnswer({ 0.5 }, { 1 }, 20)), 0);
    QCOMPARE(log.rowCount(), 1);
}

void TestRunLog::theSuggestedPlotsAreOnlyThoseTheLogCanDraw()
{
    const rl::Log log = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5 }, { 1 }, 40));
    const QVector<rl::Plan> plans = rl::plansFor(log);
    // The second needs a column the log does not have; the first loses the y it lacks.
    QCOMPARE(plans.size(), 1);
    QCOMPARE(plans[0].x, u"redshift"_s);
    QCOMPARE(plans[0].y, QStringList{ u"sfr_gas"_s });
    QVERIFY(plans[0].logY);
}

void TestRunLog::withoutSuggestionsTheTimeIsDrawnAgainstTheNextColumn()
{
    QJsonObject o = sfrAnswer({ 0.5 }, { 1 }, 40);
    o.insert(u"suggested"_s, QJsonArray());
    const rl::Log log = loaded(u"/run/other.txt"_s, o);
    const QVector<rl::Plan> plans = rl::plansFor(log);
    QCOMPARE(plans.size(), 1);
    QCOMPARE(plans[0].x, u"time"_s);
    QCOMPARE(plans[0].y, QStringList{ u"sfr_gas"_s });
    QVERIFY(!plans[0].logY);
    QVERIFY(rl::plansFor(rl::Log()).isEmpty());
}

void TestRunLog::aLogLacksTheColumnItIsNamedInAndIsSaidSo()
{
    const rl::Log a = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5, 0.6 }, { 1, 2 }, 40));
    QJsonObject o = sfrAnswer({ 0.5 }, { 1 }, 40);
    o.insert(u"columns"_s, QJsonArray{ column(u"t"_s, u"time"_s, u"Time"_s, QString()) });
    o.insert(u"rows"_s, QJsonObject{ { u"t"_s, numbers({ 0.5 }) } });
    const rl::Log b = loaded(u"/other/sfr.txt"_s, o);
    QStringList left;
    const QVector<const rl::Log *> logs{ &a, &b };
    const QVector<xy::Series> s = rl::series(logs, u"time"_s, { u"sfr_gas"_s }, false, false, &left);
    // b has no "time" column: it is left out, and the plot has a's curve only.
    QCOMPARE(s.size(), 1);
    QCOMPARE(left.size(), 1);
    QCOMPARE(s[0].x, (QVector<double>{ 0.5, 0.6 }));
    // Two logs, one column: the legend names the logs; one log, two columns: the columns.
    QCOMPARE(s[0].name, u"sfr.txt"_s);
    const QVector<const rl::Log *> one{ &a };
    const QVector<xy::Series> two = rl::series(one, u"time"_s, { u"sfr_gas"_s, u"redshift"_s },
                                               false, false);
    QCOMPARE(two[0].name, u"Star formation rate"_s);
    QCOMPARE(two[1].name, u"Redshift z"_s);
}

void TestRunLog::aLogAxisKeepsOnlyWhatItCanHold()
{
    QVERIFY(xy::plottable(0.0, false) && !xy::plottable(0.0, true));
    QVERIFY(!xy::plottable(-1.0, true) && xy::plottable(-1.0, false));
    QVERIFY(!xy::plottable(std::nan(""), false));
    const xy::Series s = xy::filtered(u"s"_s, { 1, 2, 3, 4 }, { 10, 0, std::nan(""), 40 },
                                      false, true);
    QCOMPARE(s.x, (QVector<double>{ 1, 4 }));
    QCOMPARE(s.y, (QVector<double>{ 10, 40 }));
    // Different lengths: the shorter decides, nothing reads past it.
    QCOMPARE(xy::filtered(u"s"_s, { 1, 2, 3 }, { 5 }, false, false).x.size(), 1);
}

void TestRunLog::aLongLegendNameIsWrappedNotCut()
{
    const QString name = u"run1/sfr.txt: Star formation rate of the gas"_s;
    const QString wrapped = xy::wrappedName(name, 26);
    const QStringList lines = wrapped.split(u'\n');
    QVERIFY(lines.size() >= 2);
    for (const QString &line : lines)
        QVERIFY2(line.size() <= 26, qPrintable(line));
    // Nothing is dropped, and no ellipsis is put in its place.
    QCOMPARE(lines.join(u' '), name);
    QVERIFY(!wrapped.contains(QChar(0x2026)));
    // A short name stays on one line.
    QCOMPARE(xy::wrappedName(u"sfr.txt"_s), u"sfr.txt"_s);
    // A word longer than a line is broken after a separator where it can be, else where it
    // must be: no line is wider than asked, and nothing but spaces and breaks is lost.
    const QString longName = u"/scratch/run_0042/output/sfr_stellar_mass_total.txt: bh_mass"_s;
    const QStringList pieces = xy::wrappedName(longName, 20).split(u'\n');
    for (const QString &line : pieces)
        QVERIFY2(line.size() <= 20, qPrintable(line));
    QCOMPARE(QString(pieces.join(QString())).remove(u' '), QString(longName).remove(u' '));
    QVERIFY(pieces.size() >= 3);
    QVERIFY(pieces[0].endsWith(u'/') || pieces[0].endsWith(u'_'));
    const QStringList solid = xy::wrappedName(u"abcdefghijklmnopqrstuvwxyz0123456789"_s, 10)
                                      .split(u'\n');
    for (const QString &line : solid)
        QVERIFY(line.size() <= 10);
    QCOMPARE(solid.join(QString()), u"abcdefghijklmnopqrstuvwxyz0123456789"_s);
    QCOMPARE(xy::wrappedName(QString()), QString());
}

void TestRunLog::theAxisLabelsCarryTheUnitsAndSeveralColumnsShareOne()
{
    const rl::Log log = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5 }, { 1 }, 40));
    const QVector<const rl::Log *> logs{ &log };
    QCOMPARE(rl::xAxisLabel(logs, u"redshift"_s), u"Redshift z"_s);
    QCOMPARE(rl::yAxisLabel(logs, { u"sfr_gas"_s }), u"Star formation rate (Msun/yr)"_s);
    // Two columns with the one unit: the unit; with none in common: just "Value".
    QJsonObject o = sfrAnswer({ 0.5 }, { 1 }, 40);
    QJsonArray columns = o.value(u"columns"_s).toArray();
    columns.append(column(u"sfr2"_s, u"msun_yr"_s, u"Other rate"_s, u"Msun/yr"_s));
    columns.append(column(u"mass"_s, u"mass"_s, u"Mass"_s, u"Msun"_s));
    o.insert(u"columns"_s, columns);
    const rl::Log more = loaded(u"/run/sfr.txt"_s, o);
    const QVector<const rl::Log *> moreLogs{ &more };
    QCOMPARE(rl::yAxisLabel(moreLogs, { u"sfr_gas"_s, u"sfr2"_s }), u"Value (Msun/yr)"_s);
    QCOMPARE(rl::yAxisLabel(moreLogs, { u"sfr_gas"_s, u"mass"_s }), u"Value"_s);
    QCOMPARE(rl::yAxisLabel(moreLogs, {}), QString());
}

void TestRunLog::theCsvHasABlockPerLogWithUnitsAndEmptyHoles()
{
    QJsonObject o = sfrAnswer({ 0.5, 0.6 }, { 1, 2 }, 40);
    QJsonObject rows = o.value(u"rows"_s).toObject();
    rows.insert(u"sfr_gas"_s, numbers({ 1, 2 }, 1));
    o.insert(u"rows"_s, rows);
    const rl::Log a = loaded(u"/run/sfr, one.txt"_s, o);
    const rl::Log b = loaded(u"/run2/sfr.txt"_s, sfrAnswer({ 0.7 }, { 3 }, 40));
    const QVector<const rl::Log *> logs{ &a, &b };
    const QString csv = rl::toCsv(logs, u"time"_s, { u"sfr_gas"_s });
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    QCOMPARE(lines[0], u"# x: Scale factor a"_s);
    QCOMPARE(lines[1], u"# sfr_gas: Star formation rate (Msun/yr)"_s);
    QCOMPARE(lines[2], u"run,time,sfr_gas"_s);
    // A name with a comma is quoted; a hole is an empty field.
    QCOMPARE(lines[3], u"\"sfr, one.txt\",0.5,1"_s);
    QCOMPARE(lines[4], u"\"sfr, one.txt\",0.6,"_s);
    QCOMPARE(lines[5], u"sfr.txt,0.7,3"_s);
    QCOMPARE(lines.size(), 6);
}

void TestRunLog::theColumnsNamedOnceRoundTrip()
{
    const QVector<rl::UserColumn> named{ { u"a"_s, u"time"_s, QString() },
                                         { u"m★"_s, u"mass"_s, u"Msun"_s } };
    QCOMPARE(rl::layoutFromJson(rl::layoutToJson(named)), named);
    QVERIFY(rl::layoutFromJson(u"not json"_s).isEmpty());
    // Remembered by the file name, whatever its folder or the case.
    QCOMPARE(rl::rememberKey(u"/a/b/SFR.txt"_s), rl::rememberKey(u"/other/sfr.TXT"_s));
}

void TestRunLog::logsOfTheSameNameAreToldApartByTheirFolder()
{
    const QStringList paths{ u"/run1/sfr.txt"_s, u"/run2/sfr.txt"_s, u"/run2/blackholes.txt"_s };
    QCOMPARE(rl::displayName(paths[0], paths), u"run1/sfr.txt"_s);
    QCOMPARE(rl::displayName(paths[1], paths), u"run2/sfr.txt"_s);
    QCOMPARE(rl::displayName(paths[2], paths), u"blackholes.txt"_s);
}

void TestRunLog::theSummaryTellsHowFarTheRunHasGot()
{
    rl::Log log;
    QCOMPARE(rl::latestSummary(log), u"reading..."_s);
    log.failed = true;
    log.error = u"gone"_s;
    QCOMPARE(rl::latestSummary(log), u"gone"_s);
    log = loaded(u"/run/sfr.txt"_s, sfrAnswer({ 0.5, 0.25 }, { 1, 2 }, 40));
    const QString text = rl::latestSummary(log);
    QVERIFY2(text.startsWith(u"2 lines, latest time = 0.25"_s), qPrintable(text));
    QVERIFY(text.contains(u"z = 3"_s));
    QCOMPARE(rl::latestSummary(loaded(u"/run/sfr.txt"_s, sfrAnswer({}, {}, 0))),
             u"0 lines (nothing written yet)"_s);
}
