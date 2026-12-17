#include <algorithm>
#include "TestVrHeadsetHub.h"

#include "BackendClient.h"
#include "HeadsetHubLink.h"
#include "VrHeadsetFollow.h"
#include "VrHeadsetHub.h"
#include "HeadsetClassification.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;

#ifndef VISIVO_REPO_ROOT
#    define VISIVO_REPO_ROOT "."
#endif

namespace {

/// A backend that answers the hub's three routes from the fields below, and
/// FastAPI's bare 404 to anything else (or to everything, with oldBackend).
class FakeHub : public QObject
{
public:
    FakeHub()
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                auto *buffer = new QByteArray;
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                QObject::connect(s, &QObject::destroyed, s, [buffer]() { delete buffer; });
                QObject::connect(s, &QTcpSocket::readyRead, this, [this, s, buffer]() {
                    *buffer += s->readAll();
                    const qsizetype end = buffer->indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const QByteArray head = buffer->left(end);
                    const QByteArray lower = head.toLower();
                    qsizetype length = 0;
                    const qsizetype at = lower.indexOf("content-length:");
                    if (at >= 0)
                        length = lower.mid(at + 15, lower.indexOf("\r\n", at) - at - 15)
                                         .trimmed()
                                         .toLongLong();
                    if (buffer->size() < end + 4 + length)
                        return;
                    const QByteArray line = head.left(head.indexOf("\r\n"));
                    lines << QString::fromLatin1(line);
                    heads << head;
                    bodies << buffer->mid(end + 4, length);
                    buffer->clear();
                    int code = 404;
                    QByteArray payload = R"({"detail":"Not Found"})";
                    if (oldBackend) {
                        // as it is
                    } else if (proxyNotFound) {
                        // A tunnel's or proxy's own page, the backend unseen behind it.
                        payload = "<html><body>404 Not Found</body></html>";
                    } else if (line.startsWith("GET /v1/vr/headset ")) {
                        code = 200;
                        payload = headsets;
                    } else if (line.startsWith("POST /v1/vr/headset/command ")) {
                        code = commandStatus;
                        payload = commandBody;
                    } else if (line.startsWith("GET /v1/vr/activity?")) {
                        code = 200;
                        const bool first = line.contains("after=0&");
                        payload = first ? activity
                                        : QByteArray(R"({"events":[],"next":)") + activityNext
                                        + R"(,"instance":")" + instance + "\"}";
                    }
                    s->write("HTTP/1.1 " + QByteArray::number(code) + " X\r\n"
                             + "Content-Type: application/json\r\nContent-Length: "
                             + QByteArray::number(payload.size())
                             + "\r\nConnection: close\r\n\r\n" + payload);
                    s->disconnectFromHost();
                });
            }
        });
    }
    QString url() const { return u"http://127.0.0.1:%1"_s.arg(server.serverPort()); }
    int find(const QString &prefix) const
    {
        for (int i = 0; i < lines.size(); ++i)
            if (lines.at(i).startsWith(prefix))
                return i;
        return -1;
    }

    QTcpServer server;
    QStringList lines;
    QList<QByteArray> heads;
    QList<QByteArray> bodies;
    bool oldBackend{ false };
    bool proxyNotFound{ false };
    QByteArray headsets = R"({"headsets":[]})";
    int commandStatus{ 200 };
    QByteArray commandBody = R"({"seq":1,"client":"page-1"})";
    QByteArray activity = R"({"events":[],"next":0})";
    QByteArray activityNext = "0";
    QByteArray instance = "inst-1";
};

VrHub::Event hubEvent(qint64 seq, const QString &kind, const QString &cube, int epoch = 0)
{
    VrHub::Event e;
    e.seq = seq;
    e.epoch = epoch;
    e.kind = kind;
    e.cubePath = cube;
    e.client = u"page-1"_s;
    return e;
}

VrHub::Event productEvent(const char *payloadJson)
{
    VrHub::Event e = hubEvent(7, u"product"_s, u"/d/m33.fits"_s);
    e.summary = u"Moment 0"_s;
    e.payload = QJsonDocument::fromJson(QByteArray(payloadJson)).object();
    return e;
}

QString backendFileWith(const QString &needle)
{
    QDirIterator it(QString::fromUtf8(VISIVO_REPO_ROOT) + u"/backend/app"_s, { u"*.py"_s },
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        if (path.contains(u"/static/"_s))
            continue;
        QFile f(path);
        if (f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).contains(needle))
            return path;
    }
    return {};
}

/// The fields of every `class X(BaseModel):` in @p source.
QList<QSet<QString>> modelFields(const QString &source)
{
    QList<QSet<QString>> models;
    static const QRegularExpression klass(u"^class (\\w+)\\(BaseModel\\):"_s,
                                          QRegularExpression::MultilineOption);
    static const QRegularExpression field(u"^    (\\w+)\\s*:"_s, QRegularExpression::MultilineOption);
    for (auto it = klass.globalMatch(source); it.hasNext();) {
        const auto m = it.next();
        const qsizetype start = m.capturedEnd();
        static const QRegularExpression nextTop(u"^\\S"_s, QRegularExpression::MultilineOption);
        const auto stop = nextTop.match(source, start + 1);
        const QString body = source.mid(start, stop.hasMatch() ? stop.capturedStart() - start : -1);
        QSet<QString> fields;
        for (auto f = field.globalMatch(body); f.hasNext();)
            fields.insert(f.next().captured(1));
        models.append(fields);
    }
    return models;
}

QSet<QString> keysOf(const QJsonObject &o)
{
    QSet<QString> keys;
    for (auto it = o.begin(); it != o.end(); ++it)
        keys.insert(it.key());
    return keys;
}

} // namespace

void TestVrHeadsetHub::presenceIsParsedNewestFirst()
{
    const QByteArray body = R"({"headsets":[
        {"client":"p2","transport":"pair","label":"Quest 3","since":1763110000,"last_seen":"2026-11-14T10:00:05Z",
         "in_vr":true,"cube":{"dataset_id":"ds1","path":"/d/m33.fits","kind":"cube","box":null},"staged_cube":null},
        {"client":"p1","transport":"adb","in_vr":false,"cube":null},
        {"transport":"lan"}]})";
    const VrHub::Presence p = VrHub::parsePresence(200, body);
    QVERIFY(p.ok);
    QCOMPARE(p.headsets.size(), 2);   // the one without a client is skipped
    const VrHub::Headset &h = p.headsets.first();
    QCOMPARE(h.client, u"p2"_s);
    QVERIFY(h.inVr);
    QCOMPARE(h.cube.datasetId, u"ds1"_s);
    QCOMPARE(h.sinceMs, qint64(1763110000) * 1000);
    QCOMPARE(h.lastSeenMs, QDateTime(QDate(2026, 11, 14), QTime(10, 0, 5), QTimeZone::UTC).toMSecsSinceEpoch());
    QVERIFY(!p.headsets.at(1).cube.isSet());
    const VrHub::Presence boxed = VrHub::parsePresence(200, R"({"headsets":[{"client":"p","cube":
        {"dataset_id":"d","path":"/c.fits","kind":"cube","box":[[0,9],[0,9],[2,5]]}}]})");
    QCOMPARE(boxed.headsets.first().cube.box, u"[[0,9],[0,9],[2,5]]"_s);
    QVERIFY(VrHub::showsCube(h, u"ds1"_s, QString()));
    QVERIFY(VrHub::showsCube(h, u"other"_s, u"/d/m33.fits"_s));
    QVERIFY(!VrHub::showsCube(p.headsets.at(1), u"ds1"_s, u"/d/m33.fits"_s));
}

void TestVrHeadsetHub::anOldBackendIsNotAMissingHeadset()
{
    const VrHub::Presence old = VrHub::parsePresence(404, R"({"detail":"Not Found"})");
    QVERIFY(old.unsupported);
    QVERIFY(!old.ok);
    const VrHub::Presence down = VrHub::parsePresence(0, {}, u"Connection refused"_s);
    QVERIFY(!down.unsupported);
    QCOMPARE(down.error, u"Connection refused"_s);
    QVERIFY(!VrHub::parsePresence(200, "not json").ok);
}

void TestVrHeadsetHub::statusTextSaysWhatIsOnShow()
{
    QVERIFY(VrHub::statusText({}).isEmpty());
    VrHub::Headset h;
    h.client = u"p"_s;
    h.transport = u"pair"_s;
    QCOMPARE(VrHub::statusText({ h }), u"Headset: connected"_s);
    h.inVr = true;
    h.cube.path = u"/d/m33.fits"_s;
    QCOMPARE(VrHub::statusText({ h }), u"Headset: in VR · m33.fits"_s);
    QCOMPARE(VrHub::statusText({ h, h }), u"Headset: in VR · m33.fits (+1 more)"_s);
    QCOMPARE(VrHub::headsetLine(h), u"Headset (paired by code), in VR, showing m33.fits"_s);
    h.cube = {};
    h.staged.path = u"/d/n.fits"_s;
    h.inVr = false;
    h.label = u"Quest 3"_s;
    h.transport = u"adb"_s;
    QCOMPARE(VrHub::headsetLine(h), u"Quest 3 (USB cable), not in VR, loading n.fits"_s);
}

void TestVrHeadsetHub::longNamesGetBreakPoints()
{
    const QChar zwsp(0x200B);
    // After each separator; the text reads the same once the breaks go.
    const QString name = u"WALLABY_J100903-290239_Hydra_TR2.fits"_s;
    const QString w = VrHub::wrappable(name);
    QCOMPARE(QString(w).remove(zwsp), name);
    QVERIFY(w.contains(u"WALLABY_"_s + zwsp));
    QVERIFY(w.contains(u"TR2."_s + zwsp));
    // A stem with no separators still breaks: no run of 16 unbroken characters.
    const QString stem = QString(150, u'a') + u".fits"_s;
    const QString ws = VrHub::wrappable(stem);
    QCOMPARE(QString(ws).remove(zwsp), stem);
    int run = 0, longest = 0;
    for (const QChar c : ws) {
        run = (c == zwsp || c.isSpace()) ? 0 : run + 1;
        longest = std::max(longest, run);
    }
    QVERIFY2(longest <= 16, qPrintable(QString::number(longest)));
    // Ordinary words are left alone; a surrogate pair is never split.
    QCOMPARE(VrHub::wrappable(u"No headset is connected"_s), u"No headset is connected"_s);
    const QString emoji = QString(15, u'b') + QString::fromUtf8("\xF0\x9F\x94\xAD") + u"cc"_s;
    const QString we = VrHub::wrappable(emoji);
    for (qsizetype k = 0; k + 1 < we.size(); ++k)
        QVERIFY(!(we[k].isHighSurrogate() && we[k + 1] == zwsp));
}

void TestVrHeadsetHub::showBodyCarriesTheCubeButNoToken()
{
    VrLink::Inputs in;
    in.token = u"secret-token"_s;
    in.sessionId = u"sess"_s;
    in.datasetId = u"ds1"_s;
    in.path = u"/d/m33.fits"_s;
    QJsonObject body = VrHub::showCommandBody(in);
    QCOMPARE(keysOf(body), (QSet<QString>{ u"type"_s, u"dataset_id"_s, u"path"_s }));
    QCOMPARE(body.value(u"type"_s).toString(), u"show"_s);
    QVERIFY(!QJsonDocument(body).toJson().contains("secret-token"));
    in.kind = u"velocity"_s;
    in.boxMpc = u"150"_s;
    body = VrHub::showCommandBody(in, u"page-1"_s);
    QCOMPARE(body.value(u"client"_s).toString(), u"page-1"_s);
    QCOMPARE(body.value(u"kind"_s).toString(), u"velocity"_s);
    // The hub's box is a voxel box: a velocity field's box in Mpc is not sent.
    QVERIFY(!body.contains(u"box"_s));
    in.kind = u"cube"_s;
    QVERIFY(!VrHub::showCommandBody(in).contains(u"kind"_s));
}

void TestVrHeadsetHub::commandAnswersAreUnderstood()
{
    using O = VrHub::CommandResult::Outcome;
    const auto sent = VrHub::interpretCommand(200, R"({"seq":4,"client":"p2"})", {});
    QCOMPARE(sent.outcome, O::Sent);
    QCOMPARE(sent.seq, qint64(4));
    QCOMPARE(sent.client, u"p2"_s);
    QCOMPARE(VrHub::interpretCommand(404, R"({"detail":"No headset page is connected."})", {}).outcome,
             O::NoHeadset);
    QCOMPARE(VrHub::interpretCommand(404, R"({"detail":"Not Found"})", {}).outcome, O::Unsupported);
    const auto busy = VrHub::interpretCommand(429, R"({"detail":"too many"})", {});
    QCOMPARE(busy.outcome, O::Failed);
    QVERIFY(busy.message.contains(u"429"_s));
    QVERIFY(busy.message.contains(u"too many"_s));
    QVERIFY(VrHub::interpretCommand(0, {}, u"timeout"_s).message.contains(u"timeout"_s));
}

void TestVrHeadsetHub::activityIsParsed()
{
    const QByteArray body = R"({"events":[
        {"seq":3,"client":"p","time":1763110000.5,"kind":"product","cube_path":"/d/m33.fits",
         "summary":"Moment 0","payload":{"product":"moment","path":"/w/m33_m0.fits"}},
        {"seq":0,"kind":"look"},
        {"seq":2,"client":"p","time":"2026-11-14T10:00:00Z","kind":"look","payload":{"colormap":"magma"}}],
        "next":3,"lost":true,"instance":"abc"})";
    const VrHub::ActivityPage page = VrHub::parseActivity(200, body);
    QVERIFY(page.ok);
    QCOMPARE(page.next, qint64(3));
    QVERIFY(page.lost);
    QCOMPARE(page.instance, u"abc"_s);
    QCOMPARE(page.events.size(), 2);   // seq 0 is not an event
    QCOMPARE(page.events.first().timeMs, qint64(1763110000500));
    QCOMPARE(page.events.first().payload.value(u"product"_s).toString(), u"moment"_s);
    QVERIFY(VrHub::parseActivity(404, R"({"detail":"Not Found"})").unsupported);
    QVERIFY(!VrHub::parseActivity(500, "{}").ok);
    QVERIFY(VrHub::eventRowText(page.events.first()).endsWith(u"  Moment 0"_s));
    QVERIFY(VrHub::eventRowText(hubEvent(1, u"clip"_s, {})).endsWith(u"Clip box changed"_s));
}

void TestVrHeadsetHub::lookAndClipAreCoalescedPerCube()
{
    VrHub::ActivityLog log;
    QVERIFY(log.add({ hubEvent(1, u"look"_s, u"/a"_s), hubEvent(2, u"look"_s, u"/b"_s),
                      hubEvent(3, u"product"_s, u"/a"_s), hubEvent(4, u"clip"_s, u"/a"_s) }));
    QCOMPARE(log.events().size(), 4);
    // A newer look of /a replaces the older; /b's stays.
    QVERIFY(log.add({ hubEvent(5, u"look"_s, u"/a"_s) }));
    QCOMPARE(log.events().size(), 4);
    QCOMPARE(log.latest(u"look"_s, u"/a"_s)->seq, qint64(5));
    QCOMPARE(log.latest(u"look"_s, u"/b"_s)->seq, qint64(2));
    // An older one arriving late does not come back; a repeat changes nothing.
    QVERIFY(!log.add({ hubEvent(1, u"look"_s, u"/a"_s) }));
    QVERIFY(!log.add({ hubEvent(3, u"product"_s, u"/a"_s) }));
    // Products are never coalesced.
    QVERIFY(log.add({ hubEvent(6, u"product"_s, u"/a"_s) }));
    QCOMPARE(log.events().first().seq, qint64(6));
    QVERIFY(!log.latest(u"look"_s, u"/c"_s));

    // Without a cube_path, the payload's dataset id names the cube; a look
    // naming no cube at all is never coalesced away.
    VrHub::ActivityLog byId;
    VrHub::Event a = hubEvent(1, u"look"_s, QString());
    a.payload.insert(u"dataset_id"_s, u"ds1"_s);
    VrHub::Event b = hubEvent(2, u"look"_s, QString());
    b.payload.insert(u"dataset_id"_s, u"ds2"_s);
    VrHub::Event c = hubEvent(3, u"look"_s, QString());
    c.payload.insert(u"dataset_id"_s, u"ds1"_s);
    QVERIFY(byId.add({ a, b, hubEvent(4, u"look"_s, QString()), hubEvent(5, u"look"_s, QString()) }));
    QCOMPARE(byId.events().size(), 4);
    QVERIFY(byId.add({ c }));
    QCOMPARE(byId.events().size(), 4);   // ds1's older look went, ds2's stayed
    QCOMPARE(byId.latest(u"look"_s, u"dataset:ds1"_s)->seq, qint64(3));
    QCOMPARE(byId.latest(u"look"_s, u"dataset:ds2"_s)->seq, qint64(2));
}

void TestVrHeadsetHub::theListIsCappedNewestFirst()
{
    VrHub::ActivityLog log;
    QList<VrHub::Event> many;
    for (int i = 1; i <= VrHub::kActivityCapacity + 10; ++i)
        many.append(hubEvent(i, u"product"_s, u"/a"_s));
    QVERIFY(log.add(many));
    QCOMPARE(log.events().size(), VrHub::kActivityCapacity);
    QCOMPARE(log.events().first().seq, qint64(VrHub::kActivityCapacity + 10));
    QCOMPARE(log.events().last().seq, qint64(11));
}

void TestVrHeadsetHub::aRestartedBackendsEventsComeFirst()
{
    VrHub::ActivityLog log;
    log.add({ hubEvent(40, u"product"_s, u"/a"_s, 0) });
    log.add({ hubEvent(1, u"product"_s, u"/a"_s, 1) });
    QCOMPARE(log.events().size(), 2);
    QCOMPARE(log.events().first().epoch, 1);
    // The same seq in another epoch is another event.
    QVERIFY(log.add({ hubEvent(40, u"product"_s, u"/a"_s, 1) }));
}

namespace {
/// The classification event the page sends (backend/tests/vr/classification_event.json,
/// made by the page's own code: source-list.test.mjs keeps it current).
VrHub::Event classificationEvent()
{
    QFile f(QStringLiteral(VISIVO_REPO_ROOT "/backend/tests/vr/classification_event.json"));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    VrHub::Event e;
    e.seq = static_cast<qint64>(o.value(u"seq").toDouble());
    e.client = o.value(u"client").toString();
    e.kind = o.value(u"kind").toString();
    e.cubePath = o.value(u"cube_path").toString();
    e.summary = o.value(u"summary").toString();
    e.payload = o.value(u"payload").toObject();
    return e;
}
} // namespace

void TestVrHeadsetHub::aClassificationOpensInTheCatalogueTable()
{
    const VrHub::Event e = classificationEvent();
    QVERIFY2(e.seq == 7, "classification_event.json not found");
    const VrHub::Product p = VrHub::parseProduct(e);
    QCOMPARE(p.kind, u"classification"_s);
    QCOMPARE(p.workspaceFilename, u"cat_vr_classified.xml"_s);
    QCOMPARE(VrHub::openIn(p), VrHub::OpenIn::CatalogueTable);
    // Without a file still: its sources travel in the event.
    QCOMPARE(VrHub::openIn(VrHub::parseProduct(productEvent(R"({"product":"classification"})"))),
             VrHub::OpenIn::CatalogueTable);

    const VrHub::Classification c = VrHub::parseClassification(e.payload);
    QVERIFY(c.valid);
    QCOMPARE(c.catalogueName, u"cat.csv"_s);
    QCOMPARE(c.catalogueRows, 3);
    QCOMPARE(c.flagSet, QStringList({ u"real"_s, u"doubtful"_s, u"spurious"_s }));
    QCOMPARE(c.counts, QVector<int>({ 1, 0, 1 }));
    QCOMPARE(c.flagged, 2);
    QCOMPARE(c.found, 1);
    QCOMPARE(c.column, u"vr_flag"_s);
    QCOMPARE(int(c.sources.size()), 3);
    const VrHub::ClassifiedSource &spurious = c.sources.at(0);
    QCOMPARE(spurious.key, u"c:0"_s);
    QCOMPARE(spurious.row, 0);
    QCOMPARE(spurious.flag, u"spurious"_s);
    QCOMPARE(spurious.note, u"RFI"_s);
    QVERIFY(spurious.galactic);
    QVERIFY(std::isnan(spurious.z));            // placed on the sky only
    QVERIFY(std::isnan(spurious.velocityKms));
    const VrHub::ClassifiedSource &real = c.sources.at(1);
    QCOMPARE(real.z, 20.0);
    QCOMPARE(real.velocityKms, 1100.0);
    const VrHub::ClassifiedSource &found = c.sources.at(2);
    QCOMPARE(found.origin, u"user"_s);
    QCOMPARE(found.row, -1);
    QVERIFY(!found.galactic);
    QCOMPARE(found.label, u"VR-1"_s);
    QCOMPARE(VrHub::classificationTitle(c),
             u"Headset classification: 1 real, 0 doubtful, 1 spurious, 1 found by eye"_s);
    // Not a classification, or a source with no pixel: nothing, or left out.
    QVERIFY(!VrHub::parseClassification(QJsonObject()).valid);
    const QJsonObject noPixel = QJsonDocument::fromJson(
            R"({"classification":{"flag_set":["a"],"sources":[{"k":"o:1","n":"x","flag":"a"}]}})").object();
    QVERIFY(VrHub::parseClassification(noPixel).sources.isEmpty());
}

void TestVrHeadsetHub::aClassificationBecomesTableEntries()
{
    const VrHub::Classification c = VrHub::parseClassification(classificationEvent().payload);
    const auto entries = VrHub::classificationEntries(c);
    QCOMPARE(int(entries.size()), 3);
    QCOMPARE(VrHub::classificationFrameLabel(c), u"Galactic"_s);
    const QStringList fields = VrHub::classificationFields(c);
    QCOMPARE(fields.first(), u"vr_flag"_s);
    // At the backend's own pixel, as a marker the overlay draws.
    QCOMPARE(entries.at(1).frame, CatalogueOverlayEntry::Frame::Image);
    QCOMPARE(entries.at(1).shape, CatalogueOverlayEntry::Shape::Marker);
    QCOMPARE(entries.at(1).pixelX, 32.0);
    QCOMPARE(entries.at(1).pixelY, 30.0);
    QVERIFY(entries.at(1).hasSkyPosition);
    QCOMPARE(entries.at(1).raDeg, 30.0);
    const auto value = [&](const CatalogueOverlayEntry &e, const QString &field) {
        for (const auto &kv : e.extra)
            if (kv.first == field)
                return kv.second;
        return QString();
    };
    QCOMPARE(value(entries.at(0), u"vr_flag"_s), u"spurious"_s);
    QCOMPARE(value(entries.at(0), u"Note"_s), u"RFI"_s);
    QCOMPARE(value(entries.at(0), u"Catalogue row"_s), u"0"_s);
    QCOMPARE(value(entries.at(0), u"Velocity (km/s)"_s), QString());
    QCOMPARE(value(entries.at(1), u"Velocity (km/s)"_s), u"1100.0"_s);
    QCOMPARE(value(entries.at(1), u"Channel"_s), u"20.0"_s);
    // The found source's ICRS position is not put under Galactic columns.
    QVERIFY(!entries.at(2).hasSkyPosition);
    QCOMPARE(value(entries.at(2), u"Origin"_s), u"found in VR"_s);
    QCOMPARE(value(entries.at(2), u"vr_flag"_s), u"doubtful"_s);
}

void TestVrHeadsetHub::hiddenCatalogueSourcesGoByNameAndPosition()
{
    // The headset loads its own catalogue: the hidden sources go by name and position (#974).
    const auto entry = [](const QString &label, double lon, double lat) {
        CatalogueOverlayEntry e;
        e.label = label;
        e.raDeg = lon;
        e.decDeg = lat;
        return e;
    };
    std::vector<CatalogueOverlayEntry> entries{ entry(u"A"_s, 10.5, -0.25), entry(u"B"_s, 11.0, 0.5),
                                                entry(u"C"_s, 12.0, 1.0), entry(u"D"_s, 13.0, 2.0) };
    VrLink::Inputs in;
    in.datasetId = u"ds-cube"_s;
    in.path = u"/data/cube.fits"_s;
    in.token = u"secret-token"_s;

    // Show all: an empty hide, so the page brings every source back.
    VrHub::CatalogueFilter all = VrHub::catalogueFilter(in, entries, {}, u"q3"_s);
    QCOMPARE(all.body.value(u"type"_s).toString(), u"catalogue_filter"_s);
    QCOMPARE(all.body.value(u"client"_s).toString(), u"q3"_s);
    QCOMPARE(all.body.value(u"dataset_id"_s).toString(), u"ds-cube"_s);
    QCOMPARE(all.body.value(u"sources"_s).toObject().value(u"mode"_s).toString(), u"hide"_s);
    QCOMPARE(all.named, 0);
    QVERIFY(all.complete);

    // One of four hidden: the short list is the hidden one.
    VrHub::CatalogueFilter one = VrHub::catalogueFilter(in, entries, { 1 });
    QJsonObject src = one.body.value(u"sources"_s).toObject();
    QCOMPARE(src.value(u"mode"_s).toString(), u"hide"_s);
    QCOMPARE(src.value(u"entries"_s).toArray(), (QJsonArray{ QJsonArray{ u"B"_s, 11.0, 0.5 } }));
    QVERIFY(!one.body.contains(u"client"_s));

    // Three of four hidden (Show only selected on C): the shorter list is the kept one.
    VrHub::CatalogueFilter only = VrHub::catalogueFilter(in, entries, { 0, 1, 3 });
    src = only.body.value(u"sources"_s).toObject();
    QCOMPARE(src.value(u"mode"_s).toString(), u"only"_s);
    QCOMPARE(src.value(u"entries"_s).toArray(), (QJsonArray{ QJsonArray{ u"C"_s, 12.0, 1.0 } }));

    // A shown source with no position cannot be named: "hide", and the hidden ones go.
    entries[2].frame = CatalogueOverlayEntry::Frame::Image;
    entries[2].hasSkyPosition = false;
    VrHub::CatalogueFilter noPos = VrHub::catalogueFilter(in, entries, { 0, 1, 3 });
    QCOMPARE(noPos.body.value(u"sources"_s).toObject().value(u"mode"_s).toString(), u"hide"_s);
    QCOMPARE(noPos.named, 3);
    QVERIFY(noPos.complete);
    // A hidden source with no position cannot be told to the page.
    VrHub::CatalogueFilter hiddenNoPos = VrHub::catalogueFilter(in, entries, { 2 });
    QVERIFY(!hiddenNoPos.complete);

    // Too many for one command: the list is cut, and it says so.
    std::vector<CatalogueOverlayEntry> many;
    for (int i = 0; i < 3000; ++i)
        many.push_back(entry(QStringLiteral("S%1").arg(i), i * 0.001, 0.0));
    QSet<int> hiddenMany;
    for (int i = 0; i < 1300; ++i)
        hiddenMany.insert(i);
    const VrHub::CatalogueFilter cut = VrHub::catalogueFilter(in, many, hiddenMany);
    QCOMPARE(cut.body.value(u"sources"_s).toObject().value(u"mode"_s).toString(), u"hide"_s);
    QCOMPARE(cut.named, VrHub::kMaxFilterSources);
    QVERIFY(!cut.complete);
    QVERIFY(!QJsonDocument(cut.body).toJson().contains("secret-token"));

    // A keep list that would be cut is never sent as "only" (it would hide sources that stay):
    // "hide" goes, cut too, and it says so.
    std::vector<CatalogueOverlayEntry> big;
    for (int i = 0; i < 6000; ++i)
        big.push_back(entry(QStringLiteral("S%1").arg(i), i * 0.001, 0.0));
    QSet<int> hiddenBig;
    for (int i = 0; i < 3500; ++i)
        hiddenBig.insert(i);
    const VrHub::CatalogueFilter cutOnly = VrHub::catalogueFilter(in, big, hiddenBig);
    QCOMPARE(cutOnly.body.value(u"sources"_s).toObject().value(u"mode"_s).toString(), u"hide"_s);
    QCOMPARE(cutOnly.named, VrHub::kMaxFilterSources);
    QVERIFY(!cutOnly.complete);

    // The frame of the positions goes with them, and is read from the parser's label.
    QCOMPARE(VrHub::filterFrameOf(u"FK5/ICRS (RA/DEC degrees)"_s), u"icrs"_s);
    QCOMPARE(VrHub::filterFrameOf(u"Galactic"_s), u"galactic"_s);
    QCOMPARE(VrHub::filterFrameOf(u"DS9 regions"_s), QString());
    const VrHub::CatalogueFilter framed = VrHub::catalogueFilter(in, entries, { 1 }, {}, u"icrs"_s);
    QCOMPARE(framed.body.value(u"sources"_s).toObject().value(u"frame"_s).toString(), u"icrs"_s);
}

void TestVrHeadsetHub::aLabelMaskGoesAsAMaskLayer()
{
    // The Workspace's collision numbers too: a second save is x_vr_mask_1.fits.
    for (const QString &p : { u"/data/hgc44-run5_mask.fits"_s, u"C:\\x\\sofia_out_mask.fits"_s, u"/w/M33_MASK.FITS"_s,
                              u"/w/cube-mask.fits.gz"_s, u"/w/mask.fits"_s, u"/w/hgc44-run5_vr_mask_1.fits"_s,
                              u"/w/hgc44-run5_vr_mask_12.fits"_s, u"/w/m-mask-2.fits"_s })
        QVERIFY2(VrHub::isLabelMaskPath(p), qPrintable(p));
    for (const QString &p : { u"/data/hgc44.fits"_s, u"/data/masked_cube.fits"_s, u"/data/maskfile.fits"_s, u"/data/mask/cube.fits"_s,
                              u"/data/unmask.fits"_s, u"/data/x_mask_v2.fits"_s, u"/data/x_mask_1a.fits"_s })
        QVERIFY2(!VrHub::isLabelMaskPath(p), qPrintable(p));
    VrLink::Inputs in;
    in.datasetId = u"ds-mask"_s;
    in.path = u"/data/hgc44-run5_mask.fits"_s;
    in.token = u"secret-token"_s;
    const QJsonObject body = VrHub::maskCommandBody(in, u"q3"_s);
    QCOMPARE(body.value(u"type"_s).toString(), u"mask"_s);
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"ds-mask"_s);
    QCOMPARE(body.value(u"client"_s).toString(), u"q3"_s);
    QVERIFY(!QJsonDocument(body).toJson().contains("secret-token"));
    // The refined mask the headset saves opens as a cube window.
    QCOMPARE(VrHub::openIn(VrHub::parseProduct(productEvent(R"({"product":"mask","output_path":"/w/hgc44-run5_vr_mask.fits"})"))),
             VrHub::OpenIn::CubeWindow);
    QCOMPARE(VrHub::openIn(VrHub::parseProduct(productEvent(R"({"product":"mask"})"))), VrHub::OpenIn::Nothing);
}

void TestVrHeadsetHub::productsOpenWhereTheyBelong()
{
    using VrHub::OpenIn;
    const auto openOf = [](const char *json) { return VrHub::openIn(VrHub::parseProduct(productEvent(json))); };
    QCOMPARE(openOf(R"({"product":"moment","path":"/w/m0.fits"})"), OpenIn::ImageViewer);
    QCOMPARE(openOf(R"({"product":"moment"})"), OpenIn::Nothing);
    QCOMPARE(openOf(R"({"product":"pv","request":{"dataset_id":"ds1","vertices":[[1,2],[30,40]],"width_pixels":3}})"),
             OpenIn::PvViewer);
    QCOMPARE(openOf(R"({"product":"pv","output_path":"/w/pv.fits"})"), OpenIn::PvViewer);
    QCOMPARE(openOf(R"({"product":"spectrum","path":"/w/s.csv"})"), OpenIn::SpectrumPlot);
    QCOMPARE(openOf(R"({"product":"spectrum","values":[1,2,3],"axis":[0,1,2]})"), OpenIn::SpectrumPlot);
    QCOMPARE(openOf(R"({"product":"isolate","path":"/w/iso.fits"})"), OpenIn::CubeWindow);
    QCOMPARE(openOf(R"({"type":"remove","path":"/w/rem.fits"})"), OpenIn::CubeWindow);
    QCOMPARE(openOf(R"({"product":"catalogue","path":"/w/cat.csv"})"), OpenIn::File);
    QCOMPARE(openOf(R"({"product":"teleport"})"), OpenIn::Nothing);

    const VrHub::Product pv = VrHub::parseProduct(
            productEvent(R"({"product":"pv","request":{"vertices":[[1,2],[30,40.5]],"width_pixels":3}})"));
    const auto v = VrHub::pvVertices(pv);
    QCOMPARE(int(v.size()), 2);
    QCOMPARE(v.at(1)[1], 40.5);
    QCOMPARE(VrHub::pvWidth(pv), 3);
    QCOMPARE(VrHub::parseProduct(productEvent(R"({"product":"moment","path":"/w/x/m0.fits"})")).workspaceFilename,
             u"m0.fits"_s);
    // As the hub sends it: the page's file name, and the path the backend added.
    const VrHub::Product saved = VrHub::parseProduct(
            productEvent(R"({"product":"moment","file":"m33_m0.fits","output_path":"/srv/exports/m33_m0.fits"})"));
    QCOMPARE(saved.path, u"/srv/exports/m33_m0.fits"_s);
    QCOMPARE(saved.workspaceFilename, u"m33_m0.fits"_s);
    QCOMPARE(VrHub::openIn(saved), OpenIn::ImageViewer);
}

void TestVrHeadsetHub::productRecipeBecomesProvenance()
{
    const VrHub::Product p = VrHub::parseProduct(productEvent(R"({"product":"pv","path":"/w/pv.fits",
        "recipe":{"schema":"visivo-recipe/1","product":{"id":"vr-pv-2","kind":"pv","label":"PV diagram",
          "replay":[{"route":"/v1/cube/pv","request":{"vertices":[[1,2],[3,4]],"width_pixels":1}},{"request":{}}],
          "replay_caveat":"none"},
          "parameters":{"Width":"1 px"},"origin":{"kind":"pv"}}})"));
    QCOMPARE(p.label, u"PV diagram"_s);
    QCOMPARE(p.recipeId, u"vr-pv-2"_s);
    QCOMPARE(p.replay.size(), 1);   // a step without a route is dropped
    QCOMPARE(p.replay.first().route, u"/v1/cube/pv"_s);
    QCOMPARE(p.replay.first().request.value(u"width_pixels"_s).toInt(), 1);
    QCOMPARE(p.caveat, u"none"_s);
    QCOMPARE(p.parameters.value(u"Width"_s).toString(), u"1 px"_s);
    QCOMPARE(p.origin.value(u"kind"_s).toString(), u"pv"_s);
    // No label anywhere: the event's summary.
    QCOMPARE(VrHub::parseProduct(productEvent(R"({"product":"moment"})")).label, u"Moment 0"_s);
}

void TestVrHeadsetHub::productIdIsStableAcrossOpens()
{
    const VrHub::Event e = productEvent(R"({"product":"pv","recipe":{"product":{"id":"vr-pv-2"}}})");
    const VrHub::Product p = VrHub::parseProduct(e);
    QCOMPARE(VrHub::productId(e, p), u"headset-page-1-vr-pv-2"_s);
    QCOMPARE(VrHub::productId(e, p), VrHub::productId(e, VrHub::parseProduct(e)));
    const VrHub::Event bare = productEvent(R"({"product":"moment"})");
    QCOMPARE(VrHub::productId(bare, VrHub::parseProduct(bare)), u"headset-page-1-e0-7"_s);
}

void TestVrHeadsetHub::aMomentOfASelectionNamesItsMask()
{
    // The page's moment of a lasso selection: grow, isolate, moment, with
    // "Mask: none" (no threshold) in its parameters (issue #249).
    const VrHub::Product sel = VrHub::parseProduct(productEvent(R"({"product":"moment",
        "path":"/w/c_vr_m0.fits","file":"c_vr_m0.fits",
        "recipe":{"product":{"id":"vr-m0","kind":"moment","replay":[
          {"route":"/v1/cube/kinematic_select_bin","request":{"seeds":[[1,2,3]]}},
          {"route":"/v1/cube/mask_apply_bin","request":{"mode":"blank_outside"}},
          {"route":"/v1/products/moment","request":{"dataset_id":"{new_dataset_id}"}}]},
          "parameters":{"Order":"Moment 0","Mask":"none"}}})"));
    QCOMPARE(VrHub::selectionMeasured(sel), u"the Kinematic Lasso selection"_s);
    const QVariantMap params = VrHub::provenanceParams(sel);
    QCOMPARE(params.value(u"Mask"_s).toString(),
             u"the Kinematic Lasso selection (outside blanked); no threshold"_s);
    QCOMPARE(params.value(u"Made in"_s).toString(), u"the VR headset"_s);
    QCOMPARE(params.value(u"File"_s).toString(), u"c_vr_m0.fits"_s);
    QCOMPARE(params.value(u"Order"_s).toString(), u"Moment 0"_s);

    // A selection received as a mask only: still a selection, not a lasso grow.
    const VrHub::Product maskOnly = VrHub::parseProduct(productEvent(R"({"product":"moment",
        "recipe":{"product":{"replay":[{"route":"/v1/cube/mask_apply_bin","request":{"mode":"blank_outside"}},
          {"route":"/v1/products/moment","request":{}}]},"parameters":{"Mask":"none"}}})"));
    QCOMPARE(VrHub::provenanceParams(maskOnly).value(u"Mask"_s).toString(),
             u"the selection (outside blanked); no threshold"_s);

    // The whole cube, or a removed selection: the record's own words stay.
    const VrHub::Product whole = VrHub::parseProduct(productEvent(R"({"product":"moment",
        "recipe":{"product":{"replay":[{"route":"/v1/products/moment","request":{}}]},
          "parameters":{"Mask":"none"}}})"));
    QVERIFY(VrHub::selectionMeasured(whole).isEmpty());
    QCOMPARE(VrHub::provenanceParams(whole).value(u"Mask"_s).toString(), u"none"_s);
    QVERIFY(!VrHub::provenanceParams(whole).contains(u"File"_s));
    const VrHub::Product removed = VrHub::parseProduct(productEvent(R"({"product":"moment",
        "recipe":{"product":{"replay":[{"route":"/v1/cube/mask_apply_bin","request":{"mode":"blank_inside"}},
          {"route":"/v1/products/moment","request":{}}]},"parameters":{"Mask":"none"}}})"));
    QCOMPARE(VrHub::provenanceParams(removed).value(u"Mask"_s).toString(), u"none"_s);
    // A threshold the page did set is not overwritten.
    const VrHub::Product thresholded = VrHub::parseProduct(productEvent(R"({"product":"moment",
        "recipe":{"product":{"replay":[{"route":"/v1/cube/mask_apply_bin","request":{"mode":"blank_outside"}}]},
          "parameters":{"Mask":">= 0.5"}}})"));
    QCOMPARE(VrHub::provenanceParams(thresholded).value(u"Mask"_s).toString(), u">= 0.5"_s);
}

void TestVrHeadsetHub::spectrumFileIsRead()
{
    QVector<double> x, y;
    QString xl, yl;
    QVERIFY(VrHub::parseSpectrumCsv("# made in the headset\nvelocity_kms,flux_jy\n-10,0.5\n0,nan\n10,1.5\n",
                                    x, y, &xl, &yl));
    QCOMPARE(x, (QVector<double>{ -10, 0, 10 }));
    QCOMPARE(y.size(), 3);
    QVERIFY(std::isnan(y.at(1)));
    QCOMPARE(xl, u"velocity_kms"_s);
    QCOMPARE(yl, u"flux_jy"_s);
    QVERIFY(VrHub::parseSpectrumCsv("1 2\n3 4\n", x, y));
    QVERIFY(!VrHub::parseSpectrumCsv("only,a,header\n", x, y));
}

namespace {

// Written by the backend's own worker_spectrum_table (format=fits) on a
// 6-channel VRAD cube (CRVAL3 1000 m/s, CDELT3 5000 m/s, BUNIT Jy/beam) at
// pixel (1, 2), whose channel 3 is blank there: radius 0 and radius 1.5.
QByteArray spectrumFixture(const char *name)
{
    QFile f(QStringLiteral(VISIVO_TEST_DATA_DIR "/vr/") + QString::fromLatin1(name));
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

}   // namespace

void TestVrHeadsetHub::spectrumFitsTableIsReadLikeTheCsv()
{
    const QByteArray fits = spectrumFixture("spectrum_table_pixel.fits");
    QVERIFY(!fits.isEmpty());
    QVector<double> x, y;
    QString xl, yl, error;
    QVERIFY2(VrHub::parseSpectrumFile(fits, x, y, &xl, &yl, &error), qPrintable(error));
    QCOMPARE(x, (QVector<double>{ 1000, 6000, 11000, 16000, 21000, 26000 }));
    QCOMPARE(y.size(), 6);
    QVERIFY(std::isnan(y.at(3)));
    QCOMPARE(y.at(0), 5.5);
    QCOMPARE(y.at(5), 55.5);

    // The same spectrum in the CSV form the same worker writes: one product.
    const QByteArray csv = "# VisIVO spectrum export\n# dataset: tiny_cube.fits\n# pixel:   (1, 2)\n"
                           "# samples: 6\nVRAD (m / s),Intensity (Jy/beam)\n1000,5.5\n6000,15.5\n"
                           "11000,25.5\n16000,nan\n21000,45.5\n26000,55.5\n";
    QVector<double> cx, cy;
    QString cxl, cyl;
    QVERIFY(VrHub::parseSpectrumFile(csv, cx, cy, &cxl, &cyl));
    QCOMPARE(xl, cxl);
    QCOMPARE(yl, cyl);
    QCOMPARE(x, cx);
    QCOMPARE(y.size(), cy.size());
    for (int i = 0; i < y.size(); ++i)
        QVERIFY(std::isnan(y.at(i)) ? std::isnan(cy.at(i)) : y.at(i) == cy.at(i));
}

void TestVrHeadsetHub::apertureFitsTableIsAMean()
{
    QVector<double> x, y;
    QString xl, yl;
    QVERIFY(VrHub::parseSpectrumFile(spectrumFixture("spectrum_table_aperture.fits"), x, y, &xl, &yl));
    QCOMPARE(xl, u"VRAD (m / s)"_s);
    QCOMPARE(yl, u"Mean intensity (Jy/beam)"_s);
    QCOMPARE(y.size(), 6);
    QCOMPARE(y.at(3), 35.5);   // the blank pixel is left out of the mean
}

void TestVrHeadsetHub::brokenFitsTablesAreRefused()
{
    const QByteArray fits = spectrumFixture("spectrum_table_pixel.fits");
    QVERIFY(!fits.isEmpty());
    QVector<double> x, y;
    QString error;
    // Cut inside the table's data.
    QVERIFY(!VrHub::parseSpectrumFile(fits.left(2 * 2880 + 40), x, y, nullptr, nullptr, &error));
    QVERIFY(y.isEmpty());
    QVERIFY(!error.isEmpty());
    // The primary header alone: no table.
    error.clear();
    QVERIFY(!VrHub::parseSpectrumFile(fits.left(2880), x, y, nullptr, nullptr, &error));
    QVERIFY(!error.isEmpty());
    // No END card anywhere.
    QVERIFY(!VrHub::parseSpectrumFile(QByteArray("SIMPLE  =                    T").leftJustified(2880, ' '),
                                      x, y));
    // A text column is never read as numbers: without SPECTRAL the table is
    // read by its first two numeric columns, and labelled by their names.
    QByteArray text = fits;
    const int at = text.indexOf("TFORM2  = 'D       '");
    QVERIFY(at > 0);
    text.replace(at, 20, "TFORM2  = '8A      '");
    QString xl, yl;
    QVERIFY(VrHub::parseSpectrumFile(text, x, y, &xl, &yl));
    QCOMPARE(x, (QVector<double>{ 0, 1, 2, 3, 4, 5 }));
    QCOMPARE(xl, u"CHANNEL"_s);
    QCOMPARE(yl, u"VALUE (Jy/beam)"_s);
    // With VALUE a text column too, nothing is left to plot.
    const int at3 = text.indexOf("TFORM3  = 'D       '");
    QVERIFY(at3 > 0);
    text.replace(at3, 20, "TFORM3  = '8A      '");
    QVERIFY(!VrHub::parseSpectrumFile(text, x, y));

    // Sizes a header makes up are refused before they are used: none of them
    // may overflow into a read outside the file.
    const auto withCard = [](QByteArray f, int from, const char *key, const QByteArray &value) {
        for (int p = from; p + 80 <= f.size(); p += 80)
            if (f.mid(p, 8).trimmed() == key) {
                f.replace(p, 80, (QByteArray(key).leftJustified(8, ' ') + "= " + value).leftJustified(80, ' '));
                break;
            }
        return f;
    };
    QVERIFY(!VrHub::parseSpectrumFile(withCard(fits, 0, "BITPIX", "9223372036854775807"), x, y));
    QVERIFY(!VrHub::parseSpectrumFile(withCard(fits, 2880, "TFORM1", "'9223372036854775807A'"), x, y));
    QVERIFY(!VrHub::parseSpectrumFile(withCard(fits, 2880, "TFORM1", "'99999999999999999999A'"), x, y));
    QByteArray huge = withCard(fits, 2880, "NAXIS", "0");
    huge = withCard(huge, 2880, "NAXIS1", "4611686018427387904");
    huge = withCard(huge, 2880, "NAXIS2", "4");
    QVERIFY(!VrHub::parseSpectrumFile(huge, x, y));
    QVERIFY(!VrHub::parseSpectrumFile(withCard(fits, 2880, "NAXIS2", "4611686018427387904"), x, y));
    QVERIFY(y.isEmpty());
}

void TestVrHeadsetHub::lookAndClipAreRead()
{
    const VrHub::Look l = VrHub::parseLook(QJsonDocument::fromJson(
            R"({"colormap":"magma","threshold":0.012,"color_max":0.4,"opacity":0.8,"gamma":1.2,"mode":1,"stretch":"log"})")
                                                   .object());
    QCOMPARE(l.colormap, u"magma"_s);
    QCOMPARE(*l.threshold, 0.012);
    QCOMPARE(*l.colourMax, 0.4);
    QCOMPARE(l.mode, u"1"_s);
    QCOMPARE(l.stretch, u"log"_s);
    QVERIFY(!VrHub::parseLook(QJsonObject{ { u"threshold"_s, u"high"_s } }).threshold);

    const auto clipOf = [](const char *json) {
        return VrHub::parseClip(QJsonDocument::fromJson(QByteArray(json)).object());
    };
    VrHub::Clip c = clipOf(R"({"box":{"min":[1,2,3],"max":[10,20,30]}})");
    QVERIFY(c.set);
    QCOMPARE(c.max[2], 30.0);
    c = clipOf(R"({"box":[10,1,2,20,3,30]})");   // ends in either order
    QVERIFY(c.set);
    QCOMPARE(c.min[0], 1.0);
    QCOMPARE(c.max[0], 10.0);
    c = clipOf(R"({"box":[[1,10],[2,20],[3,30]]})");
    QVERIFY(c.set);
    QCOMPARE(c.min[1], 2.0);
    QVERIFY(clipOf(R"({"min":[0,0,0],"max":[5,5,5]})").set);
    QVERIFY(!clipOf(R"({"box":null})").set);
    QVERIFY(!clipOf(R"({"box":[1,2,3]})").set);
    QVERIFY(!clipOf(R"({"box":{"min":[1,2],"max":[1,2,3]}})").set);

    // The render session's set_crop box: fractions with the faces at the
    // outer pixel edges, null for no clip or the whole cube.
    const VrHub::Clip half = clipOf(R"({"box":[[0,4],[5,9],[0,19]]})");
    const QVariantMap crop = VrHub::cropCommandBox(half, { 10, 10, 20 }).toMap();
    QCOMPARE(crop.value(u"min"_s).toList().at(1).toDouble(), 0.5);
    QCOMPARE(crop.value(u"max"_s).toList().at(0).toDouble(), 0.5);
    QCOMPARE(crop.value(u"max"_s).toList().at(2).toDouble(), 1.0);
    QVERIFY(VrHub::cropCommandBox(clipOf(R"({"box":[[0,9],[0,9],[0,19]]})"), { 10, 10, 20 }).isNull());
    QVERIFY(VrHub::cropCommandBox(VrHub::Clip{}, { 10, 10, 20 }).isNull());
    // The mapper's plane for a face drawn at d: the render session's inverse
    // (d = o - s/2 + (p - o) n / (n - 1)), so drawing it gives d back.
    for (const double d : { -0.5, 1.5, 4.5, 9.5 }) {
        const double p = VrHub::gpuCropPlane(d, 0.0, 1.0, 10);
        QVERIFY(qAbs((0.0 - 0.5 + (p - 0.0) * 10.0 / 9.0) - d) < 1e-12);
    }
    QCOMPARE(VrHub::gpuCropPlane(-0.5, 0.0, 1.0, 10), 0.0);
    QCOMPARE(VrHub::gpuCropPlane(9.5, 0.0, 1.0, 10), 9.0);
    QCOMPARE(VrHub::gpuCropPlane(3.0, 2.0, 1.0, 1), 2.0);

    VrHub::Event e = hubEvent(1, u"look"_s, u"/d/m33.fits"_s);
    QVERIFY(VrHub::aboutCube(e, u"/d/m33.fits"_s, u"x"_s));
    QVERIFY(!VrHub::aboutCube(e, u"/d/other.fits"_s, u"x"_s));
    e.cubePath.clear();
    e.payload.insert(u"dataset_id"_s, u"ds1"_s);
    QVERIFY(VrHub::aboutCube(e, u"/d/other.fits"_s, u"ds1"_s));
}

void TestVrHeadsetHub::colormapsMapToTheDesktops()
{
    const QStringList desktop{ u"Inferno"_s, u"Viridis"_s, u"Magma"_s, u"Gray"_s };
    QCOMPARE(VrHub::desktopColormap(u"viridis"_s, desktop), u"Viridis"_s);
    QCOMPARE(VrHub::desktopColormap(u"grey"_s, desktop), u"Gray"_s);
    QVERIFY(VrHub::desktopColormap(u"hot"_s, desktop).isEmpty());
    QVERIFY(VrHub::desktopColormap(QString(), desktop).isEmpty());
}

namespace {
/// A connected page showing the cube at @p path.
VrHub::Headset headsetShowing(const QString &client, const QString &path)
{
    VrHub::Headset h;
    h.client = client;
    h.cube.path = path;
    return h;
}
} // namespace

void TestVrHeadsetHub::followingTheLookIsOnUntilUnticked()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString ini = dir.filePath(u"follow.ini"_s);
    {
        // Never chosen: on, so a colour map picked in VR shows on the desktop.
        const QSettings fresh(ini, QSettings::IniFormat);
        QVERIFY(VrHub::followLookEnabled(fresh));
    }
    {
        QSettings s(ini, QSettings::IniFormat);
        VrHub::setFollowLookEnabled(s, false);
    }
    {
        // Unticked once: off for the windows opened afterwards.
        const QSettings later(ini, QSettings::IniFormat);
        QVERIFY(!VrHub::followLookEnabled(later));
    }
    {
        QSettings s(ini, QSettings::IniFormat);
        VrHub::setFollowLookEnabled(s, true);
    }
    const QSettings again(ini, QSettings::IniFormat);
    QVERIFY(VrHub::followLookEnabled(again));
}

void TestVrHeadsetHub::aVariableSwitchedInTheHeadsetIsFollowedByItsWindow()
{
    // Issue #317: the headset's picker switched rho → vx1; the window showing
    // rho (with vx1 and prs among its Field products) follows, once.
    const QString rho = u"/d/rho.0000.flt::pluto-var=rho"_s;
    const QString vx1 = u"/d/rho.0000.flt::pluto-var=vx1"_s;
    const QString prs = u"/d/rho.0000.flt::pluto-var=prs"_s;
    const QList<QPair<QString, QString>> siblings{ { u"rho"_s, rho }, { u"vx1"_s, vx1 }, { u"prs"_s, prs } };
    const auto variable = [](qint64 seq, const QString &to, const QString &field, const QString &from) {
        VrHub::Event e = hubEvent(seq, u"cube"_s, to);
        e.payload.insert(u"field"_s, field);
        e.payload.insert(u"from"_s, from);
        return e;
    };
    VrHub::ActivityLog log;
    log.add({ hubEvent(1, u"cube"_s, rho), variable(2, vx1, u"vx1"_s, rho) });
    QPair<int, qint64> mark{ -1, 0 };
    const auto f = VrHub::fieldToFollow(log.events(), siblings, rho, mark);
    QVERIFY(f.has_value());
    QCOMPARE(f->first, u"vx1"_s);
    QCOMPARE(f->second, vx1);
    QCOMPARE(mark.second, qint64(2));
    // Once.
    QVERIFY(!VrHub::fieldToFollow(log.events(), siblings, rho, mark).has_value());
    // Not the window of another cube (vx1's own, another file's): left to the window it came from.
    QPair<int, qint64> other{ -1, 0 };
    QVERIFY(!VrHub::fieldToFollow(log.events(), siblings, vx1, other).has_value());
    QVERIFY(!VrHub::fieldToFollow(log.events(), {}, u"/d/m33.fits"_s, other).has_value());
    QCOMPARE(other.second, qint64(0));
    // An ordinary switch (no field) after it: the older variable switch is overtaken.
    log.add({ hubEvent(3, u"cube"_s, u"/d/m33.fits"_s) });
    QPair<int, qint64> late{ -1, 0 };
    QVERIFY(!VrHub::fieldToFollow(log.events(), siblings, rho, late).has_value());
    // A variable that is not among this window's siblings: marked, nothing opened.
    VrHub::ActivityLog alien;
    alien.add({ variable(4, u"/d/x.bin::vbt-field=1"_s, u"T"_s, rho) });
    QPair<int, qint64> m2{ -1, 0 };
    QVERIFY(!VrHub::fieldToFollow(alien.events(), siblings, rho, m2).has_value());
    QCOMPARE(m2.second, qint64(4));
    // A switch older than the window: marked, not followed.
    VrHub::ActivityLog before;
    VrHub::Event old = variable(5, vx1, u"vx1"_s, rho);
    old.timeMs = 1000;
    before.add({ old });
    QPair<int, qint64> m3{ -1, 0 };
    QVERIFY(!VrHub::fieldToFollow(before.events(), siblings, rho, m3, 2000).has_value());
    QCOMPARE(m3.second, qint64(5));
    QPair<int, qint64> m4{ -1, 0 };
    QVERIFY(VrHub::fieldToFollow(before.events(), siblings, rho, m4, 500).has_value());

    // Issue #798: the window sent its active pane's variable (prs), not its own field. A switch
    // away from prs is this window's too, and one back to the window's own field is followed.
    VrHub::ActivityLog fromPane;
    fromPane.add({ hubEvent(6, u"cube"_s, prs), variable(7, vx1, u"vx1"_s, prs) });
    QPair<int, qint64> m5{ -1, 0 };
    QVERIFY(!VrHub::fieldToFollow(fromPane.events(), siblings, rho, m5).has_value());   // not told
    QPair<int, qint64> m6{ -1, 0 };
    const auto viaPane = VrHub::fieldToFollow(fromPane.events(), siblings, rho, m6, 0, { prs });
    QVERIFY(viaPane.has_value());
    QCOMPARE(viaPane->second, vx1);
    VrHub::ActivityLog back;
    back.add({ variable(8, rho, u"rho"_s, prs) });
    QPair<int, qint64> m7{ -1, 0 };
    const auto toOwn = VrHub::fieldToFollow(back.events(), siblings, rho, m7, 0, { prs });
    QVERIFY(toOwn.has_value());
    QCOMPARE(toOwn->second, rho);   // the window's own field: its slice
}

void TestVrHeadsetHub::theLookIsFollowedWhileTheCubeIsOnShow()
{
    const QString cube = u"/d/m33.fits"_s;
    VrHub::ActivityLog log;
    log.add({ hubEvent(1, u"cube"_s, cube), hubEvent(2, u"look"_s, cube), hubEvent(3, u"clip"_s, cube),
              hubEvent(4, u"look"_s, u"/d/other.fits"_s) });

    // Presence a poll behind: nothing yet, and nothing is consumed either.
    VrHub::FollowMarks marks;
    QVERIFY(!VrHub::nextToFollow(log.events(), {}, cube, QString(), marks).any());
    QVERIFY(!VrHub::nextToFollow(log.events(), { headsetShowing(u"page-1"_s, u"/d/other.fits"_s) },
                                 cube, QString(), marks)
                     .any());
    // Another page showing this cube does not make page-1's look current.
    QVERIFY(!VrHub::nextToFollow(log.events(), { headsetShowing(u"page-2"_s, cube) }, cube, QString(),
                                 marks)
                     .any());
    QCOMPARE(marks.look.second, qint64(0));

    // Listed as showing it: the latest look and clip of this cube, not the
    // other cube's look.
    const QList<VrHub::Headset> onShow{ headsetShowing(u"page-1"_s, cube) };
    VrHub::FollowStep step = VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks);
    QVERIFY(step.look && step.clip);
    QCOMPARE(step.look->seq, qint64(2));
    QCOMPARE(step.clip->seq, qint64(3));

    // The page then moved to another cube and came back: the look it had
    // before is re-based there, not what it shows, so it is never applied,
    // even once the page shows this cube again.
    VrHub::ActivityLog moved;
    moved.add({ hubEvent(1, u"cube"_s, cube), hubEvent(2, u"look"_s, cube),
                hubEvent(3, u"cube"_s, u"/d/other.fits"_s), hubEvent(4, u"cube"_s, cube) });
    VrHub::FollowMarks fresh;
    QVERIFY(!VrHub::nextToFollow(moved.events(), onShow, cube, QString(), fresh).any());
    QCOMPARE(fresh.look.second, qint64(2));   // stale for good
    // A look set after coming back is followed.
    moved.add({ hubEvent(5, u"look"_s, cube) });
    step = VrHub::nextToFollow(moved.events(), onShow, cube, QString(), fresh);
    QVERIFY(step.look);
    QCOMPARE(step.look->seq, qint64(5));

    // A page closed since (not listed any more) is not followed.
    VrHub::ActivityLog gone;
    gone.add({ hubEvent(2, u"look"_s, cube) });
    VrHub::FollowMarks none;
    QVERIFY(!VrHub::nextToFollow(gone.events(), { headsetShowing(u"page-9"_s, cube) }, cube, QString(),
                                 none)
                     .any());

    // A cube named by its dataset id only.
    VrHub::Event byId = hubEvent(6, u"look"_s, QString());
    byId.payload.insert(u"dataset_id"_s, u"ds1"_s);
    VrHub::Headset showsId;
    showsId.client = u"page-1"_s;
    showsId.cube.datasetId = u"ds1"_s;
    VrHub::FollowMarks idMarks;
    QVERIFY(VrHub::nextToFollow({ byId }, { showsId }, u"/elsewhere.fits"_s, u"ds1"_s, idMarks).look);
}

void TestVrHeadsetHub::aFollowedLookIsNeverAppliedTwice()
{
    // The desktop never posts looks or clips, so nothing it applies comes
    // back as a new event; what does come again (each activity poll, each
    // presence change) must not be applied again.
    const QString cube = u"/d/m33.fits"_s;
    const QList<VrHub::Headset> onShow{ headsetShowing(u"page-1"_s, cube) };
    VrHub::ActivityLog log;
    log.add({ hubEvent(1, u"cube"_s, cube), hubEvent(2, u"look"_s, cube), hubEvent(3, u"clip"_s, cube) });
    VrHub::FollowMarks marks;
    QVERIFY(VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
    for (int i = 0; i < 3; ++i)
        QVERIFY(!VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
    // An unrelated event (a product) brings nothing back either.
    log.add({ hubEvent(4, u"product"_s, cube) });
    QVERIFY(!VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
    // Only a newer look of the headset's is applied, and only it.
    log.add({ hubEvent(5, u"look"_s, cube) });
    const VrHub::FollowStep step = VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks);
    QVERIFY(step.look && !step.clip);
    QCOMPARE(step.look->seq, qint64(5));
    QVERIFY(!VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
    // A restarted backend numbers again from 1, in a newer epoch: a new look.
    log.add({ hubEvent(1, u"look"_s, cube, 1) });
    QVERIFY(VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).look);
    // Ticked again: the marks are cleared and what is on show is applied once.
    marks = {};
    QVERIFY(VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
    QVERIFY(!VrHub::nextToFollow(log.events(), onShow, cube, QString(), marks).any());
}

void TestVrHeadsetHub::followedChangesAreSaid()
{
    QCOMPARE(VrHub::followedText(true, true, false), u"Colour map and threshold from the headset"_s);
    QCOMPARE(VrHub::followedText(true, false, false), u"Colour map from the headset"_s);
    QCOMPARE(VrHub::followedText(false, true, true), u"Threshold and clip box from the headset"_s);
    QCOMPARE(VrHub::followedText(true, true, true),
             u"Colour map, threshold and clip box from the headset"_s);
    QCOMPARE(VrHub::followedText(false, false, true, u"hot"_s),
             u"Clip box from the headset (the headset's colour map hot has no counterpart here)"_s);
    QCOMPARE(VrHub::followedText(false, false, false, u"hot"_s),
             u"The headset's colour map hot has no counterpart here"_s);
    // Nothing changed (the same look again): nothing to say.
    QVERIFY(VrHub::followedText(false, false, false).isEmpty());
}

void TestVrHeadsetHub::clientCallsTheHubRoutes()
{
    FakeHub fake;
    QVERIFY(fake.server.isListening());
    fake.headsets = R"({"headsets":[{"client":"p1","transport":"pair","in_vr":true}]})";
    BackendClient client(fake.url(), u"tok-xyz"_s);
    client.setSessionId(u"sess-1"_s);

    const BackendVrHubReply presence = client.vrHeadsets();
    QCOMPARE(presence.httpStatus, 200);
    QCOMPARE(VrHub::parsePresence(presence.httpStatus, presence.body).headsets.size(), 1);
    const int get = fake.find(u"GET /v1/vr/headset "_s);
    QVERIFY(get >= 0);
    QVERIFY(fake.heads.at(get).toLower().contains("x-visivo-token: tok-xyz"));
    QVERIFY(fake.heads.at(get).toLower().contains("x-visivo-session: sess-1"));

    VrLink::Inputs in;
    in.token = u"tok-xyz"_s;
    in.datasetId = u"ds1"_s;
    in.path = u"/d/m33.fits"_s;
    const BackendVrHubReply sent = client.sendVrHeadsetCommand(VrHub::showCommandBody(in, u"p1"_s));
    QCOMPARE(VrHub::interpretCommand(sent.httpStatus, sent.body, sent.error).outcome,
             VrHub::CommandResult::Outcome::Sent);
    const int post = fake.find(u"POST /v1/vr/headset/command "_s);
    QVERIFY(post >= 0);
    QVERIFY(!fake.bodies.at(post).contains("tok-xyz"));
    QCOMPARE(QJsonDocument::fromJson(fake.bodies.at(post)).object().value(u"client"_s).toString(), u"p1"_s);

    fake.commandStatus = 404;
    fake.commandBody = R"({"detail":"No headset page is connected."})";
    const BackendVrHubReply none = client.sendVrHeadsetCommand(VrHub::showCommandBody(in));
    QCOMPARE(VrHub::interpretCommand(none.httpStatus, none.body, none.error).outcome,
             VrHub::CommandResult::Outcome::NoHeadset);

    fake.activity = R"({"events":[{"seq":1,"kind":"cube","summary":"Switched"}],"next":1})";
    const BackendVrHubReply act = client.vrActivity(0, 0);
    QCOMPARE(VrHub::parseActivity(act.httpStatus, act.body).events.size(), 1);
    QVERIFY(fake.find(u"GET /v1/vr/activity?after=0&wait=0 "_s) >= 0);
}

void TestVrHeadsetHub::linkFollowsPresenceAndActivity()
{
    FakeHub fake;
    QVERIFY(fake.server.isListening());
    fake.headsets = R"({"headsets":[{"client":"p1","transport":"pair","in_vr":false}]})";
    fake.activity = R"({"events":[{"seq":1,"client":"p1","kind":"product","summary":"Moment 0",
                       "payload":{"product":"moment","path":"/w/m0.fits"}},
                      {"seq":2,"client":"p1","kind":"look","cube_path":"/d/c.fits","payload":{"colormap":"magma"}}],
                      "next":2,"instance":"inst-1"})";
    fake.activityNext = "2";
    QObject userA, userB;
    HeadsetHubLink *link = HeadsetHubLink::forSession(fake.url(), u"tok"_s, u"sess-1"_s);
    QVERIFY(link);
    // One link per session, whichever window asks.
    QCOMPARE(HeadsetHubLink::forSession(fake.url() + u"/"_s, u"tok"_s, u"sess-1"_s), link);
    QVERIFY(HeadsetHubLink::forSession(fake.url(), u"tok"_s, u"sess-2"_s) != link);
    QSignalSpy presence(link, &HeadsetHubLink::headsetsChanged);
    QSignalSpy activity(link, &HeadsetHubLink::activityChanged);
    link->addUser(&userA);
    link->addUser(&userB);
    QTRY_COMPARE(link->headsets().size(), 1);
    QTRY_COMPARE(link->activity().events().size(), 2);
    QCOMPARE(presence.count(), 1);
    QVERIFY(activity.count() >= 1);
    QCOMPARE(link->activity().events().first().seq, qint64(2));
    // The backend restarts (another instance): its ring is read again from
    // the start, as a newer epoch, and listed above the old events.
    fake.activity = R"({"events":[{"seq":1,"client":"p1","kind":"cube","summary":"Switched"}],
                       "next":1,"instance":"inst-2"})";
    fake.activityNext = "1";
    fake.instance = "inst-2";
    QTRY_COMPARE(link->activity().events().size(), 3);
    QCOMPARE(link->activity().events().first().epoch, 1);
    QCOMPARE(link->activity().events().first().kind, u"cube"_s);
    // Repeated presence answers that change nothing are not announced again.
    link->refreshPresence();
    QTest::qWait(200);
    QCOMPARE(presence.count(), 1);
    QPointer<HeadsetHubLink> watch(link);
    link->removeUser(&userA);
    QVERIFY(watch->running());
    link->removeUser(&userB);
    QTRY_VERIFY(!watch);
    // The leftover link of sess-2 had no user: drop it by giving it one and taking it away.
    QObject tmp;
    HeadsetHubLink *other = HeadsetHubLink::forSession(fake.url(), u"tok"_s, u"sess-2"_s);
    QPointer<HeadsetHubLink> otherWatch(other);
    other->addUser(&tmp);
    other->removeUser(&tmp);
    QTRY_VERIFY(!otherWatch);
}

void TestVrHeadsetHub::linkStopsQuietlyOnAnOldBackend()
{
    FakeHub fake;
    QVERIFY(fake.server.isListening());
    fake.oldBackend = true;
    QObject user;
    HeadsetHubLink *link = HeadsetHubLink::forSession(fake.url(), u"tok"_s, u"sess-old"_s);
    QSignalSpy stopped(link, &HeadsetHubLink::stopped);
    link->addUser(&user);
    QTRY_COMPARE(stopped.count(), 1);
    QVERIFY(!link->supported());
    QVERIFY(!link->running());
    QVERIFY(link->headsets().isEmpty());
    const int requests = fake.lines.size();
    QTest::qWait(300);
    QVERIFY(fake.lines.size() <= requests + 1);   // nothing more is asked
    // Not even by a probe later, nor by a window that joins: FastAPI said it.
    link->setReprobeInterval(50);
    QObject late;
    link->addUser(&late);
    QTest::qWait(300);
    QVERIFY(fake.lines.size() <= requests + 1);
    QVERIFY(!link->running());
    QPointer<HeadsetHubLink> watch(link);
    link->removeUser(&late);
    link->removeUser(&user);
    QTRY_VERIFY(!watch);
}

void TestVrHeadsetHub::onlyFastApisOwn404IsForGood()
{
    // Both are "no hub" for now; only FastAPI's own JSON answer is for good.
    QVERIFY(VrHub::parsePresence(404, R"({"detail":"Not Found"})").unsupportedForGood);
    QVERIFY(VrHub::parseActivity(405, R"({"detail":"Method Not Allowed"})").unsupportedForGood);
    for (const QByteArray &body : { QByteArray("<html>404 Not Found</html>"), QByteArray(),
                                    QByteArray(R"({"error":"Not Found"})") }) {
        const VrHub::Presence p = VrHub::parsePresence(404, body);
        QVERIFY(p.unsupported);
        QVERIFY(!p.unsupportedForGood);
        QVERIFY(!VrHub::parseActivity(404, body).unsupportedForGood);
    }
    // A route's own 404 is neither.
    const VrHub::Presence own = VrHub::parsePresence(404, R"({"detail":"Unknown session."})");
    QVERIFY(!own.unsupported && !own.unsupportedForGood);
    QVERIFY(!visivo::isFastApiMissingRouteReply(405, R"({"detail":"Not Found"})"));
    QVERIFY(!visivo::isFastApiMissingRouteReply(200, R"({"detail":"Not Found"})"));
}

void TestVrHeadsetHub::linkAsksAgainAfterAnAmbiguous404()
{
    // A tunnel answers its own HTML 404 while the backend restarts behind it:
    // the link stops, but asks again later and comes back with the hub.
    FakeHub fake;
    QVERIFY(fake.server.isListening());
    fake.proxyNotFound = true;
    fake.headsets = R"({"headsets":[{"client":"p1","transport":"pair","in_vr":true}]})";
    QObject user;
    HeadsetHubLink *link = HeadsetHubLink::forSession(fake.url(), u"tok"_s, u"sess-proxy"_s);
    link->setReprobeInterval(400);
    QSignalSpy stopped(link, &HeadsetHubLink::stopped);
    QSignalSpy presence(link, &HeadsetHubLink::headsetsChanged);
    link->addUser(&user);
    QTRY_COMPARE(stopped.count(), 1);
    QVERIFY(!link->supported());
    QVERIFY(!link->running());
    // Still the proxy at the next probe: asked, and said only once.
    const int requests = fake.lines.size();
    QTRY_VERIFY_WITH_TIMEOUT(fake.lines.size() > requests, 2000);
    QTest::qWait(100);
    QCOMPARE(stopped.count(), 1);
    QVERIFY(!link->supported());
    // The backend is back: the next probe finds the hub and the windows hear it.
    fake.proxyNotFound = false;
    QTRY_VERIFY_WITH_TIMEOUT(link->supported(), 3000);
    QVERIFY(link->running());
    QTRY_COMPARE(link->headsets().size(), 1);
    QVERIFY(presence.count() >= 1);
    QCOMPARE(stopped.count(), 1);

    // Taken for missing again; a window that joins asks at once, not a
    // probe interval later.
    fake.proxyNotFound = true;
    link->setReprobeInterval(HeadsetHubLink::kReprobeIntervalMs);
    QTRY_VERIFY_WITH_TIMEOUT(!link->supported(), HeadsetHubLink::kPresenceIntervalMs + 3000);
    QTRY_VERIFY(!link->running());
    fake.proxyNotFound = false;
    QObject late;
    link->addUser(&late);
    QTRY_VERIFY_WITH_TIMEOUT(link->supported(), 2000);
    QPointer<HeadsetHubLink> watch(link);
    link->removeUser(&late);
    link->removeUser(&user);
    QTRY_VERIFY(!watch);
}

void TestVrHeadsetHub::bodiesMatchTheBackendsRequestModels()
{
    // The hub is #236's: until it is in this tree there is nothing to compare.
    const QString commandFile = backendFileWith(u"/v1/vr/headset/command"_s);
    if (commandFile.isEmpty())
        QSKIP("the backend's headset hub (#236) is not in this tree");
    QFile f(commandFile);
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QString source = QString::fromUtf8(f.readAll());

    VrLink::Inputs in;
    in.datasetId = u"ds1"_s;
    in.path = u"/d/v.vbt"_s;
    in.kind = u"velocity"_s;
    in.boxMpc = u"150"_s;
    const QSet<QString> sent = keysOf(VrHub::showCommandBody(in, u"p1"_s));
    bool found = false;
    for (const QSet<QString> &fields : modelFields(source))
        if (fields.contains(u"type"_s) && fields.contains(u"dataset_id"_s) && fields.contains(sent))
            found = true;
    QVERIFY2(found, qPrintable(u"no request model in %1 takes every field of the show command: "_s
                               .arg(commandFile)
                               + QStringList(sent.begin(), sent.end()).join(u", "_s)));
    // The routes and query names the desktop reads.
    const QString activityFile = backendFileWith(u"/v1/vr/activity"_s);
    QVERIFY(!activityFile.isEmpty());
    QFile a(activityFile);
    QVERIFY(a.open(QIODevice::ReadOnly));
    const QString activity = QString::fromUtf8(a.readAll());
    for (const QString &name : { u"after"_s, u"wait"_s, u"events"_s, u"next"_s })
        QVERIFY2(activity.contains(name), qPrintable(name));
    QVERIFY(source.contains(u"headsets"_s) || backendFileWith(u"\"headsets\""_s).size() > 0);
}
