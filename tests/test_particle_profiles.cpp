// test_particle_profiles.cpp
// See TestParticleProfiles.h.

#include "TestParticleProfiles.h"

#include "app/BackendClient.h"
#include "app/BackendTaskFollow.h"
#include "app/BlackHoleHistory.h"
#include "app/ObjectProperties.h"
#include "app/ParticleProfiles.h"
#include "app/ParticleSmooth.h"
#include "app/SnapshotCrop.h"
#include "app/SnapshotState.h"

#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSignalSpy>
#include <QTcpServer>
#include <QTcpSocket>
#include <QtConcurrent>
#include <QtTest>

#include <cmath>
#include <limits>
#include <functional>
#include <memory>

using namespace Qt::StringLiterals;
namespace profiles = visivo::profiles;

static double kNaNForTests() { return std::numeric_limits<double>::quiet_NaN(); }

namespace {

struct Request
{
    QByteArray method;
    QByteArray path;
    QJsonObject body;
};

struct Reply
{
    int status = 200;
    QJsonObject body;
};

/// A backend on the test's thread, as in test_diagnostics_task.cpp: each
/// request is recorded and answered by @p route.
class MockBackend : public QObject
{
public:
    explicit MockBackend(std::function<Reply(const Request &)> route) : route(std::move(route))
    {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, this, [this]() {
            while (QTcpSocket *s = server.nextPendingConnection()) {
                auto buffer = std::make_shared<QByteArray>();
                QObject::connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
                QObject::connect(s, &QTcpSocket::readyRead, this, [this, s, buffer]() {
                    *buffer += s->readAll();
                    const qsizetype end = buffer->indexOf("\r\n\r\n");
                    if (end < 0)
                        return;
                    const QByteArray head = buffer->left(end);
                    qsizetype length = 0;
                    for (const QByteArray &line : head.split('\n')) {
                        const QByteArray l = line.trimmed();
                        if (l.toLower().startsWith("content-length:"))
                            length = l.mid(15).trimmed().toLongLong();
                    }
                    if (buffer->size() < end + 4 + length)
                        return;
                    const QList<QByteArray> first = head.left(head.indexOf('\r')).split(' ');
                    Request request;
                    request.method = first.value(0);
                    request.path = first.value(1);
                    request.body = QJsonDocument::fromJson(buffer->mid(end + 4, length)).object();
                    buffer->clear();
                    requests.append(request);
                    const Reply reply = this->route(request);
                    const QByteArray payload =
                            QJsonDocument(reply.body).toJson(QJsonDocument::Compact);
                    s->write("HTTP/1.1 " + QByteArray::number(reply.status) + " X\r\n"
                             "Content-Type: application/json\r\nContent-Length: "
                             + QByteArray::number(payload.size())
                             + "\r\nConnection: close\r\n\r\n" + payload);
                    s->disconnectFromHost();
                });
            }
        });
    }
    QString url() const { return u"http://127.0.0.1:%1"_s.arg(server.serverPort()); }
    int count(const QByteArray &method, const QByteArray &path) const
    {
        int n = 0;
        for (const Request &r : requests)
            n += r.method == method && r.path == path;
        return n;
    }
    QJsonObject bodyOf(const QByteArray &path) const
    {
        for (const Request &r : requests)
            if (r.method == "POST" && r.path == path)
                return r.body;
        return {};
    }

    QTcpServer server;
    std::function<Reply(const Request &)> route;
    QList<Request> requests;
};

/// Runs @p call on a worker and serves the mock on this thread meanwhile.
template <typename Result>
Result follow(std::function<Result()> call, std::function<void()> whileWaiting = {})
{
    QFutureWatcher<Result> watcher;
    watcher.setFuture(QtConcurrent::run(call));
    QElapsedTimer clock;
    clock.start();
    while (!watcher.isFinished() && clock.elapsed() < 20000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (whileWaiting)
            whileWaiting();
    }
    if (!watcher.isFinished()) {
        Result timedOut;
        timedOut.error = u"the test timed out"_s;
        return timedOut;
    }
    return watcher.result();
}

QJsonObject profileAnswer()
{
    const QJsonObject profile{
        { u"r_lo"_s, QJsonArray{ 1.0, 10.0 } },
        { u"r_hi"_s, QJsonArray{ 10.0, 100.0 } },
        { u"r_mid"_s, QJsonArray{ 3.1622776601683795, 31.622776601683793 } },
        { u"r_mean"_s, QJsonArray{ 4.0, QJsonValue() } },
        { u"complete"_s, QJsonArray{ true, false } },
        { u"count"_s, QJsonArray{ 120, 0 } },
        { u"mass"_s, QJsonArray{ 12.0, 0.0 } },
        { u"density"_s, QJsonArray{ 0.0029, 0.0 } },
        { u"enclosed_mass"_s, QJsonArray{ 13.0, 13.0 } },
        { u"inside_r_min"_s, QJsonObject{ { u"count"_s, 7 }, { u"mass"_s, 1.0 } } },
        { u"outside_r_max"_s, QJsonObject{ { u"count"_s, 30 } } },
        { u"selected_rows"_s, 157 },
        { u"r_min"_s, 1.0 },
        { u"r_max"_s, 100.0 },
        { u"complete_radius"_s, 50.0 },
        { u"columns"_s,
          QJsonObject{ { u"temperature"_s,
                         QJsonObject{ { u"mean"_s, QJsonArray{ 1e4, QJsonValue() } },
                                      { u"std"_s, QJsonArray{ 2e3, QJsonValue() } },
                                      { u"p16"_s, QJsonArray{ 8e3, QJsonValue() } },
                                      { u"median"_s, QJsonArray{ 9.5e3, QJsonValue() } },
                                      { u"p84"_s, QJsonArray{ 1.2e4, QJsonValue() } } } } } },
        { u"velocity"_s,
          QJsonObject{ { u"centre_velocity"_s, QJsonArray{ 1.0, 2.0, 3.0 } },
                       { u"centre_velocity_from"_s, u"mass-weighted mean inside 10"_s },
                       { u"axis"_s, QJsonArray{ 0.0, 0.6, 0.8 } },
                       { u"mean_radial"_s, QJsonArray{ -5.0, QJsonValue() } },
                       { u"mean_azimuthal"_s, QJsonArray{ 2.0, QJsonValue() } },
                       { u"sigma_r"_s, QJsonArray{ 100.0, QJsonValue() } },
                       { u"sigma_theta"_s, QJsonArray{ 90.0, QJsonValue() } },
                       { u"sigma_phi"_s, QJsonArray{ 80.0, QJsonValue() } },
                       { u"sigma_1d"_s, QJsonArray{ 90.4, QJsonValue() } },
                       { u"beta"_s, QJsonArray{ 0.27, QJsonValue() } } } },
    };
    return QJsonObject{
        { u"valid"_s, true },
        { u"error"_s, u""_s },
        { u"profile"_s, profile },
        { u"centre"_s, QJsonObject{ { u"mode"_s, u"shrinking_sphere"_s },
                                    { u"centre"_s, QJsonArray{ 10.0, 20.0, 30.0 } },
                                    { u"steps"_s, 42 } } },
        { u"units"_s, QJsonObject{ { u"radius"_s, u"kpc/h"_s },
                                   { u"mass"_s, u"1e10 Msun/h"_s },
                                   { u"density"_s, u"1e10 Msun/h / (kpc/h)^3"_s },
                                   { u"columns"_s, QJsonObject{ { u"temperature"_s, u"K"_s } } } } },
        { u"provenance"_s, QJsonObject{ { u"dataset"_s, u"snap_099.hdf5"_s },
                                        { u"selection"_s, QJsonArray{ u"x < 500"_s } } } },
    };
}

QJsonObject phaseAnswer()
{
    const QJsonObject diagram{
        { u"x_edges"_s, QJsonArray{ 1.0, 10.0, 100.0 } },
        { u"y_edges"_s, QJsonArray{ 0.0, 1.0, 2.0, 3.0 } },
        { u"counts"_s, QJsonArray{ QJsonArray{ 1, 2, 3 }, QJsonArray{ 4, 0, 6 } } },
        { u"weights"_s, QJsonArray{ QJsonArray{ 0.5, 1.0, 1.5 }, QJsonArray{ 2.0, 0.0, 3.0 } } },
        { u"selected_rows"_s, 25 },
        { u"selected_weight"_s, 11.0 },
        { u"binned_rows"_s, 16 },
        { u"binned_weight"_s, 8.0 },
        { u"outside_rows"_s, 5 },
        { u"outside_weight"_s, 2.0 },
        { u"dropped_rows"_s, 4 },
        { u"dropped_weight"_s, 1.0 },
        { u"invalid_weight_rows"_s, 0 },
    };
    return QJsonObject{ { u"valid"_s, true },
                        { u"error"_s, u""_s },
                        { u"diagram"_s, diagram },
                        { u"units"_s, QJsonObject{ { u"x"_s, u"1e10 Msun/h/(kpc/h)^3"_s },
                                                   { u"y"_s, u"K"_s },
                                                   { u"weight"_s, u"1e10 Msun/h"_s } } },
                        { u"provenance"_s, QJsonObject{ { u"dataset"_s, u"snap_099.hdf5"_s } } } };
}

QJsonObject taskStatus(const QString &status, double progress, const QJsonObject &result = {})
{
    QJsonObject o{ { u"valid"_s, true },     { u"error"_s, u""_s },
                   { u"task_id"_s, u"t1"_s }, { u"status"_s, status },
                   { u"progress"_s, progress } };
    if (!result.isEmpty())
        o.insert(u"result"_s, result);
    return o;
}

const QJsonObject kCreated{ { u"valid"_s, true }, { u"error"_s, u""_s },
                            { u"task_id"_s, u"t1"_s }, { u"status"_s, u"running"_s } };

std::vector<BackendTabularFilter> oneFilter()
{
    BackendTabularFilter f;
    f.field = u"x"_s;
    f.op = u"<"_s;
    f.value = u"500"_s;
    return { f };
}

}   // namespace

void TestParticleProfiles::theProfileBodyCarriesTheCentreAndOnlyTheRangesGiven()
{
    profiles::ProfileRequest req;
    req.datasetId = u"d1"_s;
    req.bins = 1000;   // clamped to the route's 256
    req.columns = { u"temperature"_s, u"radial_velocity"_s };
    QJsonObject body{ { u"dataset_id"_s, u"d1"_s }, { u"limit"_s, 100 }, { u"offset"_s, 0 } };
    profiles::addProfileFields(body, req);
    QVERIFY(!body.contains(u"limit"_s) && !body.contains(u"offset"_s));
    QCOMPARE(body.value(u"bins"_s).toInt(), 256);
    QCOMPARE(body.value(u"centre"_s).toObject().value(u"mode"_s).toString(),
             u"shrinking_sphere"_s);
    QVERIFY(!body.contains(u"r_min"_s) && !body.contains(u"r_max"_s));
    QCOMPARE(body.value(u"columns"_s).toArray().size(), 2);
    QVERIFY(!body.contains(u"axis"_s));   // the backend's angular momentum
    req.axis = std::array<double, 3>{ 0.0, 0.0, 1.0 };
    body = {};
    profiles::addProfileFields(body, req);
    QCOMPARE(body.value(u"axis"_s).toArray().at(2).toDouble(), 1.0);

    req.rMin = 0.5;
    req.rMax = 300.0;
    req.centre.mode = profiles::CentreMode::Point;
    req.centre.point = { 1.0, 2.0, 3.0 };
    body = {};
    profiles::addProfileFields(body, req);
    QCOMPARE(body.value(u"r_min"_s).toDouble(), 0.5);
    QCOMPARE(body.value(u"r_max"_s).toDouble(), 300.0);
    const QJsonObject point = body.value(u"centre"_s).toObject();
    QCOMPARE(point.value(u"mode"_s).toString(), u"point"_s);
    QCOMPARE(point.value(u"point"_s).toArray().at(2).toDouble(), 3.0);

    req.centre.mode = profiles::CentreMode::Target;
    req.centre.targetDatasetId = u"subfind1"_s;
    req.centre.targetRow = 12;
    QVERIFY(req.centre.usable());
    body = {};
    profiles::addProfileFields(body, req);
    const QJsonObject target = body.value(u"centre"_s).toObject();
    QCOMPARE(target.value(u"mode"_s).toString(), u"target"_s);
    QCOMPARE(target.value(u"target_dataset_id"_s).toString(), u"subfind1"_s);
    QCOMPARE(target.value(u"target_row"_s).toInteger(), 12);

    profiles::CentreChoice incomplete;
    incomplete.mode = profiles::CentreMode::Point;
    incomplete.point = { 1.0, profiles::kNaN, 3.0 };
    QVERIFY(!incomplete.usable());
}

void TestParticleProfiles::thePhaseBodySendsACentreOnlyForRadialAxes()
{
    profiles::PhaseRequest req;
    req.datasetId = u"d1"_s;
    req.x = { u"rho"_s, true, 64, 1e-3, 10.0 };
    req.y = { u"temperature"_s, true, 2000 };
    req.weightField = u"mass"_s;
    req.centre = profiles::CentreChoice{};
    QJsonObject body;
    profiles::addPhaseFields(body, req);
    const QJsonObject x = body.value(u"x"_s).toObject();
    QCOMPARE(x.value(u"scale"_s).toString(), u"log"_s);
    QCOMPARE(x.value(u"min"_s).toDouble(), 1e-3);
    QCOMPARE(x.value(u"max"_s).toDouble(), 10.0);
    const QJsonObject y = body.value(u"y"_s).toObject();
    QCOMPARE(y.value(u"bins"_s).toInt(), 512);
    QVERIFY(!y.contains(u"min"_s) && !y.contains(u"max"_s));   // both or neither
    QCOMPARE(body.value(u"weight_field"_s).toString(), u"mass"_s);
    QVERIFY(!body.contains(u"centre"_s));   // neither axis is radial

    req.x.field = u"radius"_s;
    body = {};
    profiles::addPhaseFields(body, req);
    QCOMPARE(body.value(u"centre"_s).toObject().value(u"mode"_s).toString(),
             u"shrinking_sphere"_s);
    QVERIFY(profiles::needsCentre(u"radial_velocity"_s));
    QVERIFY(!profiles::needsCentre(u"rho"_s));
}

void TestParticleProfiles::theRadialMachNumberNeedsACentreAndASoundSpeedColumn()
{
    QVERIFY(profiles::needsCentre(u"mach_radial"_s));
    QVERIFY(!profiles::needsCentre(u"sound_speed"_s));

    // A phase diagram with mach_radial on an axis carries the centre, as radial_velocity does.
    profiles::PhaseRequest req;
    req.datasetId = u"d1"_s;
    req.x = { u"rho"_s, true, 64 };
    req.y = { u"mach_radial"_s, false, 64 };
    profiles::CentreChoice point;
    point.mode = profiles::CentreMode::Point;
    point.point = { 1.0, 2.0, 3.0 };
    req.centre = point;
    QJsonObject body;
    profiles::addPhaseFields(body, req);
    const QJsonObject centre = body.value(u"centre"_s).toObject();
    QCOMPARE(centre.value(u"mode"_s).toString(), u"point"_s);
    QCOMPARE(centre.value(u"point"_s).toArray().at(1).toDouble(), 2.0);
    QCOMPARE(body.value(u"y"_s).toObject().value(u"field"_s).toString(), u"mach_radial"_s);

    // In a profile it is a column; the centre is always sent.
    profiles::ProfileRequest profile;
    profile.datasetId = u"d1"_s;
    profile.centre = point;
    profile.columns = { u"mach_radial"_s };
    QJsonObject profileBody;
    profiles::addProfileFields(profileBody, profile);
    QCOMPARE(profileBody.value(u"columns"_s).toArray().at(0).toString(), u"mach_radial"_s);
    QCOMPARE(profileBody.value(u"centre"_s).toObject().value(u"mode"_s).toString(), u"point"_s);

    // The pickers offer it only when the table has sound_speed.
    const QStringList gas{ u"rho"_s, u"temperature"_s, u"sound_speed"_s };
    QCOMPARE(profiles::derivedProfileColumns(gas),
             (QStringList{ u"radial_velocity"_s, u"mach_radial"_s }));
    QCOMPARE(profiles::derivedProfileColumns({ u"rho"_s, u"temperature"_s }),
             QStringList{ u"radial_velocity"_s });
    QCOMPARE(profiles::phaseAxisFields(gas),
             (QStringList{ u"rho"_s, u"temperature"_s, u"sound_speed"_s, u"radius"_s,
                           u"radial_velocity"_s, u"mach_radial"_s }));
    QCOMPARE(profiles::derivedLabel(u"mach_radial"_s), u"Radial Mach number v_r / c_s"_s);
    QCOMPARE(profiles::derivedLabel(u"rho"_s), u"rho"_s);
    // Dimensionless: no empty bracket on the axis; a unit still shows.
    QCOMPARE(profiles::axisTitle(u"M"_s, u"dimensionless"_s), u"M"_s);
    QCOMPARE(profiles::axisTitle(u"c_s"_s, u"km/s"_s), u"c_s [km/s]"_s);
}

void TestParticleProfiles::aProfileAnswerIsParsedWithEmptyShellsAsNaN()
{
    const profiles::ProfileResult r = profiles::parseProfile(profileAnswer());
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.rMid.size(), 2);
    QCOMPARE(r.complete, (QVector<bool>{ true, false }));
    QVERIFY(std::isnan(r.rMean[1]));
    QCOMPARE(r.selectedRows, 157);
    QCOMPARE(r.insideRMinCount, 7);
    QCOMPARE(r.outsideRMaxCount, 30);
    QCOMPARE(r.completeRadius, 50.0);
    QCOMPARE(r.columns.size(), 1);
    QCOMPARE(r.columns[0].name, u"temperature"_s);
    QCOMPARE(r.columns[0].median[0], 9.5e3);
    QVERIFY(std::isnan(r.columns[0].p84[1]));
    QVERIFY(r.velocity.present);
    QCOMPARE(r.velocity.centreVelocity[2], 3.0);
    QCOMPARE(r.velocity.beta[0], 0.27);
    QCOMPARE(r.velocity.axis[2], 0.8);
    QCOMPARE(profiles::vectorText(r.velocity.axis), u"(0, 0.6, 0.8)"_s);
    QCOMPARE(r.centre[1], 20.0);
    QCOMPARE(r.centreMode, u"shrinking_sphere"_s);
    QCOMPARE(profiles::unitOf(r.units, u"radius"_s), u"kpc/h"_s);
    QCOMPARE(profiles::unitOf(r.units, u"temperature"_s), u"K"_s);
    QCOMPARE(profiles::axisTitle(u"r"_s, u"kpc/h"_s), u"r [kpc/h]"_s);
    QCOMPARE(profiles::axisTitle(u"r"_s, QString()), u"r"_s);
}

void TestParticleProfiles::aProfileWithShellsOfDifferentLengthsIsRefused()
{
    QJsonObject answer = profileAnswer();
    QJsonObject profile = answer.value(u"profile"_s).toObject();
    profile.insert(u"density"_s, QJsonArray{ 1.0 });
    answer.insert(u"profile"_s, profile);
    const profiles::ProfileResult r = profiles::parseProfile(answer);
    QVERIFY(!r.valid);
    QVERIFY(!r.error.isEmpty());
    // The backend's own refusal comes through as it is.
    const profiles::ProfileResult refused = profiles::parseProfile(QJsonObject{
            { u"valid"_s, false }, { u"error"_s, u"Fewer than 100 particles are selected."_s } });
    QVERIFY(!refused.valid);
    QCOMPARE(refused.error, u"Fewer than 100 particles are selected."_s);
}

void TestParticleProfiles::aPhaseAnswerIsParsedAndItsTotalsClose()
{
    const profiles::PhaseResult r = profiles::parsePhase(phaseAnswer());
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.counts.size(), 2);
    QCOMPARE(r.counts[1][2], 6.0);
    QCOMPARE(r.weights[0][1], 1.0);
    QCOMPARE(profiles::closureGap(r), 0);
    const QString text = profiles::closureText(r, true);
    QVERIFY(text.contains(u"25 selected rows"_s));
    QVERIFY(text.contains(u"16 binned"_s));
    QVERIFY(text.contains(u"5 outside"_s));
    QVERIFY(text.contains(u"4 dropped"_s));
    QVERIFY(text.contains(u"[1e10 Msun/h]"_s));
    QVERIFY(!profiles::closureText(r, false).contains(u"Weight"_s));

    QJsonObject open = phaseAnswer();
    QJsonObject diagram = open.value(u"diagram"_s).toObject();
    diagram.insert(u"dropped_rows"_s, 1);
    diagram.insert(u"invalid_weight_rows"_s, 3);
    open.insert(u"diagram"_s, diagram);
    const profiles::PhaseResult invalid = profiles::parsePhase(open);
    QCOMPARE(profiles::closureGap(invalid), 0);   // 16 + 5 + 1 + 3 invalid weights = 25
    QVERIFY(profiles::closureText(invalid, true).contains(u"3 rows have an invalid weight"_s));
    diagram.insert(u"invalid_weight_rows"_s, 0);
    open.insert(u"diagram"_s, diagram);
    QCOMPARE(profiles::closureGap(profiles::parsePhase(open)), 3);

    QJsonObject broken = phaseAnswer();
    diagram = broken.value(u"diagram"_s).toObject();
    diagram.insert(u"counts"_s, QJsonArray{ QJsonArray{ 1, 2 } });
    broken.insert(u"diagram"_s, diagram);
    QVERIFY(!profiles::parsePhase(broken).valid);
}

void TestParticleProfiles::theCsvFilesCarryTheirProvenance()
{
    const QStringList profile = profiles::profileCsv(profiles::parseProfile(profileAnswer()))
                                        .split(u'\n', Qt::SkipEmptyParts);
    QVERIFY(profile.first().startsWith(u"# "_s));
    QVERIFY(profile.join(u'\n').contains(u"# dataset,snap_099.hdf5"_s));
    QVERIFY(profile.join(u'\n').contains(u"# units,"_s));
    const auto header = std::find_if(profile.begin(), profile.end(),
                                     [](const QString &l) { return l.startsWith(u"r_lo,"_s); });
    QVERIFY(header != profile.end());
    QVERIFY(header->contains(u"temperature_median"_s));
    QVERIFY(header->contains(u"beta"_s));
    QVERIFY(profile.join(u'\n').contains(u"# velocity_axis,(0; 0.6; 0.8)"_s));
    QVERIFY(profile.join(u'\n').contains(u"peculiar"_s));
    QCOMPARE(profile.end() - header - 1, 2);   // one row per shell
    QCOMPARE(header->count(u','), (header + 1)->count(u','));

    const QStringList phase =
            profiles::phaseCsv(profiles::parsePhase(phaseAnswer()), true).split(u'\n', Qt::SkipEmptyParts);
    QVERIFY(phase.join(u'\n').contains(u"# closure,"_s));
    const auto phaseHeader = std::find_if(phase.begin(), phase.end(), [](const QString &l) {
        return l.startsWith(u"x_lo,"_s);
    });
    QVERIFY(phaseHeader != phase.end());
    QCOMPARE(phase.end() - phaseHeader - 1, 6);   // 2 × 3 cells
}

void TestParticleProfiles::theProfileRunsAsATask()
{
    int polls = 0;
    MockBackend backend([&polls](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/catalogue_profile")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, ++polls < 2 ? taskStatus(u"running"_s, 0.4)
                                      : taskStatus(u"completed"_s, 1.0, profileAnswer()) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    profiles::ProfileRequest req;
    req.datasetId = u"d1"_s;
    req.columns = { u"temperature"_s };
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const profiles::ProfileResult r = follow<profiles::ProfileResult>([url, req, &control]() {
        return BackendClient(url).catalogueProfileFollowingTask(req, oneFilter(), &control);
    });
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.selectedRows, 157);
    const QJsonObject body = backend.bodyOf("/v1/tasks/catalogue_profile");
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(body.value(u"filters"_s).toArray().size(), 1);
    QCOMPARE(body.value(u"filters"_s).toArray().at(0).toObject().value(u"field"_s).toString(),
             u"x"_s);
    QCOMPARE(body.value(u"centre"_s).toObject().value(u"mode"_s).toString(),
             u"shrinking_sphere"_s);
    QVERIFY(!body.contains(u"limit"_s));
    QCOMPARE(backend.count("DELETE", "/v1/tasks/t1"), 0);
}

void TestParticleProfiles::thePhaseDiagramRunsAsATaskAndCancels()
{
    {
        MockBackend backend([](const Request &r) -> Reply {
            if (r.method == "POST" && r.path == "/v1/tasks/catalogue_phase_diagram")
                return { 200, kCreated };
            return { 200, taskStatus(u"completed"_s, 1.0, phaseAnswer()) };
        });
        profiles::PhaseRequest req;
        req.datasetId = u"d1"_s;
        req.x = { u"rho"_s, true, 2 };
        req.y = { u"temperature"_s, false, 3 };
        visivo::BackendTaskControl control;
        const QString url = backend.url();
        const profiles::PhaseResult r = follow<profiles::PhaseResult>([url, req, &control]() {
            return BackendClient(url).cataloguePhaseDiagramFollowingTask(req, {}, &control);
        });
        QVERIFY2(r.valid, qPrintable(r.error));
        QCOMPARE(r.binnedRows, 16);
        QCOMPARE(backend.bodyOf("/v1/tasks/catalogue_phase_diagram")
                         .value(u"x"_s).toObject().value(u"field"_s).toString(),
                 u"rho"_s);
    }
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "POST")
            return { 200, kCreated };
        if (r.method == "DELETE")
            return { 200, QJsonObject{ { u"valid"_s, true }, { u"cancelled"_s, true } } };
        return { 200, taskStatus(u"running"_s, 0.2) };
    });
    profiles::PhaseRequest req;
    req.datasetId = u"d1"_s;
    req.x = { u"rho"_s };
    req.y = { u"temperature"_s };
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const profiles::PhaseResult r = follow<profiles::PhaseResult>(
            [url, req, &control]() {
                return BackendClient(url).cataloguePhaseDiagramFollowingTask(req, {}, &control);
            },
            [&]() {
                if (backend.count("GET", "/v1/tasks/t1") >= 1)
                    control.requestAbort();
            });
    QVERIFY(r.cancelled);
    QVERIFY(!r.valid);
    QCOMPARE(backend.count("DELETE", "/v1/tasks/t1"), 1);
}

void TestParticleProfiles::anOlderBackendIsToldToUpdate()
{
    MockBackend backend([](const Request &) -> Reply {
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    profiles::ProfileRequest req;
    req.datasetId = u"d1"_s;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const profiles::ProfileResult r = follow<profiles::ProfileResult>([url, req, &control]() {
        return BackendClient(url).catalogueProfileFollowingTask(req, {}, &control);
    });
    QVERIFY(!r.valid);
    QVERIFY(!r.cancelled);
    QVERIFY2(r.error.contains(u"update"_s), qPrintable(r.error));
    QCOMPARE(backend.count("POST", "/v1/catalogue/profile"), 0);
}

void TestParticleProfiles::theGeometryGoesInTheBodyWithItsSlab()
{
    profiles::ProfileRequest req;
    QJsonObject spherical;
    profiles::addProfileFields(spherical, req);
    QVERIFY(!spherical.contains(u"geometry"_s));   // the backend's default
    QVERIFY(!spherical.contains(u"z_min"_s));

    req.geometry = profiles::Geometry::Cylindrical;
    req.rMin = 0.1;
    req.zMin = -2.0;
    req.zMax = 3.0;
    QJsonObject cylinder;
    profiles::addProfileFields(cylinder, req);
    QCOMPARE(cylinder.value(u"geometry"_s).toString(), u"cylindrical"_s);
    QCOMPARE(cylinder.value(u"r_min"_s).toDouble(), 0.1);
    QCOMPARE(cylinder.value(u"z_min"_s).toDouble(), -2.0);
    QCOMPARE(cylinder.value(u"z_max"_s).toDouble(), 3.0);

    // Axial: no inner radius (the backend refuses one); one bound alone is
    // no slab.
    req.geometry = profiles::Geometry::Axial;
    req.zMax = kNaNForTests();
    QJsonObject axial;
    profiles::addProfileFields(axial, req);
    QCOMPARE(axial.value(u"geometry"_s).toString(), u"axial"_s);
    QVERIFY(!axial.contains(u"r_min"_s));
    QVERIFY(!axial.contains(u"z_min"_s));
    QVERIFY(!axial.contains(u"z_max"_s));
}

void TestParticleProfiles::cylindricalAndAxialAnswersAreParsed()
{
    const QJsonObject axis{ { u"vector"_s, QJsonArray{ 0.0, 0.0, 1.0 } },
                            { u"from"_s, u"given"_s },
                            { u"through"_s, QJsonArray{ 1.0, 2.0, 3.0 } } };
    QJsonObject cylinder{
        { u"geometry"_s, u"cylindrical"_s },
        { u"r_lo"_s, QJsonArray{ 1.0, 2.0 } }, { u"r_hi"_s, QJsonArray{ 2.0, 4.0 } },
        { u"r_mid"_s, QJsonArray{ 1.4, 2.8 } }, { u"r_mean"_s, QJsonArray{ 1.5, QJsonValue() } },
        { u"complete"_s, QJsonArray{ true, true } }, { u"count"_s, QJsonArray{ 10, 0 } },
        { u"mass"_s, QJsonArray{ 5.0, 0.0 } }, { u"surface_density"_s, QJsonArray{ 0.5, 0.0 } },
        { u"density"_s, QJsonValue() },   // no slab: no volume density
        { u"enclosed_mass"_s, QJsonArray{ 6.0, 6.0 } },
        { u"r_min"_s, 1.0 }, { u"r_max"_s, 4.0 }, { u"selected_rows"_s, 20 },
        { u"inside_r_min"_s, QJsonObject{ { u"count"_s, 2 } } },
        { u"outside_r_max"_s, QJsonObject{ { u"count"_s, 8 } } },
        { u"z_range"_s, QJsonValue() },
        { u"outside_z_range"_s, QJsonObject{ { u"count"_s, 0 } } },
        { u"axis"_s, axis }, { u"columns"_s, QJsonObject() },
        { u"velocity"_s, QJsonObject{ { u"sigma_R"_s, QJsonArray{ 3.0, QJsonValue() } },
                                     { u"sigma_z"_s, QJsonArray{ 1.0, QJsonValue() } },
                                     { u"mean_vertical"_s, QJsonArray{ 0.1, QJsonValue() } } } } };
    profiles::ProfileResult c = profiles::parseProfile(
            QJsonObject{ { u"valid"_s, true }, { u"profile"_s, cylinder } });
    QVERIFY2(c.valid, qPrintable(c.error));
    QVERIFY(c.geometry == profiles::Geometry::Cylindrical);
    QVERIFY(c.density.isEmpty());
    QCOMPARE(c.surfaceDensity[0], 0.5);
    QVERIFY(std::isnan(c.zMin));
    QCOMPARE(c.axisVector[2], 1.0);
    QCOMPARE(c.axisFrom, u"given"_s);
    QVERIFY(c.velocity.cylindricalComponents);
    QCOMPARE(c.velocity.sigmaCylindricalR[0], 3.0);
    QVERIFY(std::isnan(c.velocity.sigmaZ[1]));
    const QString csv = profiles::profileCsv(c);
    QVERIFY(csv.contains(u"# geometry,cylindrical"_s));
    QVERIFY(csv.contains(u",surface_density,"_s));
    QVERIFY(csv.contains(u"sigma_R"_s));
    QVERIFY(!csv.contains(u"beta"_s));
    // A cylinder must carry its surface density.
    cylinder.remove(u"surface_density"_s);
    QVERIFY(!profiles::parseProfile(QJsonObject{ { u"valid"_s, true }, { u"profile"_s, cylinder } })
                     .valid);

    const QJsonObject slabs{
        { u"geometry"_s, u"axial"_s },
        { u"z_lo"_s, QJsonArray{ -1.0, 0.0 } }, { u"z_hi"_s, QJsonArray{ 0.0, 1.0 } },
        { u"z_mid"_s, QJsonArray{ -0.5, 0.5 } }, { u"z_mean"_s, QJsonArray{ -0.4, 0.6 } },
        { u"complete"_s, QJsonArray{ true, false } }, { u"count"_s, QJsonArray{ 3, 4 } },
        { u"mass"_s, QJsonArray{ 3.0, 4.0 } }, { u"linear_density"_s, QJsonArray{ 3.0, 4.0 } },
        { u"density"_s, QJsonArray{ 0.3, 0.4 } }, { u"enclosed_mass"_s, QJsonArray{ 4.0, 8.0 } },
        { u"z_min"_s, -1.0 }, { u"z_max"_s, 1.0 }, { u"r_limit"_s, 2.0 },
        { u"selected_rows"_s, 12 },
        { u"below_z_min"_s, QJsonObject{ { u"count"_s, 1 } } },
        { u"above_z_max"_s, QJsonObject{ { u"count"_s, 2 } } },
        { u"outside_r_limit"_s, QJsonObject{ { u"count"_s, 2 } } },
        { u"axis"_s, axis }, { u"columns"_s, QJsonObject() } };
    const profiles::ProfileResult a = profiles::parseProfile(QJsonObject{
            { u"valid"_s, true }, { u"profile"_s, slabs },
            { u"units"_s, QJsonObject{ { u"radius"_s, u"kpc"_s }, { u"height"_s, u"kpc"_s } } } });
    QVERIFY2(a.valid, qPrintable(a.error));
    QVERIFY(a.geometry == profiles::Geometry::Axial);
    QCOMPARE(a.rMid, (QVector<double>{ -0.5, 0.5 }));
    QCOMPARE(a.rMin, -1.0);
    QCOMPARE(a.rLimit, 2.0);
    QCOMPARE(a.insideRMinCount, 1);
    QCOMPARE(a.outsideRMaxCount, 2);
    QCOMPARE(a.outsideRegionCount, 2);
    QCOMPARE(a.linearDensity[1], 4.0);
    QCOMPARE(profiles::binUnit(a), u"kpc"_s);
    const QString axialCsv = profiles::profileCsv(a);
    QVERIFY(axialCsv.contains(u"z_lo,z_hi,z_mid,z_mean"_s));
    QVERIFY(axialCsv.contains(u"# r_limit,2"_s));
}

namespace {

QJsonObject totalsAnswer()
{
    const QJsonObject mass{ { u"value"_s, 2.0e10 }, { u"unit"_s, u"Msun"_s },
                            { u"stored"_s, QJsonObject{ { u"value"_s, 2.0 },
                                                       { u"unit"_s, u"1e10 Msun/h"_s } } },
                            { u"reason"_s, QJsonValue() } };
    const QJsonObject com{ { u"value"_s, QJsonArray{ 1.0, -2.0, 3.0 } }, { u"unit"_s, u"km/s"_s },
                           { u"stored"_s, QJsonObject{ { u"value"_s, QJsonArray{ 1.0, -2.0, 3.0 } },
                                                      { u"unit"_s, u"km/s"_s } } },
                           { u"reason"_s, QJsonValue() } };
    const QJsonObject thermal{ { u"value"_s, QJsonValue() }, { u"unit"_s, u"erg"_s },
                               { u"stored"_s, QJsonValue() },
                               { u"reason"_s, u"The table has no internal energy u, as for dark "
                                              u"matter."_s } };
    return QJsonObject{
        { u"valid"_s, true }, { u"error"_s, QString() },
        { u"totals"_s,
          QJsonObject{ { u"count"_s, 100 },
                       { u"rows"_s, QJsonObject{ { u"selected"_s, 100 }, { u"with_mass"_s, 100 },
                                                 { u"with_velocity"_s, 90 },
                                                 { u"with_energy"_s, 0 } } },
                       { u"mass_with_velocity"_s, 1.8 },
                       { u"quantities"_s,
                         QJsonObject{ { u"thermal_energy"_s, thermal }, { u"mass"_s, mass },
                                      { u"centre_of_mass_velocity"_s, com } } } } },
        { u"provenance"_s, QJsonObject{ { u"dataset_id"_s, u"d1"_s } } } };
}

}   // namespace

void TestParticleProfiles::theTotalsRunAsATaskWithReasonsForMissingValues()
{
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/catalogue_totals")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, totalsAnswer()) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const profiles::TotalsResult r = follow<profiles::TotalsResult>([url, &control]() {
        return BackendClient(url).catalogueTotalsFollowingTask(u"d1"_s, oneFilter(), &control);
    });
    QVERIFY2(r.valid, qPrintable(r.error));
    const QJsonObject body = backend.bodyOf("/v1/tasks/catalogue_totals");
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(body.value(u"filters"_s).toArray().size(), 1);
    QVERIFY(!body.contains(u"limit"_s));
    QCOMPARE(r.withVelocity, 90);
    QCOMPARE(r.massWithVelocity, 1.8);
    // Listed in the dialog's order, whatever order the JSON keeps.
    QCOMPARE(r.quantities.size(), 3);
    QCOMPARE(r.quantities[0].name, u"mass"_s);
    QCOMPARE(r.quantities[1].name, u"centre_of_mass_velocity"_s);
    QCOMPARE(r.quantities[2].name, u"thermal_energy"_s);
    QCOMPARE(r.quantities[0].value, (QVector<double>{ 2.0e10 }));
    QCOMPARE(profiles::componentsText(r.quantities[1].value), u"(1, -2, 3)"_s);
    QVERIFY(r.quantities[2].value.isEmpty());
    QVERIFY(!r.quantities[2].hasStored);
    QVERIFY(r.quantities[2].reason.contains(u"internal energy"_s));
    const QString csv = profiles::totalsCsv(r);
    QVERIFY(csv.contains(u"# dataset_id,d1"_s));
    QVERIFY(csv.contains(u"mass,,20000000000,Msun,2,1e10 Msun/h,"_s));
    QVERIFY(csv.contains(u"centre_of_mass_velocity,1,-2,km/s,-2,km/s,"_s));
    QVERIFY(csv.contains(u"thermal_energy,,,erg,,,The table has no internal energy u; as for "
                         u"dark matter."_s));
}

// ── Phase diagram of all the gas (#594) ──────────────────────────────────────

namespace {

QJsonObject gasComponent(bool overdensity, bool temperature = true, int type = 0,
                         const QString &kind = u"particles"_s)
{
    QJsonObject derived{ { u"n_h"_s, u"n_H = X_H rho / m_p"_s },
                         { u"sound_speed"_s, u"c_s"_s } };
    if (temperature)
        derived.insert(u"temperature"_s, u"from U and NE"_s);
    if (overdensity)
        derived.insert(u"overdensity"_s, u"rho / <rho_b>"_s);
    return QJsonObject{ { u"type"_s, type },
                        { u"name"_s, u"gas"_s },
                        { u"catalogue_kind"_s, kind },
                        { u"columns"_s, QJsonArray{ u"x"_s, u"mass"_s, u"rho"_s, u"n_h"_s } },
                        { u"derived"_s, derived } };
}

}   // namespace

void TestParticleProfiles::theGasPresetRequestIsTheOneThePhaseRouteDocuments()
{
    QJsonObject body;
    profiles::addPhaseFields(body, profiles::gasPhaseRequest(u"d9"_s, false));
    const QJsonObject x = body.value(u"x"_s).toObject();
    const QJsonObject y = body.value(u"y"_s).toObject();
    QCOMPARE(x.value(u"field"_s).toString(), u"n_h"_s);
    QCOMPARE(x.value(u"scale"_s).toString(), u"log"_s);
    QCOMPARE(y.value(u"field"_s).toString(), u"temperature"_s);
    QCOMPARE(y.value(u"scale"_s).toString(), u"log"_s);
    QCOMPARE(body.value(u"weight_field"_s).toString(), u"mass"_s);
    QCOMPARE(body.value(u"contour_fractions"_s).toArray(), (QJsonArray{ 0.5, 0.9, 0.99 }));
    // No export unless asked, and then both files under the name given.
    QVERIFY(!body.contains(u"export_formats"_s));
    QVERIFY(!body.contains(u"centre"_s));

    profiles::PhaseRequest req = profiles::gasPhaseRequest(u"d9"_s, true);
    QCOMPARE(req.x.field, u"overdensity"_s);
    req.exportFormats = { u"fits"_s, u"csv"_s };
    req.exportBasename = u" snap_010_phase "_s;
    req.contourFractions.clear();
    body = {};
    profiles::addPhaseFields(body, req);
    QCOMPARE(body.value(u"x"_s).toObject().value(u"field"_s).toString(), u"overdensity"_s);
    QCOMPARE(body.value(u"export_formats"_s).toArray(), (QJsonArray{ u"fits"_s, u"csv"_s }));
    QCOMPARE(body.value(u"export_basename"_s).toString(), u"snap_010_phase"_s);
    QVERIFY(body.contains(u"contour_fractions"_s));
    QVERIFY(body.value(u"contour_fractions"_s).toArray().isEmpty());   // none, not the default
}

void TestParticleProfiles::aSaveAsksAgainForOnlyTheFileItNeeds()
{
    // The gas preset asks for no export by default: nothing piles up in the
    // Workspace Exports until a Save needs a file.
    const profiles::PhaseRequest shown = profiles::gasPhaseRequest(u"d9"_s, false);
    QJsonObject plain;
    profiles::addPhaseFields(plain, shown);
    QVERIFY(!plain.contains(u"export_formats"_s));

    // The Save FITS request is the diagram on show, with that one export.
    const profiles::PhaseRequest again = profiles::phaseRequestForExport(shown, u"fits"_s);
    QJsonObject body;
    profiles::addPhaseFields(body, again);
    QCOMPARE(body.value(u"export_formats"_s).toArray(), (QJsonArray{ u"fits"_s }));
    for (const char *key : { "x", "y", "weight_field", "contour_fractions" })
        QCOMPARE(body.value(QLatin1String(key)), plain.value(QLatin1String(key)));
    QVERIFY(shown.exportFormats.isEmpty());   // the shown request is not touched
}

void TestParticleProfiles::aDownloadNeverReplacesAFileUnlessItCompletes()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(u"keep.fits"_s);
    const auto write = [&path](const QByteArray &bytes) {
        QFile f(path);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(bytes);
    };
    const auto content = [&path]() {
        QFile f(path);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "GET" && r.path.startsWith("/v1/exports/download?filename=ok"))
            return { 200, QJsonObject{ { u"new"_s, true } } };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    const QString url = backend.url();
    struct Done
    {
        bool ok{ false };
        QString error;   // what follow() fills in when the call never returns
    };
    const auto download = [&](const QString &name, const std::atomic_bool *abort) {
        return follow<Done>([url, name, path, abort]() {
            Done done;
            done.ok = BackendClient(url).downloadExport(name, path, done.error, abort);
            return done;
        });
    };

    write("original");
    QVERIFY(!download(u"missing"_s, nullptr).ok);   // the backend refuses
    QCOMPARE(content(), QByteArray("original"));
    const std::atomic_bool cancelled{ true };
    QVERIFY(!download(u"ok"_s, &cancelled).ok);   // cancelled: not touched
    QCOMPARE(content(), QByteArray("original"));
    const Done done = download(u"ok"_s, nullptr);
    QVERIFY2(done.ok, qPrintable(done.error));
    QVERIFY(content().contains("\"new\""));
    QCOMPARE(QDir(dir.path()).entryList(QDir::Files).size(), 1);   // no temporary left over
}

void TestParticleProfiles::aPhaseAnswerCarriesContoursUnitsAndExports()
{
    QJsonObject answer = phaseAnswer();
    QJsonObject diagram = answer.value(u"diagram"_s).toObject();
    diagram.insert(u"contours"_s,
                   QJsonArray{ QJsonObject{ { u"fraction"_s, 0.5 }, { u"level"_s, 3.0 },
                                            { u"bins"_s, 1 }, { u"enclosed_weight"_s, 3.0 },
                                            { u"enclosed_fraction"_s, 0.375 } },
                               QJsonObject{ { u"fraction"_s, 0.9 }, { u"level"_s, 1.0 },
                                            { u"bins"_s, 4 }, { u"enclosed_weight"_s, 7.0 },
                                            { u"enclosed_fraction"_s, 0.875 } } });
    answer.insert(u"diagram"_s, diagram);
    QJsonObject units = answer.value(u"units"_s).toObject();
    units.insert(u"x"_s, u"cm^-3 physical"_s);
    units.insert(u"weight_physical"_s,
                 QJsonObject{ { u"factor"_s, 1e10 }, { u"unit"_s, u"Msun"_s } });
    answer.insert(u"units"_s, units);
    answer.insert(u"provenance"_s,
                  QJsonObject{ { u"conversions"_s,
                                 QJsonObject{ { u"hubble_param"_s, 0.6774 },
                                              { u"scale_factor"_s, 0.25 },
                                              { u"redshift"_s, 3.0 },
                                              { u"hydrogen_mass_fraction"_s, 0.76 },
                                              { u"omega_baryon"_s, 0.0486 } } } });
    answer.insert(u"exports"_s,
                  QJsonArray{ QJsonObject{ { u"format"_s, u"fits"_s },
                                           { u"workspace_filename"_s, u"snap_phase.fits"_s },
                                           { u"size"_s, 20160 } },
                              QJsonObject{ { u"format"_s, u"csv"_s },
                                           { u"workspace_filename"_s, u"snap_phase.csv"_s },
                                           { u"size"_s, 900 } } });
    profiles::PhaseResult r = profiles::parsePhase(answer);
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.contours.size(), 2);
    QCOMPARE(r.contours[0].fraction, 0.5);
    QCOMPARE(r.contours[1].level, 1.0);
    QCOMPARE(r.contours[1].bins, 4);
    QCOMPARE(r.weightFactor, 1e10);
    QCOMPARE(r.weightPhysicalUnit, u"Msun"_s);
    QVERIFY(r.exportOf(u"fits"_s).has_value());
    QCOMPARE(r.exportOf(u"fits"_s)->filename, u"snap_phase.fits"_s);
    QCOMPARE(r.exportOf(u"csv"_s)->size, 900);
    QVERIFY(!r.exportOf(u"pdf"_s).has_value());
    // A copy: the result's list may be replaced while a caller still holds it.
    const std::optional<profiles::PhaseExport> held = r.exportOf(u"fits"_s);
    r.exports.clear();
    QCOMPARE(held->filename, u"snap_phase.fits"_s);

    // The totals are in the unit the colour bar shows.
    const QString closure = profiles::closureText(r, true);
    QVERIFY(closure.contains(u"8e+10 binned"_s));
    QVERIFY(closure.contains(u"[Msun]"_s));

    // The figure's wording: M_sun per bin, units with their qualifier, h and a.
    QCOMPARE(profiles::colourBarTitle(r, u"mass"_s), u"log10 Σ mass per bin [M☉]"_s);
    QCOMPARE(profiles::phaseAxisTitle(u"n_h"_s, r.xUnit), u"n_H [cm⁻³, physical]"_s);
    QCOMPARE(profiles::phaseAxisTitle(u"temperature"_s, u"K"_s), u"temperature [K]"_s);
    QCOMPARE(profiles::phaseAxisTitle(u"overdensity"_s, u"dimensionless"_s), u"ρ / ⟨ρ_b⟩"_s);
    QCOMPARE(profiles::conversionNote(r.provenance),
             u"physical units, h = 0.6774, a = 0.25 (z = 3); X_H = 0.76, Ω_b = 0.0486"_s);
    QCOMPARE(profiles::contourLabel(r.contours[0], u"mass"_s), u"50 % of the mass"_s);
    QCOMPARE(profiles::contourLabel(r.contours[1], u"temperature"_s),
             u"90 % of Σ temperature"_s);

    // Without a mass weight (null) the stored values stand, and no note is made up.
    units.insert(u"weight_physical"_s, QJsonValue());
    answer.insert(u"units"_s, units);
    answer.insert(u"provenance"_s, QJsonObject{ { u"dataset"_s, u"x"_s } });
    answer.remove(u"exports"_s);
    const profiles::PhaseResult plain = profiles::parsePhase(answer);
    QCOMPARE(plain.weightFactor, 1.0);
    QVERIFY(plain.weightPhysicalUnit.isEmpty());
    QVERIFY(plain.exports.isEmpty());
    QVERIFY(profiles::conversionNote(plain.provenance).isEmpty());
    QCOMPARE(profiles::colourBarTitle(plain, u"mass"_s),
             u"log10 Σ mass per bin [1e10 M☉/h]"_s);
    QCOMPARE(profiles::colourBarTitle(plain, QString()), u"log10 particle count per bin"_s);
}

void TestParticleProfiles::theGroupsPhaseDiagramNeedsTheStoredTemperatureBlock()
{
    // The reference request: rho as stored against the stored temperature, a count, 500 bins.
    QJsonObject body;
    profiles::addPhaseFields(body, profiles::gasPhaseReferenceRequest(u"d9"_s));
    const QJsonObject x = body.value(u"x"_s).toObject();
    const QJsonObject y = body.value(u"y"_s).toObject();
    QCOMPARE(x.value(u"field"_s).toString(), u"rho"_s);
    QCOMPARE(y.value(u"field"_s).toString(), u"temperature_block"_s);
    QCOMPARE(x.value(u"scale"_s).toString(), u"log"_s);
    QCOMPARE(y.value(u"scale"_s).toString(), u"log"_s);
    QCOMPARE(x.value(u"bins"_s).toInt(), 500);
    QCOMPARE(y.value(u"bins"_s).toInt(), 500);
    QVERIFY(body.value(u"weight_field"_s).toString().isEmpty());
    QVERIFY(!body.contains(u"centre"_s));
    // Offered only when the component lists the block.
    QJsonObject component = gasComponent(true);
    QVERIFY(!profiles::gasPhasePreset(u"gadget"_s, component).storedTemperatureAvailable);
    component.insert(u"columns"_s, QJsonArray{ u"x"_s, u"mass"_s, u"rho"_s, u"n_h"_s,
                                                u"temperature_block"_s });
    QVERIFY(profiles::gasPhasePreset(u"gadget"_s, component).storedTemperatureAvailable);
    QVERIFY(profiles::gasPhasePreset(u"gadget"_s, component).derivedAvailable);

    // Gas with RHO and TEMP but no internal energy and no mass: the derived diagram has no
    // temperature, the stored-temperature one is still offered (and so is the tool).
    QJsonObject stored = gasComponent(false, false);
    stored.insert(u"columns"_s, QJsonArray{ u"x"_s, u"rho"_s, u"temperature_block"_s });
    const profiles::GasPhasePreset storedOnly = profiles::gasPhasePreset(u"gadget"_s, stored);
    QVERIFY(storedOnly.available);
    QVERIFY(storedOnly.storedTemperatureAvailable);
    QVERIFY(!storedOnly.derivedAvailable);
    QVERIFY(!storedOnly.overdensityAvailable);
    QVERIFY(storedOnly.derivedUnavailableReason.contains(u"temperature"_s));
    QVERIFY(storedOnly.unavailableReason.isEmpty());
    // The block without the density, or the density without the block: nothing is offered.
    stored.insert(u"columns"_s, QJsonArray{ u"x"_s, u"temperature_block"_s });
    QVERIFY(!profiles::gasPhasePreset(u"gadget"_s, stored).available);
    stored.insert(u"columns"_s, QJsonArray{ u"x"_s, u"rho"_s });
    QVERIFY(!profiles::gasPhasePreset(u"gadget"_s, stored).storedTemperatureAvailable);
    // Not gas: the stored block does not make a dark-matter component offer it.
    QJsonObject dark = gasComponent(true, true, 1);
    dark.insert(u"columns"_s, QJsonArray{ u"x"_s, u"rho"_s, u"temperature_block"_s });
    QVERIFY(!profiles::gasPhasePreset(u"gadget"_s, dark).available);
}

void TestParticleProfiles::aNamedObjectDefinitionLeavesTheChoicesToTheBackend()
{
    namespace op = visivo::objprops;
    op::Facts facts;
    op::Request r = op::defaultRequest(facts);
    r.catalogueDatasetId = u"sub"_s;
    r.definition = u"central_aperture"_s;
    r.minGroupMassMsun = 1.0e13;
    const QJsonObject b = op::body(r);
    QCOMPARE(b.value(u"definition"_s).toString(), u"central_aperture"_s);
    QCOMPARE(b.value(u"min_group_mass_msun"_s).toDouble(), 1.0e13);
    // A field the request states wins over the definition's: none is stated.
    for (const QString &name : { u"membership"_s, u"bh_rule"_s, u"centre"_s, u"centrals_only"_s,
                                 u"aperture"_s, u"aperture_unit"_s })
        QVERIFY2(!b.contains(name), qPrintable(name));
    // The tool's quick look needs the black holes only; the analysis script the stars too.
    QVERIFY(op::refusal(r, facts, true, false, true).isEmpty());
    QVERIFY(op::refusal(r, facts, false, false, true).contains(u"stars"_s));
    QVERIFY(op::refusal(r, facts, true, false, false).contains(u"black holes"_s));
    r.definition = u"nearest_bh"_s;
    QVERIFY(op::refusal(r, facts, false, false, true).isEmpty());
    // The group's files are SubFind subhalos, not a legacy FoF table or a group catalogue.
    op::Facts legacy;
    legacy.legacyFof = true;
    QVERIFY(op::refusal(r, legacy, true, true, true).contains(u"legacy"_s));
    op::Facts groups;
    groups.subhalo = false;
    QVERIFY(op::refusal(r, groups, true, true, true).contains(u"subhalo"_s));
    // No definition: the settings go out as before.
    r.definition.clear();
    QVERIFY(op::body(r).contains(u"membership"_s));
}

void TestParticleProfiles::theGasPresetIsOfferedForGasOnly()
{
    // Gas with every column: n_H, and the overdensity when the snapshot gives Omega_b.
    const profiles::GasPhasePreset full =
            profiles::gasPhasePreset(u"gadget"_s, gasComponent(true));
    QVERIFY(full.available);
    QVERIFY(full.overdensityAvailable);
    QVERIFY(full.overdensityReason.isEmpty());

    const profiles::GasPhasePreset noOmega =
            profiles::gasPhasePreset(u"gadget"_s, gasComponent(false));
    QVERIFY(noOmega.available);
    QVERIFY(!noOmega.overdensityAvailable);
    QVERIFY(noOmega.overdensityReason.contains(u"OmegaBaryon"_s));

    // Not gas: dark matter, a SubFind catalogue (its type 0 is FoF groups), another
    // format, a table the backend did not describe.
    const QList<profiles::GasPhasePreset> notGas{
        profiles::gasPhasePreset(u"gadget"_s, gasComponent(true, true, 1)),
        profiles::gasPhasePreset(u"gadget"_s, gasComponent(true, true, 0, u"subfind"_s)),
        profiles::gasPhasePreset(u"csv"_s, gasComponent(true)),
        profiles::gasPhasePreset(u"gadget"_s, QJsonObject{})
    };
    for (const profiles::GasPhasePreset &p : notGas) {
        QVERIFY(!p.available);
        QVERIFY(p.unavailableReason.contains(u"gas"_s));
    }
    // Gas without an internal energy has no temperature: the reason names it.
    const profiles::GasPhasePreset cold =
            profiles::gasPhasePreset(u"gadget"_s, gasComponent(true, false));
    QVERIFY(!cold.available);
    QVERIFY(cold.unavailableReason.contains(u"temperature"_s));
}

void TestParticleProfiles::aContourOutlinesTheBinsAtOrAboveItsLevel()
{
    // One bright bin in the middle: a square of four sides, closed.
    QVector<QVector<double>> w(3, QVector<double>(3, 0.0));
    w[1][1] = 5.0;
    QVector<QVector<QPointF>> paths = profiles::contourPaths(w, 5.0);
    QCOMPARE(paths.size(), 1);
    QCOMPARE(paths[0].size(), 5);
    QCOMPARE(paths[0].first(), paths[0].last());
    for (const QPointF &p : paths[0])
        QVERIFY(p.x() == 1.0 || p.x() == 2.0);
    // A bin on the level is inside (ties are taken together, as the backend does);
    // two bins touching at a corner give eight sides in all.
    w[0][0] = 5.0;
    int segments = 0;
    for (const QVector<QPointF> &p : profiles::contourPaths(w, 5.0))
        segments += int(p.size()) - 1;
    QCOMPARE(segments, 8);
    // A block of four: one outline of eight sides.
    QVector<QVector<double>> block(4, QVector<double>(4, 0.0));
    block[1][1] = block[1][2] = block[2][1] = block[2][2] = 2.0;
    paths = profiles::contourPaths(block, 1.0);
    QCOMPARE(paths.size(), 1);
    QCOMPARE(paths[0].size(), 9);
    // The level above every bin, or no level at all: nothing to draw.
    QVERIFY(profiles::contourPaths(block, 3.0).isEmpty());
    QVERIFY(profiles::contourPaths(block, kNaNForTests()).isEmpty());
    QVERIFY(profiles::contourPaths({}, 1.0).isEmpty());
}

// ── Smoothed slices and cubes (issue #599) ──────────────────────────────────

void TestParticleProfiles::aSmoothedSliceRunsAsATaskAndNamesItsFile()
{
    const QJsonObject answer{
        { u"valid"_s, true }, { u"error"_s, u""_s }, { u"kind"_s, u"slice"_s },
        { u"path"_s, u"/work/sph_slice_temperature.fits"_s },
        { u"filename"_s, u"sph_slice_temperature.fits"_s },
        { u"shape"_s, QJsonArray{ 512, 512, 1 } },
        { u"units"_s, QJsonObject{ { u"value_unit"_s, u"K"_s } } },
        { u"statistics"_s, QJsonObject{ { u"particles"_s, 1000 }, { u"kept"_s, 900 },
                                        { u"dropped"_s, 3 }, { u"unresolved"_s, 0 },
                                        { u"min"_s, 1.0e4 }, { u"max"_s, 3.0e7 } } } };
    MockBackend backend([answer](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/particle_smooth_slice")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, answer) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::smooth::Request req;
    req.field = u"temperature"_s;
    req.centre = { 1.0, 2.0, 3.0 };
    req.width = 10.0;
    req.pixels = 512;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const visivo::smooth::Result r = follow<visivo::smooth::Result>([url, req, &control]() {
        return BackendClient(url).particleSmoothFollowingTask(req, u"d1"_s, oneFilter(), &control);
    });
    QVERIFY2(r.valid, qPrintable(r.error));
    QCOMPARE(r.path, u"/work/sph_slice_temperature.fits"_s);
    QCOMPARE(r.valueUnit, u"K"_s);
    QCOMPARE(r.kept, qint64(900));
    QCOMPARE(r.dropped, qint64(3));
    const QJsonObject body = backend.bodyOf("/v1/tasks/particle_smooth_slice");
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(body.value(u"field"_s).toString(), u"temperature"_s);
    QCOMPARE(body.value(u"filters"_s).toArray().size(), 1);
    QVERIFY(!body.contains(u"limit"_s));
    QCOMPARE(body.value(u"plane"_s).toObject().value(u"axis"_s).toString(), u"z"_s);
    QCOMPARE(body.value(u"pixels"_s).toInt(), 512);
}

void TestParticleProfiles::aSmoothedCubeIsPlannedAndAnOlderBackendIsToldToUpdate()
{
    const QJsonObject plan{
        { u"valid"_s, true }, { u"error"_s, u""_s },
        { u"plan"_s, QJsonObject{ { u"shape"_s, QJsonArray{ 64, 64, 64 } },
                                  { u"voxels"_s, 262144 }, { u"bytes_estimate"_s, 1048576 },
                                  { u"passes"_s, 2 }, { u"fits"_s, true } } } };
    MockBackend backend([plan](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/particle_smooth/cube/plan")
            return { 200, plan };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::smooth::Request req;
    req.kind = visivo::smooth::Kind::Cube;
    req.field = u"rho"_s;
    const QString url = backend.url();
    const visivo::smooth::Plan planned = follow<visivo::smooth::Plan>([url, req]() {
        return BackendClient(url).particleSmoothPlan(req, u"d1"_s, {});
    });
    QVERIFY2(planned.valid, qPrintable(planned.error));
    QCOMPARE(planned.shape, (QVector<int>{ 64, 64, 64 }));
    QCOMPARE(planned.passes, 2);
    QCOMPARE(backend.count("POST", "/v1/particle_smooth/cube/plan"), 1);

    // A slice's plan route is not there: the backend is older than the feature.
    req.kind = visivo::smooth::Kind::Slice;
    const visivo::smooth::Plan missing = follow<visivo::smooth::Plan>([url, req]() {
        return BackendClient(url).particleSmoothPlan(req, u"d1"_s, {});
    });
    QVERIFY(!missing.valid);
    QVERIFY2(missing.error.contains(u"update"_s), qPrintable(missing.error));

    visivo::BackendTaskControl control;
    const visivo::smooth::Result run = follow<visivo::smooth::Result>([url, req, &control]() {
        return BackendClient(url).particleSmoothFollowingTask(req, u"d1"_s, {}, &control);
    });
    QVERIFY(!run.valid);
    QVERIFY2(run.error.contains(u"update"_s), qPrintable(run.error));
}

// ── A simulation that is still running (issue #601) ─────────────────────────

void TestParticleProfiles::aSeriesPollAsksForTheStateOfTheNewestOutputs()
{
    const QJsonArray paths{ u"/run/snap_009.0.hdf5::gadget-type=0"_s,
                            u"/run/snap_010.0.hdf5::gadget-type=0"_s,
                            u"/run/snap_011.0.hdf5::gadget-type=0"_s };
    const QJsonObject beingWritten{ { u"state"_s, u"being_written"_s },
                                    { u"reason"_s, u"12 of 16 files written"_s },
                                    { u"files"_s, 12 }, { u"files_expected"_s, 16 },
                                    { u"age_s"_s, 3.0 } };
    const QJsonObject whole{ { u"state"_s, u"complete"_s }, { u"files"_s, 16 },
                             { u"files_expected"_s, 16 }, { u"age_s"_s, 600.0 } };
    const QJsonObject answer{
        { u"valid"_s, true }, { u"paths"_s, paths }, { u"numbers"_s, QJsonArray{ 9, 10, 11 } },
        { u"available"_s, QJsonArray{ true, true, true } }, { u"index"_s, 0 }, { u"count"_s, 3 },
        { u"states"_s, QJsonArray{ whole, whole, beingWritten } },
        { u"newest_complete"_s, 1 }, { u"polled"_s, 1.7e9 } };
    MockBackend backend([answer](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/points/series")
            return { 200, answer };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    const QString url = backend.url();
    const BackendPointSeriesResult polled = follow<BackendPointSeriesResult>(
            [url]() { return BackendClient(url).requestPointSeries(u"d1"_s, true, 8); });
    QVERIFY2(polled.valid, qPrintable(polled.error));
    const QJsonObject body = backend.bodyOf("/v1/points/series");
    QVERIFY(body.value(u"state"_s).toBool());
    QCOMPARE(body.value(u"state_tail"_s).toInt(), 8);
    QCOMPARE(polled.states.size(), 3);
    QCOMPARE(polled.states.at(2).condition, visivo::snapshot::Condition::BeingWritten);
    QCOMPARE(polled.states.at(2).files, 12);
    QCOMPARE(polled.newestComplete, 1);
    // The open one is the oldest: the offer is the newest whole one, not the one being written.
    QCOMPARE(visivo::snapshot::newestOffer(polled.newestComplete, polled.index, polled.available,
                                           polled.states),
             1);
    QCOMPARE(visivo::snapshot::effectiveAvailability(polled.available, polled.states, 3),
             (QVector<bool>{ true, true, false }));

    // Without the state, the request is the one older clients send.
    const BackendPointSeriesResult plain = follow<BackendPointSeriesResult>(
            [url]() { return BackendClient(url).requestPointSeries(u"d1"_s); });
    QVERIFY(plain.valid);
    QCOMPARE(backend.requests.last().body.value(u"state"_s).toBool(), false);
    QVERIFY(!backend.requests.last().body.contains(u"state_tail"_s));
}

void TestParticleProfiles::aSnapshotBeingWrittenIsAnsweredAsASentenceNotAsJson()
{
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/catalogue/open")
            return { 409,
                     QJsonObject{ { u"error"_s,
                                    u"The snapshot is being written (12 of 16 files written; "
                                    u"missing snap_012.12.hdf5); open it again when the run has "
                                    u"finished writing it."_s },
                                  { u"error_code"_s, u"snapshot_being_written"_s },
                                  { u"state"_s, u"being_written"_s } } };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    const QString url = backend.url();
    const BackendCatalogueInfo opened = follow<BackendCatalogueInfo>([url]() {
        return BackendClient(url).openCatalogue(u"/run/snap_012.0.hdf5"_s, u"gadget"_s);
    });
    QVERIFY(!opened.valid);
    QVERIFY2(opened.error.startsWith(u"The snapshot is still being written (12 of 16 files "_s),
             qPrintable(opened.error));
    QVERIFY(opened.error.contains(u"try again when the run has finished writing it"_s));
    QVERIFY(!opened.error.contains(u"error_code"_s));
    QVERIFY(visivo::snapshot::isBeingWrittenMessage(opened.error));
}

void TestParticleProfiles::aRerunKeepsTheRequestOnAnotherDataset()
{
    profiles::ProfileRequest profile;
    profile.datasetId = u"snap_010"_s;
    profile.bins = 48;
    profile.rMin = 2.0;
    profile.rMax = 300.0;
    profile.columns = { u"temperature"_s, u"rho"_s };
    profile.geometry = profiles::Geometry::Cylindrical;
    profile.zMin = -5.0;
    profile.zMax = 5.0;
    profile.axis = std::array<double, 3>{ 0.0, 0.0, 1.0 };
    profile.centre.mode = profiles::CentreMode::Point;
    profile.centre.point = { 1.0, 2.0, 3.0 };
    const profiles::ProfileRequest again = profiles::onDataset(profile, u"snap_011"_s);
    QCOMPARE(again.datasetId, u"snap_011"_s);
    // Everything else is as it was: the same body.
    QJsonObject before{ { u"dataset_id"_s, u"x"_s } };
    QJsonObject after = before;
    profiles::addProfileFields(before, profile);
    profiles::addProfileFields(after, again);
    QCOMPARE(after, before);
    QCOMPARE(again.bins, 48);
    QCOMPARE(again.columns, profile.columns);
    QCOMPARE(profile.datasetId, u"snap_010"_s);   // the original is untouched

    const profiles::PhaseRequest phase = profiles::gasPhaseRequest(u"snap_010"_s, false);
    const profiles::PhaseRequest phaseAgain = profiles::onDataset(phase, u"snap_011"_s);
    QCOMPARE(phaseAgain.datasetId, u"snap_011"_s);
    QCOMPARE(phaseAgain.x.field, phase.x.field);
    QCOMPARE(phaseAgain.x.bins, phase.x.bins);
    QCOMPARE(phaseAgain.weightField, phase.weightField);
    QCOMPARE(phaseAgain.y.log, phase.y.log);

    // A point is the same point; the shrinking sphere finds its own centre.
    QVERIFY(profiles::rerunRefusal(profile.centre).isEmpty());
    QVERIFY(profiles::rerunCentreNote(profile.centre).contains(u"same point"_s));
    const profiles::CentreChoice sphere;
    QVERIFY(profiles::rerunRefusal(sphere).isEmpty());
    QVERIFY(profiles::rerunCentreNote(sphere).isEmpty());
    // A phase diagram with no radial axis has no centre at all.
    QVERIFY(profiles::rerunRefusal(std::nullopt).isEmpty());
}

void TestParticleProfiles::aSubFindCentreIsNotCarriedToAnotherOutput()
{
    profiles::CentreChoice target;
    target.mode = profiles::CentreMode::Target;
    target.targetDatasetId = u"fof_subhalo_tab_010"_s;
    target.targetRow = 12;
    const QString why = profiles::rerunRefusal(target);
    QVERIFY(!why.isEmpty());
    QVERIFY(why.contains(u"SubFind"_s));
    QVERIFY(why.contains(u"shrinking sphere"_s));
}

void TestParticleProfiles::thePointFieldsFollowTheCentreChoice()
{
    profiles::CentreChoice target;
    target.mode = profiles::CentreMode::Target;
    target.targetDatasetId = u"group_tab_148.0"_s;
    target.targetRow = 3;
    // The target's position is not known yet: nothing to write, still read-only.
    auto fields = profiles::pointFieldsFor(profiles::CentreMode::Target, target);
    QVERIFY(fields.enabled && fields.readOnly && !fields.show);
    target.targetPosition = { 120.5, -300.25, 7.0 };
    QVERIFY(target.hasTargetPosition());
    fields = profiles::pointFieldsFor(profiles::CentreMode::Target, target);
    QVERIFY(fields.enabled && fields.readOnly);
    QVERIFY(fields.show);
    QCOMPARE(*fields.show, (std::array<double, 3>{ 120.5, -300.25, 7.0 }));
    // No target selected: read-only, as it was, and the fields keep their numbers.
    fields = profiles::pointFieldsFor(profiles::CentreMode::Target, std::nullopt);
    QVERIFY(fields.readOnly && !fields.show);
    // A point is typed; the shrinking sphere uses no fields; neither overwrites them.
    fields = profiles::pointFieldsFor(profiles::CentreMode::Point, target);
    QVERIFY(fields.enabled && !fields.readOnly && !fields.show);
    fields = profiles::pointFieldsFor(profiles::CentreMode::ShrinkingSphere, std::nullopt);
    QVERIFY(!fields.enabled && !fields.readOnly && !fields.show);
    // The position is for the dialog: the request still names the target by its row.
    const QJsonObject json = profiles::centreJson(target);
    QCOMPARE(json.value(u"mode"_s).toString(), u"target"_s);
    QVERIFY(!json.contains(u"point"_s));
    QCOMPARE(json.value(u"target_row"_s).toInt(), 3);
}

void TestParticleProfiles::aShrinkingSphereCanStartNearAKnownPlace()
{
    // The backend's own start (the selection's centre of mass) when nothing is given.
    profiles::CentreChoice centre;
    QCOMPARE(profiles::centreJson(centre).value(u"mode"_s).toString(), u"shrinking_sphere"_s);
    QVERIFY(!profiles::centreJson(centre).contains(u"start"_s));
    QVERIFY(!profiles::centreJson(centre).contains(u"initial_radius"_s));
    // A movie following an object starts the search where the object is expected (#395).
    centre.start = { 10.0, 20.0, 30.0 };
    centre.initialRadius = 2.5;
    const QJsonObject json = profiles::centreJson(centre);
    QCOMPARE(json.value(u"start"_s).toArray().at(1).toDouble(), 20.0);
    QCOMPARE(json.value(u"initial_radius"_s).toDouble(), 2.5);
    // A start with a missing coordinate is not sent half.
    centre.start = { 10.0, std::nan(""), 30.0 };
    QVERIFY(!profiles::centreJson(centre).contains(u"start"_s));
}

void TestParticleProfiles::aSnapshotCropRunsAsATaskAndBringsItsPlanAndFile()
{
    const QJsonObject gas{ { u"name"_s, u"gas"_s }, { u"source_rows"_s, 1000 },
                           { u"rows"_s, 100 }, { u"bytes"_s, 2097152 } };
    const QJsonObject answer{
        { u"valid"_s, true }, { u"error"_s, u""_s }, { u"error_code"_s, u""_s },
        { u"workspace_filename"_s, u"halo12_crop.hdf5"_s }, { u"bytes_written"_s, 2097152 },
        { u"plan"_s, QJsonObject{ { u"rows"_s, 100 }, { u"bytes"_s, 2097152 },
                                  { u"max_bytes"_s, 2147483648.0 }, { u"exceeds_limit"_s, false },
                                  { u"types"_s, QJsonObject{ { u"0"_s, gas } } } } } };
    MockBackend backend([answer](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/snapshot_crop")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, answer) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::crop::Request req;
    req.datasetId = u"d1"_s;
    req.object = visivo::crop::Object{ u"subhalo"_s, 12, QString(), u"subhalo 12"_s };
    req.types = { 0 };
    req.maxBytes = visivo::crop::limitBytes(2.0);
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const visivo::crop::Result r = follow<visivo::crop::Result>([url, req, &control]() {
        return BackendClient(url).snapshotCropFollowingTask(req, oneFilter(), &control);
    });
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.written());
    QCOMPARE(r.workspaceFilename, u"halo12_crop.hdf5"_s);
    QCOMPARE(r.plan.rows, qint64(100));
    QCOMPARE(r.plan.types.value(0).name, u"gas"_s);
    const QJsonObject body = backend.bodyOf("/v1/tasks/snapshot_crop");
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    // The tabular query's own paging never reaches the crop.
    QVERIFY(!body.contains(u"limit"_s));
    QVERIFY(!body.contains(u"offset"_s));
    QCOMPARE(body.value(u"filters"_s).toArray().size(), 1);
    QCOMPARE(body.value(u"object"_s).toObject().value(u"index"_s).toInt(), 12);
    QCOMPARE(body.value(u"types"_s).toArray(), (QJsonArray{ 0 }));
    QVERIFY(!body.value(u"plan_only"_s).toBool());
}

void TestParticleProfiles::aCropTooLargeKeepsItsPlanAndIsWorded()
{
    const QJsonObject answer{
        { u"valid"_s, false }, { u"error"_s, u"The copy would hold 9 GiB"_s },
        { u"error_code"_s, u"too_large"_s },
        { u"plan"_s, QJsonObject{ { u"rows"_s, 90000000 }, { u"bytes"_s, 9663676416.0 },
                                  { u"max_bytes"_s, 2147483648.0 },
                                  { u"exceeds_limit"_s, true } } } };
    MockBackend backend([answer](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/snapshot_crop")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, answer) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::crop::Request req;
    req.datasetId = u"d1"_s;
    req.planOnly = true;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const visivo::crop::Result r = follow<visivo::crop::Result>([url, req, &control]() {
        return BackendClient(url).snapshotCropFollowingTask(req, {}, &control);
    });
    QVERIFY(!r.valid);
    QVERIFY(r.tooLarge());
    QCOMPARE(r.plan.bytes, qint64(9663676416));
    QVERIFY(r.plan.exceedsLimit);
    const QString text = visivo::crop::refusalText(r);
    QVERIFY2(text.contains(u"9.00 GiB against 2.00 GiB"_s), qPrintable(text));
    QVERIFY(backend.bodyOf("/v1/tasks/snapshot_crop").value(u"plan_only"_s).toBool());
}

// ── Object profiles and star formation (#597) ────────────────────────────────

void TestParticleProfiles::aProfileCarriesItsRadiusUnitAndParsesTheRadiusAxis()
{
    profiles::ProfileRequest req;
    req.datasetId = u"d1"_s;
    QJsonObject body;
    profiles::addProfileFields(body, req);
    // The table's own unit is the backend's default: nothing is sent.
    QVERIFY(!body.contains(u"radius_unit"_s));
    QVERIFY(!body.contains(u"radius_reference"_s));

    req.radiusUnit = u"r200"_s;
    req.radiusReference = 123.5;
    req.rMin = 0.01;
    req.rMax = 1.0;
    body = {};
    profiles::addProfileFields(body, req);
    QCOMPARE(body.value(u"radius_unit"_s).toString(), u"r200"_s);
    QCOMPARE(body.value(u"radius_reference"_s).toDouble(), 123.5);
    // The range goes as typed, in that unit: the backend converts it.
    QCOMPARE(body.value(u"r_max"_s).toDouble(), 1.0);

    // The answer repeats the shells in the unit asked for.
    QJsonObject answer = profileAnswer();
    QJsonObject profile = answer.value(u"profile"_s).toObject();
    profile.insert(u"radius_axis"_s,
                   QJsonObject{ { u"unit"_s, u"kpc"_s }, { u"factor"_s, 0.5 },
                                { u"note"_s, u"physical kpc: table length x 0.5"_s },
                                { u"r_lo"_s, QJsonArray{ 0.5, 5.0 } },
                                { u"r_hi"_s, QJsonArray{ 5.0, 50.0 } },
                                { u"r_mid"_s, QJsonArray{ 1.6, 16.0 } },
                                { u"r_mean"_s, QJsonArray{ 1.5, QJsonValue() } } });
    answer.insert(u"profile"_s, profile);
    const profiles::ProfileResult r = profiles::parseProfile(answer);
    QVERIFY2(r.valid, qPrintable(r.error));
    QVERIFY(r.radiusAxis.present);
    QCOMPARE(r.radiusAxis.unit, u"kpc"_s);
    QCOMPARE(r.shownMid(), (QVector<double>{ 1.6, 16.0 }));
    QCOMPARE(profiles::binUnit(r), u"kpc"_s);
    QVERIFY(std::isnan(r.radiusAxis.mean[1]));
    // The CSV keeps the table's columns and adds the new ones at the end, named for the unit.
    const QString csv = profiles::profileCsv(r);
    QVERIFY(csv.contains(u"# radius_axis_unit,kpc"_s));
    const QStringList lines = csv.split(u'\n');
    QString header;
    for (const QString &line : lines)
        if (line.startsWith(u"r_lo,"_s))
            header = line;
    QVERIFY2(header.endsWith(u",r_lo_kpc,r_hi_kpc,r_mid_kpc,r_mean_kpc"_s), qPrintable(header));

    // An answer whose edges do not line up with the shells is not read as a unit.
    QJsonObject broken = profile;
    broken.insert(u"radius_axis"_s,
                  QJsonObject{ { u"unit"_s, u"kpc"_s }, { u"r_mid"_s, QJsonArray{ 1.0 } } });
    answer.insert(u"profile"_s, broken);
    const profiles::ProfileResult off = profiles::parseProfile(answer);
    QVERIFY(off.valid);
    QVERIFY(!off.radiusAxis.present);
    QCOMPARE(off.shownMid(), off.rMid);
}

void TestParticleProfiles::theRadiusUnitsAreGreyedWithTheirReason()
{
    const QJsonObject gadget{ { u"physical"_s,
                                QJsonObject{ { u"x"_s, QJsonObject{ { u"unit"_s, u"kpc"_s },
                                                                    { u"factor"_s, 0.7 } } } } } };
    const auto find = [](const QVector<profiles::RadiusUnitChoice> &choices, const QString &unit) {
        for (const profiles::RadiusUnitChoice &c : choices)
            if (c.unit == unit)
                return c;
        return profiles::RadiusUnitChoice{};
    };
    // A shrinking sphere or a point has no object whose radius to read.
    auto choices = profiles::radiusUnitChoices(profiles::CentreMode::Point, std::nullopt, gadget);
    QVERIFY(find(choices, u"table"_s).available());
    QVERIFY(find(choices, u"kpc"_s).available());
    QVERIFY(!find(choices, u"r200"_s).available());
    QVERIFY(find(choices, u"r200"_s).unavailableReason.contains(u"SubFind target"_s));

    // A target without a selection yet.
    choices = profiles::radiusUnitChoices(profiles::CentreMode::Target, std::nullopt, gadget);
    QVERIFY(!find(choices, u"r500"_s).available());

    // A target whose catalogue has the column: HDF5 SubFind has both radii.
    profiles::CentreChoice target;
    target.mode = profiles::CentreMode::Target;
    target.targetDatasetId = u"sub1"_s;
    target.targetRow = 3;
    target.targetColumns = { u"x"_s, u"group_r_crit200"_s, u"r500"_s };
    choices = profiles::radiusUnitChoices(profiles::CentreMode::Target, target, gadget);
    QVERIFY(find(choices, u"r200"_s).available());
    QVERIFY(find(choices, u"r500"_s).available());

    // The legacy group_tab has neither: greyed with the reason, and kpc stays.
    target.targetColumns = { u"x"_s, u"rvir"_s };
    choices = profiles::radiusUnitChoices(profiles::CentreMode::Target, target, gadget);
    QVERIFY(!find(choices, u"r200"_s).available());
    QVERIFY(find(choices, u"r200"_s).unavailableReason.contains(u"group_r_crit200"_s));
    QVERIFY(find(choices, u"kpc"_s).available());

    // A table that does not declare kpc.
    const QJsonObject plain{ { u"physical"_s, QJsonObject{} } };
    choices = profiles::radiusUnitChoices(profiles::CentreMode::Point, std::nullopt, plain);
    QVERIFY(!find(choices, u"kpc"_s).available());
    // Not known (no component yet): left to the backend to refuse.
    choices = profiles::radiusUnitChoices(profiles::CentreMode::Point, std::nullopt, {});
    QVERIFY(find(choices, u"kpc"_s).available());
}

namespace {

QJsonObject starFormationAnswer()
{
    return QJsonObject{
        { u"valid"_s, true }, { u"error"_s, QString() },
        { u"centre"_s, QJsonObject{ { u"mode"_s, u"target"_s },
                                    { u"centre"_s, QJsonArray{ 1.0, 2.0, 3.0 } } } },
        { u"aperture"_s, QJsonObject{ { u"radius"_s, 30.0 }, { u"unit"_s, u"kpc"_s },
                                      { u"radius_table"_s, 40.0 }, { u"radius_kpc"_s, 30.0 } } },
        { u"sfr"_s, QJsonObject{ { u"sfr_msun_yr"_s, 1.25 }, { u"gas_rows"_s, 5000 },
                                 { u"star_forming_rows"_s, 120 }, { u"invalid_sfr_rows"_s, 0 },
                                 { u"gas_mass_msun"_s, 2.0e9 },
                                 { u"star_forming_gas_mass_msun"_s, 3.0e8 } } },
        { u"history"_s,
          QJsonObject{ { u"bin_width_myr"_s, 100.0 }, { u"bins"_s, 2 },
                       { u"lookback_edges_myr"_s, QJsonArray{ 0.0, 100.0, 150.0 } },
                       { u"cosmic_edges_myr"_s, QJsonArray{ 13800.0, 13700.0, 13650.0 } },
                       { u"width_myr"_s, QJsonArray{ 100.0, 50.0 } },
                       { u"mass_msun"_s, QJsonArray{ 1.0e8, 5.0e7 } },
                       { u"sfr_msun_yr"_s, QJsonArray{ 1.0, 1.0 } },
                       { u"count"_s, QJsonArray{ 400, 200 } },
                       { u"cumulative_mass_msun"_s, QJsonArray{ 1.5e8, 5.0e7 } },
                       { u"snapshot_cosmic_time_myr"_s, 13800.0 },
                       { u"selected_rows"_s, 650 }, { u"binned_rows"_s, 600 },
                       { u"invalid_age_rows"_s, 30 }, { u"invalid_mass_rows"_s, 20 },
                       { u"binned_mass_msun"_s, 1.5e8 },
                       { u"mass_field"_s, u"initial_mass"_s },
                       { u"mass_definition"_s, u"the initial mass (the mass formed)"_s } } },
        { u"cosmology"_s, QJsonObject{ { u"omega0"_s, 0.3 }, { u"omega_lambda"_s, 0.7 },
                                       { u"hubble_param"_s, 0.7 } } },
        { u"units"_s, QJsonObject{ { u"sfr"_s, u"Msun/yr"_s } } },
        { u"provenance"_s, QJsonObject{ { u"snapshot"_s, QJsonObject{ { u"redshift"_s, 0.0 } } } } },
        { u"exports"_s, QJsonArray{ QJsonObject{ { u"format"_s, u"fits"_s },
                                                 { u"workspace_filename"_s, u"sfh.fits"_s },
                                                 { u"size"_s, 4096 } } } } };
}

}   // namespace

void TestParticleProfiles::theStarFormationRunsAsATaskAndItsAnswerIsParsed()
{
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/star_formation")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, starFormationAnswer()) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    profiles::StarFormationRequest req;
    req.gasDatasetId = u"gas1"_s;
    req.starDatasetId = u"stars1"_s;
    req.centre.mode = profiles::CentreMode::Target;
    req.centre.targetDatasetId = u"sub1"_s;
    req.centre.targetRow = 7;
    req.aperture = 30.0;
    req.binWidthMyr = 100.0;
    req.exportFormats = { u"fits"_s };
    req.exportBasename = u"halo7"_s;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const profiles::StarFormationResult r = follow<profiles::StarFormationResult>(
            [url, req, &control]() {
                return BackendClient(url).starFormationFollowingTask(req, &control);
            });
    QVERIFY2(r.valid, qPrintable(r.error));
    const QJsonObject body = backend.bodyOf("/v1/tasks/star_formation");
    QCOMPARE(body.value(u"gas_dataset_id"_s).toString(), u"gas1"_s);
    QCOMPARE(body.value(u"star_dataset_id"_s).toString(), u"stars1"_s);
    const QJsonObject centre = body.value(u"centre"_s).toObject();
    QCOMPARE(centre.value(u"mode"_s).toString(), u"target"_s);
    QCOMPARE(centre.value(u"target_row"_s).toInt(), 7);
    QCOMPARE(body.value(u"aperture"_s).toDouble(), 30.0);
    QCOMPARE(body.value(u"radius_unit"_s).toString(), u"kpc"_s);   // the default
    QCOMPARE(body.value(u"bin_width_myr"_s).toDouble(), 100.0);
    QCOMPARE(body.value(u"export_formats"_s).toArray(), (QJsonArray{ u"fits"_s }));
    QCOMPARE(body.value(u"export_basename"_s).toString(), u"halo7"_s);
    QVERIFY(!body.contains(u"radius_reference"_s));

    QVERIFY(r.rate.present);
    QCOMPARE(r.rate.sfrMsunYr, 1.25);
    QCOMPARE(r.rate.starFormingRows, qint64(120));
    QVERIFY(r.history.present);
    QCOMPARE(r.history.massMsun.size(), 2);
    QCOMPARE(r.history.lookbackEdgesMyr.size(), 3);
    QCOMPARE(r.history.selectedRows, qint64(650));
    QCOMPARE(r.history.invalidAgeRows, qint64(30));
    QCOMPARE(r.history.massField, u"initial_mass"_s);
    // The closure the backend documents: sfr x width = mass formed.
    double formed = 0.0;
    for (qsizetype i = 0; i < r.history.sfrMsunYr.size(); ++i)
        formed += r.history.sfrMsunYr[i] * r.history.widthMyr[i] * 1e6;
    QCOMPARE(formed, r.history.binnedMassMsun);
    QCOMPARE(r.exportOf(u"fits"_s)->filename, u"sfh.fits"_s);
    QVERIFY(!r.exportOf(u"csv"_s).has_value());
    // The summary states the rate, the aperture, the mass and the cosmology.
    const QString text = profiles::starFormationSummary(r);
    QVERIFY2(text.contains(u"instantaneous SFR 1.25"_s), qPrintable(text));
    QVERIFY(text.contains(u"initial mass"_s));
    QVERIFY(text.contains(u"Ω0 = 0.3"_s));
    QVERIFY(text.contains(u"30 left out for no valid formation time and 20"_s));
}

void TestParticleProfiles::aStarFormationAnswerWithBinsOfDifferentLengthsIsRefused()
{
    QJsonObject answer = starFormationAnswer();
    QJsonObject history = answer.value(u"history"_s).toObject();
    history.insert(u"count"_s, QJsonArray{ 400 });
    answer.insert(u"history"_s, history);
    const profiles::StarFormationResult r = profiles::parseStarFormation(answer);
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"different lengths"_s));
    // The backend's own refusal comes through, not an empty answer.
    const profiles::StarFormationResult refused = profiles::parseStarFormation(
            QJsonObject{ { u"valid"_s, false },
                         { u"error"_s, u"The gas and star tables come from different snapshots"_s } });
    QVERIFY(!refused.valid);
    QVERIFY(refused.error.contains(u"different snapshots"_s));
}

void TestParticleProfiles::theStarFormationCsvIsTheBackendsLayout()
{
    const profiles::StarFormationResult r = profiles::parseStarFormation(starFormationAnswer());
    const QString csv = profiles::starFormationCsv(r);
    QVERIFY(csv.contains(u"# lookback_lo [Myr]: "_s));
    QVERIFY(csv.contains(u"# count [count]: "_s));
    QVERIFY(csv.contains(u"# mass,initial_mass: "_s));
    const QStringList lines = csv.split(u'\n', Qt::SkipEmptyParts);
    const int header = lines.indexOf(
            u"lookback_lo,lookback_hi,cosmic_lo,cosmic_hi,mass_formed,sfr,count,cumulative_mass"_s);
    QVERIFY2(header >= 0, qPrintable(csv));
    QCOMPARE(lines.size(), header + 3);
    // Cosmic time runs forward: the first bin (lookback 0-100) ends at the snapshot's cosmic time.
    const QStringList first = lines[header + 1].split(u',');
    QCOMPARE(first[0].toDouble(), 0.0);
    QCOMPARE(first[1].toDouble(), 100.0);
    QCOMPARE(first[2].toDouble(), 13700.0);
    QCOMPARE(first[3].toDouble(), 13800.0);
    QCOMPARE(first[6], u"400"_s);
}

void TestParticleProfiles::theStarFormationNeedsTheGasOrTheStarsOfAGadgetSnapshot()
{
    const QString gasPath = u"/data/snap_148.hdf5::gadget-type=0"_s;
    const auto component = [](int type, const QStringList &columns,
                              const QString &kind = u"particles"_s) {
        QJsonArray names;
        for (const QString &c : columns)
            names.append(c);
        return QJsonObject{ { u"type"_s, type }, { u"catalogue_kind"_s, kind },
                            { u"columns"_s, names } };
    };
    QCOMPARE(profiles::siblingReference(gasPath, 4), u"/data/snap_148.hdf5::gadget-type=4"_s);
    QVERIFY(profiles::siblingReference(u"/data/cube.fits"_s, 4).isEmpty());

    auto a = profiles::starFormationAvailability(
            u"gadget"_s, gasPath, component(0, { u"x"_s, u"mass"_s, u"sfr"_s }));
    QVERIFY(a.available);
    QCOMPARE(a.ownType, 0);
    a = profiles::starFormationAvailability(
            u"gadget"_s, u"/data/snap_148.hdf5::gadget-type=4"_s,
            component(4, { u"x"_s, u"age"_s, u"initial_mass"_s }));
    QVERIFY(a.available);
    QCOMPARE(a.ownType, 4);

    // Each half needs its block, said in the reason.
    a = profiles::starFormationAvailability(u"gadget"_s, gasPath,
                                            component(0, { u"x"_s, u"mass"_s }));
    QVERIFY(!a.available);
    QVERIFY(a.reason.contains(u"SFR"_s));
    a = profiles::starFormationAvailability(u"gadget"_s, gasPath,
                                            component(4, { u"x"_s, u"mass"_s }));
    QVERIFY(!a.available);
    QVERIFY(a.reason.contains(u"AGE"_s));
    // Dark matter, a SubFind catalogue, another format, nothing known.
    QVERIFY(!profiles::starFormationAvailability(u"gadget"_s, gasPath, component(1, { u"age"_s }))
                     .available);
    QVERIFY(!profiles::starFormationAvailability(
                     u"gadget"_s, gasPath, component(0, { u"sfr"_s }, u"subfind"_s))
                     .available);
    QVERIFY(!profiles::starFormationAvailability(u"vbt"_s, gasPath, component(0, { u"sfr"_s }))
                     .available);
    QVERIFY(!profiles::starFormationAvailability(u"gadget"_s, QString(), {}).available);
    // A snapshot opened from a plain file path cannot name its other type.
    QVERIFY(!profiles::starFormationAvailability(u"gadget"_s, u"/data/snap_148.hdf5"_s,
                                                 component(0, { u"sfr"_s }))
                     .available);
}

void TestParticleProfiles::aStarFormationRequestIsRefusedBeforeItGoesOut()
{
    profiles::StarFormationRequest req;
    req.gasDatasetId = u"g"_s;
    req.centre.mode = profiles::CentreMode::Target;
    req.centre.targetDatasetId = u"sub1"_s;
    req.centre.targetRow = 0;
    req.aperture = 30.0;
    QVERIFY(profiles::starFormationRefusal(req).isEmpty());
    // No centre is searched for an aperture.
    auto bad = req;
    bad.centre = profiles::CentreChoice{};
    QVERIFY(!profiles::starFormationRefusal(bad).isEmpty());
    bad = req;
    bad.aperture = 0.0;
    QVERIFY(profiles::starFormationRefusal(bad).contains(u"aperture"_s));
    bad = req;
    bad.binWidthMyr = -1.0;
    QVERIFY(profiles::starFormationRefusal(bad).contains(u"bin width"_s));
    // R_200 of a point is nobody's R_200.
    bad = req;
    bad.centre.mode = profiles::CentreMode::Point;
    bad.centre.point = { 1.0, 2.0, 3.0 };
    bad.radiusUnit = u"r200"_s;
    QVERIFY(!profiles::starFormationRefusal(bad).isEmpty());
    bad.radiusReference = 50.0;   // unless the length is given
    QVERIFY(profiles::starFormationRefusal(bad).isEmpty());
    const QJsonObject body = profiles::starFormationBody(bad);
    QCOMPARE(body.value(u"radius_reference"_s).toDouble(), 50.0);
    QCOMPARE(body.value(u"centre"_s).toObject().value(u"mode"_s).toString(), u"point"_s);
}

void TestParticleProfiles::anObjectOfAnotherSnapshotIsNeverACentre()
{
    using Id = profiles::SnapshotIdentity;
    // The files decide when they can: the same output, or another one.
    QVERIFY(profiles::catalogueMatchesSnapshot(Id::Yes, Id::No));
    QVERIFY(profiles::catalogueMatchesSnapshot(Id::Yes, Id::Unknown));
    QVERIFY(!profiles::catalogueMatchesSnapshot(Id::No, Id::Yes));
    QVERIFY(!profiles::catalogueMatchesSnapshot(Id::No, Id::Unknown));
    // The headers decide only when the files cannot, and a doubt is a no.
    QVERIFY(profiles::catalogueMatchesSnapshot(Id::Unknown, Id::Yes));
    QVERIFY(!profiles::catalogueMatchesSnapshot(Id::Unknown, Id::No));
    QVERIFY(!profiles::catalogueMatchesSnapshot(Id::Unknown, Id::Unknown));
    // Two outputs of one run: files of another number are another snapshot.
    const QString catalogue = u"/runs/A/out/groups_011/fof_subhalo_tab_011.0.hdf5"_s;
    QVERIFY(!profiles::catalogueMatchesSnapshot(
            profiles::snapshotOfCatalogue(catalogue, u"/runs/A/out/snap_010.hdf5"_s),
            profiles::snapshotHeadersAgree({}, {})));
    QVERIFY(profiles::catalogueMatchesSnapshot(
            profiles::snapshotOfCatalogue(catalogue, u"/runs/A/out/snap_011.hdf5"_s),
            profiles::snapshotHeadersAgree({}, {})));
}

void TestParticleProfiles::theGasOfACatalogueIsToldByWhereItsFilesLie()
{
    using Id = profiles::SnapshotIdentity;
    const QString catalogue = u"/runs/A/out/groups_010/fof_subhalo_tab_010.0.hdf5"_s;
    QCOMPARE(profiles::gadgetOutputNumber(u"fof_subhalo_tab_010.0.hdf5"_s), 10);
    QCOMPARE(profiles::gadgetOutputNumber(u"group_tab_148.0"_s), 148);
    QCOMPARE(profiles::gadgetOutputNumber(u"cube.fits"_s), -1);
    // The snapshot of the same output in the folder above, whole or in a snapdir.
    QCOMPARE(profiles::snapshotOfCatalogue(
                     catalogue, u"/runs/A/out/snapdir_010/snap_010.0.hdf5::gadget-type=0"_s),
             Id::Yes);
    QCOMPARE(profiles::snapshotOfCatalogue(catalogue, u"/runs/A/out/snapshot_010.hdf5"_s), Id::Yes);
    // Another run with the same output number lies elsewhere: not told by the files.
    QCOMPARE(profiles::snapshotOfCatalogue(
                     catalogue, u"/runs/B/out/snapdir_010/snap_010.0.hdf5::gadget-type=0"_s),
             Id::Unknown);
    // Another output is another snapshot.
    QCOMPARE(profiles::snapshotOfCatalogue(catalogue, u"/runs/A/out/snapshot_011.hdf5"_s), Id::No);
    // A legacy group_tab beside its snapshot.
    QCOMPARE(profiles::snapshotOfCatalogue(u"/d/group/group_tab_148.0"_s, u"/d/snap_148.0"_s),
             Id::Yes);
    // No number to tell by.
    QCOMPARE(profiles::snapshotOfCatalogue(catalogue, u"/runs/A/out/snap.hdf5"_s), Id::Unknown);

    // Two runs sharing every header value: the files decide, never the last window.
    using Candidate = profiles::GasWindowCandidate;
    const Candidate same{ Id::Yes, Id::Yes, 0.0 };
    const Candidate sameHeaderOnly{ Id::Unknown, Id::Yes, 0.0 };
    QCOMPARE(profiles::chooseGasWindow({ sameHeaderOnly, same, sameHeaderOnly }).index, 1);
    QCOMPARE(profiles::chooseGasWindow({ same }).index, 0);
    // Two windows of that very snapshot: refused.
    auto choice = profiles::chooseGasWindow({ same, same });
    QCOMPARE(choice.index, -1);
    QVERIFY(choice.why.contains(u"Several"_s));
    // Nothing said by the files: one header match is chosen, two are refused.
    QCOMPARE(profiles::chooseGasWindow({ Candidate{ Id::Unknown, Id::No, 2.0 }, sameHeaderOnly })
                     .index,
             1);
    choice = profiles::chooseGasWindow({ sameHeaderOnly, sameHeaderOnly });
    QCOMPARE(choice.index, -1);
    QVERIFY(!choice.why.isEmpty());
    // Nothing to compare at all: a single window is taken, several are refused.
    const Candidate nothing{ Id::Unknown, Id::Unknown, 0.0 };
    // Nothing ties a lone table to the catalogue: it is not taken either.
    QCOMPARE(profiles::chooseGasWindow({ nothing }).index, -1);
    QVERIFY(!profiles::chooseGasWindow({ nothing }).why.isEmpty());
    QCOMPARE(profiles::chooseGasWindow({ nothing, nothing }).index, -1);
    // Other output numbers, other headers, or none open: refused and said.
    choice = profiles::chooseGasWindow({ Candidate{ Id::No, Id::No, 0.5 } });
    QCOMPARE(choice.index, -1);
    QVERIFY(choice.why.contains(u"another snapshot"_s));
    choice = profiles::chooseGasWindow({});
    QCOMPARE(choice.index, -1);
    QVERIFY(choice.why.contains(u"Open the gas"_s));

    QJsonObject a{ { u"scale_factor"_s, 0.5 }, { u"box_size"_s, 100.0 } };
    QJsonObject b = a;
    QCOMPARE(profiles::snapshotHeadersAgree(a, b), Id::Yes);
    b.insert(u"box_size"_s, 25.0);
    QCOMPARE(profiles::snapshotHeadersAgree(a, b), Id::No);
    QCOMPARE(profiles::snapshotHeadersAgree(a, QJsonObject()), Id::Unknown);
}

// ── Per-object properties (issue #596) ──────────────────────────────────────

namespace {

QJsonObject objectPropertiesAnswer()
{
    const QJsonValue none;   // null: an object with no black hole has no mass, not 0
    return QJsonObject{
        { u"valid"_s, true }, { u"error"_s, QString() }, { u"rows"_s, 3 },
        { u"table"_s,
          QJsonObject{ { u"index"_s, QJsonArray{ 5, 2, 9 } },
                       { u"group"_s, QJsonArray{ 1, 0, 3 } },
                       { u"stellar_mass_msun"_s, QJsonArray{ 1.0e10, 4.0e11, 2.0e9 } },
                       { u"bh_mass_msun"_s, QJsonArray{ 1.0e7, 5.0e8, none } },
                       { u"sfr_msun_yr"_s, QJsonArray{ 1.5, 0.0, none } } } },
        { u"units"_s, QJsonObject{ { u"stellar_mass_msun"_s, u"Msun"_s },
                                   { u"sfr_msun_yr"_s, u"Msun/yr"_s } } },
        { u"descriptions"_s, QJsonObject{ { u"bh_mass_msun"_s, u"the black hole's mass"_s } } },
        { u"warnings"_s, QJsonArray{ u"no gas"_s } },
        { u"exports"_s, QJsonArray{ QJsonObject{ { u"format"_s, u"fits"_s },
                                                 { u"workspace_filename"_s, u"op.fits"_s },
                                                 { u"size"_s, 120 } } } } };
}

}   // namespace

void TestParticleProfiles::objectPropertiesRunAsATaskAndTheAnswerIsParsed()
{
    MockBackend backend([](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/object_properties")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, taskStatus(u"completed"_s, 1.0, objectPropertiesAnswer()) };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::objprops::Request req;
    req.catalogueDatasetId = u"cat1"_s;
    req.starDatasetId = u"stars1"_s;
    req.bhDatasetId = u"bh1"_s;
    req.exportFormats = { u"csv"_s, u"fits"_s };
    req.exportBasename = u"snap148"_s;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const visivo::objprops::Result r = follow<visivo::objprops::Result>([url, req, &control]() {
        return BackendClient(url).objectPropertiesFollowingTask(req, &control);
    });
    QVERIFY2(r.valid, qPrintable(r.error));
    const QJsonObject body = backend.bodyOf("/v1/tasks/object_properties");
    QCOMPARE(body.value(u"catalogue_dataset_id"_s).toString(), u"cat1"_s);
    QCOMPARE(body.value(u"star_dataset_id"_s).toString(), u"stars1"_s);
    QVERIFY(!body.contains(u"gas_dataset_id"_s));   // a table not given is not read
    QCOMPARE(body.value(u"export_formats"_s).toArray(), (QJsonArray{ u"csv"_s, u"fits"_s }));

    QCOMPARE(r.rows, qint64(3));
    // The null of an object with no black hole stays unknown, not zero.
    QVERIFY(std::isnan(r.column(u"bh_mass_msun"_s)[2]));
    QCOMPARE(r.column(u"bh_mass_msun"_s)[1], 5.0e8);
    QCOMPARE(r.units.value(u"stellar_mass_msun"_s), u"Msun"_s);
    QCOMPARE(r.warnings, QStringList{ u"no gas"_s });
    QVERIFY(r.exportOf(u"fits"_s).has_value());
    QVERIFY(!r.exportOf(u"csv"_s).has_value());
}

void TestParticleProfiles::theObjectTableMapsToTheCatalogueRowsAndBack()
{
    const visivo::objprops::Result r = visivo::objprops::parse(objectPropertiesAnswer());
    QVERIFY(r.valid);
    // The table is in the backend's order; the row of the catalogue is what the window frames.
    QCOMPARE(r.indexAt(0), qint64(5));
    QCOMPARE(r.indexAt(2), qint64(9));
    QCOMPARE(r.indexAt(3), qint64(-1));
    QCOMPARE(r.indexAt(-1), qint64(-1));
    QCOMPARE(r.rowOf(2), 1);
    QCOMPARE(r.rowOf(9), 2);
    // An object the run does not list (a satellite with "centrals only"): not in the table.
    QCOMPARE(r.rowOf(4), -1);
    // Columns come in the table's order, the preferred ones first.
    QCOMPARE(r.columns.first(), u"index"_s);
    QVERIFY(r.columns.indexOf(u"stellar_mass_msun"_s) < r.columns.indexOf(u"sfr_msun_yr"_s));
}

void TestParticleProfiles::anObjectAnswerWithColumnsOfDifferentLengthsIsRefused()
{
    QJsonObject answer = objectPropertiesAnswer();
    QJsonObject table = answer.value(u"table"_s).toObject();
    table.insert(u"bh_mass_msun"_s, QJsonArray{ 1.0e7 });
    answer.insert(u"table"_s, table);
    const visivo::objprops::Result r = visivo::objprops::parse(answer);
    QVERIFY(!r.valid);
    QVERIFY(r.error.contains(u"bh_mass_msun"_s));
}

void TestParticleProfiles::aBlackHoleIdIsReadAsAnIntegerNotThroughADouble()
{
    // 2^53 + 1 is the first integer a double cannot hold.
    const QByteArray json = R"({"valid":true,"rows":3,"table":{"index":[0,1,2],
        "bh_id":[9007199254740993,null,4611686018427387905]}})";
    const visivo::objprops::Result r =
            visivo::objprops::parse(QJsonDocument::fromJson(json).object());
    QVERIFY(r.valid);
    QCOMPARE(r.bhIds.size(), 3);
    QCOMPARE(r.bhIds[0], qint64(9007199254740993LL));
    QCOMPARE(r.bhIds[1], qint64(0));
    QCOMPARE(r.bhIds[2], qint64(4611686018427387905LL));
}

void TestParticleProfiles::theObjectRequestHasTheDefinitionsInItsBody()
{
    namespace op = visivo::objprops;
    op::Request req;
    req.catalogueDatasetId = u"c"_s;
    req.starDatasetId = u"s"_s;
    req.apertureUnit = u"half_mass_radius"_s;
    req.aperture = 2.0;
    req.centre = u"potential_minimum"_s;
    req.centreSearchKpc = 150.0;
    req.mostMassive = 100;
    req.minStellarMassMsun = 1.0e9;
    req.minStarParticles = 100;
    req.centralsOnly = true;
    QJsonObject b = op::body(req);
    QCOMPARE(b.value(u"membership"_s).toString(), u"aperture"_s);
    QCOMPARE(b.value(u"aperture"_s).toDouble(), 2.0);
    QCOMPARE(b.value(u"aperture_unit"_s).toString(), u"half_mass_radius"_s);
    QCOMPARE(b.value(u"centre"_s).toString(), u"potential_minimum"_s);
    QCOMPARE(b.value(u"centre_search_kpc"_s).toDouble(), 150.0);
    QCOMPARE(b.value(u"most_massive"_s).toInt(), 100);
    QCOMPARE(b.value(u"bh_rule"_s).toString(), u"most_massive"_s);
    QVERIFY(b.value(u"centrals_only"_s).toBool());
    QVERIFY(!b.contains(u"export_formats"_s));
    // The catalogue's own masses have no aperture; the default search radius is the backend's.
    req.membership = u"catalogue"_s;
    req.centre = u"catalogue"_s;
    req.centreSearchKpc = std::numeric_limits<double>::quiet_NaN();
    b = op::body(req);
    QVERIFY(!b.contains(u"aperture"_s));
    QVERIFY(!b.contains(u"centre_search_kpc"_s));
}

void TestParticleProfiles::theObjectDefaultsFollowTheCatalogueAndTheSnapshot()
{
    namespace op = visivo::objprops;
    // The legacy FoF centre is a centre of mass: with a potential, the potential minimum.
    op::Facts legacy;
    legacy.legacyFof = true;
    legacy.subhalo = false;
    legacy.starPotential = true;
    const op::CentreDefault c = op::defaultCentre(legacy);
    QCOMPARE(c.centre, u"potential_minimum"_s);
    QVERIFY(c.why.contains(u"centre of mass"_s));
    legacy.starPotential = false;
    QCOMPARE(op::defaultCentre(legacy).centre, u"catalogue"_s);
    // A SubFind catalogue's own centre is already the potential minimum.
    op::Facts subfind;
    subfind.starPotential = true;
    QCOMPARE(op::defaultCentre(subfind).centre, u"catalogue"_s);
    QVERIFY(op::defaultRequest(subfind).centralsOnly);
    QVERIFY(!op::defaultRequest(legacy).centralsOnly);   // a group is its own central

    // The facts are read from the catalogue's name and the snapshot's description.
    QVERIFY(op::isLegacyFofPath(u"/data/snap_148/group/group_tab_148.0"_s));
    QVERIFY(op::isLegacyFofPath(u"/data/group/group_tab_148.0::gadget-type=0"_s));
    QVERIFY(!op::isLegacyFofPath(u"/data/fof_subhalo_tab_010.0.hdf5"_s));
    const QJsonObject snapshot{
        { u"blocks"_s, QJsonObject{ { u"POT"_s, QJsonObject{ { u"types"_s, QJsonArray{ 0, 4 } } } },
                                    { u"SFR"_s, QJsonObject{ { u"types"_s, QJsonArray{ 0 } } } } } },
        { u"npart_total"_s, QJsonArray{ 10, 0, 0, 0, 5, 0 } } };
    const op::Facts f = op::factsOf(u"/x/group_tab_148.0"_s, u"group"_s, snapshot);
    QVERIFY(f.legacyFof);
    QVERIFY(!f.subhalo);
    QVERIFY(f.starPotential);
    QVERIFY(f.gasSfr);
    QVERIFY(!f.blackHoles);   // no type-5 particles in this snapshot
}

void TestParticleProfiles::anObjectRequestIsRefusedBeforeItGoesOut()
{
    namespace op = visivo::objprops;
    op::Facts facts;
    facts.starPotential = true;
    op::Request req = op::defaultRequest(facts);
    QVERIFY(op::refusal(req, facts, true, true, true).isEmpty());
    // No particle table to read for a definition that needs them.
    QVERIFY(!op::refusal(req, facts, false, false, false).isEmpty());
    // The catalogue's own masses are the one definition that reads none.
    op::Request own = req;
    own.membership = u"catalogue"_s;
    own.bhRule = u"sum"_s;
    own.centralsOnly = false;
    QVERIFY(op::refusal(own, facts, false, false, false).isEmpty());
    own.bhRule = u"most_massive"_s;
    QVERIFY(op::refusal(own, facts, false, false, false).contains(u"sum"_s));
    // A half-mass aperture and a centre search are measured from the stars.
    op::Request halfMass = req;
    halfMass.apertureUnit = u"half_mass_radius"_s;
    QVERIFY(!op::refusal(halfMass, facts, false, true, true).isEmpty());
    op::Request centre = req;
    centre.centre = u"stellar_centre"_s;
    QVERIFY(!op::refusal(centre, facts, false, true, true).isEmpty());
    // No potential on the stars: no potential minimum.
    facts.starPotential = false;
    centre.centre = u"potential_minimum"_s;
    QVERIFY(op::refusal(centre, facts, true, true, true).contains(u"potential"_s));
    // The legacy catalogue has no offsets to read members from.
    op::Facts legacy;
    legacy.legacyFof = true;
    legacy.subhalo = false;
    op::Request members = op::defaultRequest(legacy);
    members.membership = u"members"_s;
    QVERIFY(op::refusal(members, legacy, true, true, true).contains(u"legacy"_s));
    // A group is its own central.
    op::Request centrals = op::defaultRequest(legacy);
    centrals.centralsOnly = true;
    QVERIFY(op::refusal(centrals, legacy, true, true, true).contains(u"Centrals"_s));
}

void TestParticleProfiles::theObservedRelationsAreDrawnAsPublished()
{
    namespace op = visivo::objprops;
    const op::Relation *kh = op::relationById(u"kh13"_s);
    const op::Relation *mm = op::relationById(u"mm13"_s);
    QVERIFY(kh && mm);
    // Kormendy & Ho 2013 Eq. 10: 0.49e9 Msun at 1e11 Msun, slope 1.16, scatter 0.29 dex.
    QVERIFY(std::abs(kh->mbh(1.0e11) / 0.49e9 - 1.0) < 1.0e-12);
    QCOMPARE(kh->scatterDex, 0.29);
    QVERIFY(std::abs(kh->mbh(1.0e12) / kh->mbh(1.0e11) - std::pow(10.0, 1.16)) < 1.0e-6);
    // McConnell & Ma 2013: log M_BH = 8.46 + 1.05 log (M / 1e11), scatter 0.34 dex.
    QVERIFY(std::abs(mm->log10Mbh(1.0e11) - 8.46) < 1.0e-12);
    QVERIFY(std::abs(mm->log10Mbh(1.0e12) - 9.51) < 1.0e-12);
    QCOMPARE(mm->scatterDex, 0.34);
    QVERIFY(!kh->reference.isEmpty() && !mm->reference.isEmpty());

    // The curve is spaced in the logarithm and its band is the scatter, up and down.
    const op::Curve c = op::relationCurve(*mm, 1.0e9, 1.0e12, 4);
    QCOMPARE(c.x.size(), 4);
    QVERIFY(std::abs(c.x[1] / 1.0e10 - 1.0) < 1.0e-9);
    QVERIFY(std::abs(std::log10(c.high[2] / c.y[2]) - 0.34) < 1.0e-12);
    QVERIFY(std::abs(std::log10(c.y[2] / c.low[2]) - 0.34) < 1.0e-12);
    QVERIFY(op::relationCurve(*mm, 0.0, 1.0e12).x.isEmpty());   // no logarithm of zero
    QVERIFY(op::relationCurve(*mm, 1.0e12, 1.0e9).x.isEmpty());

    // They are relations of the stellar mass and a black-hole mass, in Msun.
    QVERIFY(op::relationApplies(u"stellar_mass_msun"_s, u"bh_mass_msun"_s));
    QVERIFY(!op::relationApplies(u"gas_mass_msun"_s, u"bh_mass_msun"_s));
    QVERIFY(!op::relationApplies(u"bh_mass_msun"_s, u"stellar_mass_msun"_s));
}

void TestParticleProfiles::theObjectScatterDropsWhatCannotBeDrawn()
{
    namespace op = visivo::objprops;
    const op::Result r = op::parse(objectPropertiesAnswer());
    const QVector<int> all = op::rowsPassing(r, op::RowFilter{});
    QCOMPARE(all.size(), 3);
    // The third object has no black hole: it is counted, not plotted as zero.
    const op::Points p = op::plotPoints(r, u"stellar_mass_msun"_s, u"bh_mass_msun"_s, true, true,
                                        all);
    QCOMPARE(p.row, (QVector<int>{ 0, 1 }));
    QCOMPARE(p.dropped, qint64(1));
    // A zero on a log axis cannot be drawn either (the second object's SFR).
    const op::Points sfr = op::plotPoints(r, u"stellar_mass_msun"_s, u"sfr_msun_yr"_s, true, true,
                                          all);
    QCOMPARE(sfr.row, (QVector<int>{ 0 }));
    const op::Points linear = op::plotPoints(r, u"stellar_mass_msun"_s, u"sfr_msun_yr"_s, true,
                                             false, all);
    QCOMPARE(linear.row, (QVector<int>{ 0, 1 }));
    // The preset is M★ against M_BH; without them, the first two plottable columns.
    const auto axes = op::presetAxes(r);
    QVERIFY(axes.has_value());
    QCOMPARE(axes->first, u"stellar_mass_msun"_s);
    QCOMPARE(axes->second, u"bh_mass_msun"_s);
    op::Result bare;
    bare.columns = { u"index"_s, u"x"_s, u"y"_s };
    bare.table.insert(u"index"_s, { 0.0 });
    bare.table.insert(u"x"_s, { 0.0 });
    bare.table.insert(u"y"_s, { 0.0 });
    QCOMPARE(op::presetAxes(bare)->first, u"x"_s);
    bare.columns = { u"index"_s, u"x"_s };
    QVERIFY(!op::presetAxes(bare).has_value());
}

void TestParticleProfiles::theObjectRowFilterAndTheClickPickTheirRows()
{
    namespace op = visivo::objprops;
    const op::Result r = op::parse(objectPropertiesAnswer());
    op::RowFilter f;
    f.column = u"stellar_mass_msun"_s;
    f.min = 1.0e10;
    QCOMPARE(op::rowsPassing(r, f), (QVector<int>{ 0, 1 }));
    f.column = u"bh_mass_msun"_s;
    f.min = 0.0;
    // An object with no black hole cannot meet a limit on the black-hole mass.
    QCOMPARE(op::rowsPassing(r, f), (QVector<int>{ 0, 1 }));
    f.column = u"nonexistent"_s;
    QVERIFY(op::rowsPassing(r, f).isEmpty());

    // The nearest point within the tolerance, none when the click is in empty space.
    const QVector<double> xs{ 10.0, 50.0, 52.0 }, ys{ 10.0, 50.0, 50.0 };
    QCOMPARE(op::nearestPoint(xs, ys, 51.5, 50.0, 6.0), 2);
    QCOMPARE(op::nearestPoint(xs, ys, 12.0, 11.0, 6.0), 0);
    QCOMPARE(op::nearestPoint(xs, ys, 100.0, 100.0, 6.0), -1);
}

void TestParticleProfiles::theDensityIsPhysicalOnlyWithARadiusInKpc()
{
    // A comoving Gadget run in Hubble units: length x a/h to physical kpc, mass x 1e10/h to
    // Msun; the density factor the backend states is the mass factor over the length one
    // cubed, 1e10 h^2 / a^3.
    const double h = 0.6774;
    const double a = 0.25;
    const double lengthFactor = a / h;
    const double massFactor = 1e10 / h;
    const double expected = 1e10 * h * h / (a * a * a);
    QVERIFY(qFuzzyCompare(massFactor / (lengthFactor * lengthFactor * lengthFactor), expected));

    QJsonObject answer = profileAnswer();
    QJsonObject units = answer.value(u"units"_s).toObject();
    units.insert(u"physical"_s,
                 QJsonObject{ { u"density"_s,
                                QJsonObject{ { u"factor"_s, expected },
                                             { u"unit"_s, u"Msun/kpc^3"_s } } } });
    answer.insert(u"units"_s, units);
    QJsonObject profile = answer.value(u"profile"_s).toObject();
    const auto withRadius = [&](const QString &unit) {
        profile.insert(u"radius_axis"_s,
                       QJsonObject{ { u"unit"_s, unit }, { u"factor"_s, lengthFactor },
                                    { u"note"_s, u"note"_s },
                                    { u"r_lo"_s, QJsonArray{ 0.5, 5.0 } },
                                    { u"r_hi"_s, QJsonArray{ 5.0, 50.0 } },
                                    { u"r_mid"_s, QJsonArray{ 1.6, 16.0 } },
                                    { u"r_mean"_s, QJsonArray{ 1.5, QJsonValue() } } });
        answer.insert(u"profile"_s, profile);
        return profiles::parseProfile(answer);
    };

    // Radius in physical kpc: the density follows, with the unit it is in.
    const profiles::ProfileResult kpc = withRadius(u"kpc"_s);
    QVERIFY2(kpc.valid, qPrintable(kpc.error));
    const profiles::PhysicalDensity phys = profiles::physicalDensity(kpc, u"density"_s);
    QVERIFY(phys.present);
    QCOMPARE(phys.unit, u"Msun/kpc^3"_s);
    QCOMPARE(phys.factor, expected);
    QCOMPARE(profiles::scaledBy(kpc.density, phys).first(), kpc.density.first() * expected);
    const QString csv = profiles::profileCsv(kpc);
    QVERIFY(csv.contains(u"# density_physical_unit,Msun/kpc^3"_s));
    QString header;
    QString firstRow;
    const QStringList lines = csv.split(u'\n');
    for (qsizetype i = 0; i + 1 < lines.size(); ++i)
        if (lines[i].startsWith(u"r_lo,"_s)) {
            header = lines[i];
            firstRow = lines[i + 1];
        }
    QVERIFY2(header.endsWith(u",r_mean_kpc,density_physical"_s), qPrintable(header));
    QVERIFY(qFuzzyCompare(firstRow.split(u',').last().toDouble(), kpc.density.first() * expected));

    // Any other radius unit (or the table's own) keeps the table's density.
    for (const QString &unit : { u"R_200"_s, u"R_500"_s }) {
        const profiles::ProfileResult other = withRadius(unit);
        QVERIFY(!profiles::physicalDensity(other, u"density"_s).present);
        QVERIFY(!profiles::profileCsv(other).contains(u"density_physical"_s));
    }
    const profiles::ProfileResult table = profiles::parseProfile(profileAnswer());
    QVERIFY(!profiles::physicalDensity(table, u"density"_s).present);

    // A reader that declares no physical mass: nothing to convert to.
    units.remove(u"physical"_s);
    answer.insert(u"units"_s, units);
    QVERIFY(!profiles::physicalDensity(withRadius(u"kpc"_s), u"density"_s).present);
}

void TestParticleProfiles::aResultIsLabelledOnlyByTheObjectOfItsOwnRun()
{
    profiles::CentreChoice a;
    a.mode = profiles::CentreMode::Target;
    a.targetDatasetId = u"sub1"_s;
    a.targetRow = 3;
    profiles::CentreChoice b = a;
    b.targetRow = 4;

    // What the dialog keeps: the object of the result on show, set when a result is
    // accepted from the object of the run that made it; a run starting only sets the
    // pending one.
    profiles::ObjectIdentity shown, pending;
    pending = profiles::ObjectIdentity::of(a);
    shown = pending;   // run A accepted
    QVERIFY(shown.is(a));
    pending = profiles::ObjectIdentity::of(b);   // run B started, then dropped for another tab
    QVERIFY(shown.is(a));
    QVERIFY(!shown.is(b));
    QVERIFY(pending.is(b));

    // Another centre has no object; nothing matches it.
    profiles::CentreChoice point;
    point.mode = profiles::CentreMode::Point;
    point.targetDatasetId = u"sub1"_s;
    point.targetRow = 3;
    QVERIFY(!profiles::ObjectIdentity::of(point).is(a));
    QVERIFY(!profiles::ObjectIdentity().is(a));
}


// ── Black-hole histories (issue #708) ────────────────────────────────────────

namespace {

namespace bhh = visivo::bhhistory;

QJsonObject blackHoleUnits(bool cosmic = true)
{
    return QJsonObject{ { u"comoving"_s, true }, { u"mass_unit"_s, u"Msun"_s },
                        { u"length_unit"_s, u"kpc comoving"_s }, { u"cosmic_time"_s, cosmic },
                        { u"notes"_s, QJsonArray{ u"a note"_s } } };
}

QJsonObject blackHoleListAnswer()
{
    const QJsonObject big{
        { u"id"_s, 2270438271.0 }, { u"entries"_s, 1024 }, { u"first_time"_s, 0.132 },
        { u"last_time"_s, 0.1696 }, { u"first_redshift"_s, 6.57 }, { u"last_redshift"_s, 4.89 },
        { u"first_time_gyr"_s, QJsonValue() }, { u"last_time_gyr"_s, 1.2 },
        { u"initial_mass"_s, 7.05e6 }, { u"final_mass"_s, 7.5e8 }, { u"max_mass"_s, 7.5e8 },
        { u"seed"_s, QJsonObject{ { u"time"_s, 0.13 }, { u"distance"_s, 0.7 } } },
        { u"absorbed_by"_s, QJsonValue() }, { u"absorbed_count"_s, 1 } };
    const QJsonObject eaten{
        { u"id"_s, 1185665662.0 }, { u"entries"_s, 44 }, { u"first_time"_s, 0.13 },
        { u"last_time"_s, 0.15 }, { u"final_mass"_s, 3.3e5 }, { u"max_mass"_s, 3.3e5 },
        { u"seed"_s, QJsonValue() },
        { u"absorbed_by"_s, QJsonObject{ { u"id"_s, 2270438271.0 }, { u"time"_s, 0.15 },
                                         { u"source"_s, u"inferred from a mass jump"_s } } },
        { u"absorbed_count"_s, 0 } };
    const QJsonObject merger{
        { u"time"_s, 0.15 }, { u"redshift"_s, 5.66 }, { u"time_gyr"_s, QJsonValue() },
        { u"absorbed_id"_s, 1185665662.0 }, { u"absorber_id"_s, 2270438271.0 },
        { u"absorbed_mass"_s, 3.3e5 }, { u"mass_jump"_s, 3.2e5 }, { u"separation"_s, 1.5 },
        { u"source"_s, u"inferred from a mass jump"_s } };
    return QJsonObject{
        { u"valid"_s, true }, { u"error"_s, u""_s }, { u"source"_s, u"/run/blackhole_details"_s },
        { u"black_holes"_s, 2 }, { u"rows"_s, QJsonArray{ big, eaten } },
        { u"mergers"_s, QJsonArray{ merger } }, { u"time_range"_s, QJsonArray{ 0.13, 0.1696 } },
        { u"totals"_s, QJsonObject{ { u"files"_s, 3 }, { u"growth_rows"_s, 16713 },
                                    { u"growth_lines_unparsed"_s, 2 },
                                    { u"swallow_refused"_s, 233 } } },
        { u"stale"_s, true }, { u"units"_s, blackHoleUnits() } };
}

QJsonObject blackHoleSeriesAnswer()
{
    const QJsonObject columns{
        { u"time"_s, QJsonArray{ 0.1, 0.2, 0.3 } }, { u"redshift"_s, QJsonArray{ 9.0, 4.0, 2.33 } },
        { u"time_gyr"_s, QJsonValue() },
        { u"mass"_s, QJsonArray{ 1e5, 2e5, 3e5 } }, { u"mdot"_s, QJsonArray{ 0.1, QJsonValue(), 0.3 } },
        { u"mdot_edd"_s, QJsonArray{ 1.0, 1.0, 1.0 } }, { u"eddington"_s, QJsonArray{ 0.1, 0.2, 0.3 } },
        { u"eps_tot"_s, QJsonArray{ 0.1, 0.1, 0.1 } } };
    const QJsonObject merger{ { u"time"_s, 0.2 }, { u"redshift"_s, 4.0 }, { u"time_gyr"_s, QJsonValue() },
                              { u"absorbed_id"_s, 7 }, { u"absorber_id"_s, 5 },
                              { u"absorbed_mass"_s, 1e5 }, { u"source"_s, u"swallow line"_s } };
    return QJsonObject{
        { u"valid"_s, true }, { u"source"_s, u"/run/blackhole_details"_s },
        { u"units"_s, blackHoleUnits(false) }, { u"missing"_s, QJsonArray{ 99 } },
        { u"series"_s, QJsonArray{ QJsonObject{ { u"id"_s, 5 }, { u"entries"_s, 12000 }, { u"points"_s, 3 },
                                                 { u"rows_per_point"_s, 4000 },
                                                 { u"repeated_rows_dropped"_s, 0 },
                                                 { u"columns"_s, columns },
                                                 { u"mergers"_s, QJsonArray{ merger } } } } } };
}

}   // namespace

void TestParticleProfiles::theBlackHoleListIsParsedWithItsMergersAndUnits()
{
    const bhh::Listing l = bhh::parseListing(blackHoleListAnswer());
    QVERIFY(l.valid);
    QCOMPARE(l.source, u"/run/blackhole_details"_s);
    QCOMPARE(l.rows.size(), 2);
    // A 10-digit ID survives the JSON number.
    QCOMPARE(l.rows[0].id, qint64(2270438271));
    QCOMPARE(l.rows[0].entries, qint64(1024));
    QVERIFY(l.rows[0].seeded);
    QVERIFY(std::isnan(l.rows[0].firstGyr));
    QCOMPARE(l.rows[0].lastGyr, 1.2);
    QCOMPARE(l.rows[1].absorbedBy, qint64(2270438271));
    QVERIFY(!l.rows[1].seeded);
    QCOMPARE(l.find(1185665662)->entries, qint64(44));
    QVERIFY(l.find(5) == nullptr);
    QCOMPARE(l.mergers.size(), 1);
    QVERIFY(l.mergers[0].inferred());
    QVERIFY(std::isnan(l.mergers[0].timeGyr));
    QCOMPARE(l.mergers[0].absorbedId, qint64(1185665662));
    QCOMPARE(l.growthRows, qint64(16713));
    QCOMPARE(l.unparsedLines, qint64(2));
    QCOMPARE(l.refusedSwallows, qint64(233));
    QVERIFY(l.stale);
    QCOMPARE(l.units.massUnit, u"Msun"_s);
    QCOMPARE(l.units.notes, QStringList{ u"a note"_s });
    // A refusal is one: the dialog says why and, for a missing folder, asks.
    const bhh::Listing refused = bhh::parseListing(QJsonObject{
            { u"valid"_s, false }, { u"needs_index"_s, true }, { u"error"_s, u"not indexed"_s } });
    QVERIFY(!refused.valid && refused.needsIndex);
    QCOMPARE(refused.error, u"not indexed"_s);
}

void TestParticleProfiles::theAxesFollowWhatTheRunCanSay()
{
    bhh::Units cosmological;
    cosmological.comoving = true;
    cosmological.cosmicTime = true;
    QCOMPARE(bhh::availableXAxes(cosmological),
             (QVector<bhh::XAxis>{ bhh::XAxis::Redshift, bhh::XAxis::CosmicTime,
                                   bhh::XAxis::ScaleFactor }));
    // No cosmology (no snapshot of the run): the redshift and the scale factor only.
    bhh::Units bare;
    bare.comoving = true;
    QCOMPARE(bhh::availableXAxes(bare),
             (QVector<bhh::XAxis>{ bhh::XAxis::Redshift, bhh::XAxis::ScaleFactor }));
    // A run that is not comoving has no redshift: its time, in Gyr when the units say so.
    bhh::Units isolated;
    isolated.comoving = false;
    QCOMPARE(bhh::availableXAxes(isolated), (QVector<bhh::XAxis>{ bhh::XAxis::ScaleFactor }));
    QCOMPARE(bhh::xLabel(bhh::XAxis::ScaleFactor, isolated), u"Time (code units)"_s);
    isolated.cosmicTime = true;
    QCOMPARE(bhh::availableXAxes(isolated), (QVector<bhh::XAxis>{ bhh::XAxis::CosmicTime }));
    QCOMPARE(bhh::xColumn(bhh::XAxis::Redshift), u"redshift"_s);
    QCOMPARE(bhh::yColumn(bhh::Quantity::Eddington), u"eddington"_s);
    bhh::Units units;
    units.massUnit = u"Msun/h"_s;
    QCOMPARE(bhh::yLabel(bhh::Quantity::Mass, units), u"Black-hole mass (Msun/h)"_s);
    QVERIFY(bhh::plottableOnLog(1e-9));
    QVERIFY(!bhh::plottableOnLog(0.0) && !bhh::plottableOnLog(-1.0) && !bhh::plottableOnLog(kNaNForTests()));
}

void TestParticleProfiles::theBlackHoleIndexRunsAsATaskAndTheSeriesIsAsked()
{
    int polls = 0;
    MockBackend backend([&polls](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/tasks/bh_history")
            return { 200, kCreated };
        if (r.method == "GET" && r.path == "/v1/tasks/t1")
            return { 200, ++polls < 2 ? taskStatus(u"running"_s, 0.4)
                                      : taskStatus(u"completed"_s, 1.0, blackHoleListAnswer()) };
        if (r.method == "POST" && r.path == "/v1/simulations/bh_history/series")
            return { 200, blackHoleSeriesAnswer() };
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    bhh::Request req;
    req.snapshot = u"/run/snapdir_147/snap_147.0"_s;
    req.maxSeparation = 30.0;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const bhh::Listing listing = follow<bhh::Listing>([url, req, &control]() {
        return BackendClient(url).blackHoleIndexFollowingTask(req, &control);
    });
    QVERIFY2(listing.valid, qPrintable(listing.error));
    QCOMPARE(listing.rows.size(), 2);
    const QJsonObject body = backend.bodyOf("/v1/tasks/bh_history");
    // The folder is left empty: the backend finds the one beside the snapshot.
    QCOMPARE(body.value(u"source"_s).toString(), QString());
    QCOMPARE(body.value(u"snapshot"_s).toString(), u"/run/snapdir_147/snap_147.0"_s);
    QCOMPARE(body.value(u"max_separation"_s).toDouble(), 30.0);
    QCOMPARE(body.value(u"limit"_s).toInt(), 100000);
    QCOMPARE(body.value(u"sort"_s).toString(), u"final_mass"_s);

    bhh::Request later = req;
    later.source = listing.source;
    const QString lateUrl = backend.url();
    const bhh::SeriesResult series = follow<bhh::SeriesResult>([lateUrl, later]() {
        return BackendClient(lateUrl).blackHoleSeries(later, { 5, 99 });
    });
    QVERIFY2(series.valid, qPrintable(series.error));
    QCOMPARE(series.series.size(), 1);
    QCOMPARE(series.missing, QVector<qint64>{ 99 });
    const QJsonObject asked = backend.bodyOf("/v1/simulations/bh_history/series");
    QCOMPARE(asked.value(u"source"_s).toString(), u"/run/blackhole_details"_s);
    QCOMPARE(asked.value(u"ids"_s).toArray().size(), 2);
    QVERIFY(asked.value(u"columns"_s).toArray().contains(u"eddington"_s));
    QCOMPARE(asked.value(u"max_points"_s).toInt(), 4000);
    QCOMPARE(backend.count("DELETE", "/v1/tasks/t1"), 0);
}

// ── Run logs (issue #595) ───────────────────────────────────────────────────

void TestParticleProfiles::aRunLogIsReadAfterTheOffsetTheLastAnswerGave()
{
    int reads = 0;
    MockBackend backend([&reads](const Request &r) -> Reply {
        if (r.method == "POST" && r.path == "/v1/simulations/run_log/read") {
            ++reads;
            const bool first = r.body.value(u"offset"_s).toDouble() == 0;
            return { 200, QJsonObject{
                { u"valid"_s, true },
                { u"rows"_s, QJsonObject{ { u"time"_s, first ? QJsonArray{ 0.5, 0.6 }
                                                              : QJsonArray{ 0.7 } } } },
                { u"columns"_s, QJsonArray{ QJsonObject{ { u"name"_s, u"time"_s },
                                                         { u"kind"_s, u"time"_s },
                                                         { u"label"_s, u"Scale factor a"_s } } } },
                { u"next_offset"_s, first ? 40.0 : 60.0 },
                { u"fingerprint"_s, u"20:abc"_s } } };
        }
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::runlog::Request req;
    req.path = u"/run/sfr.txt"_s;
    const QString url = backend.url();
    const auto readOnce = [url](const visivo::runlog::Request &asked) {
        return follow<visivo::runlog::Answer>([url, asked]() {
            return BackendClient(url).runLogRead(asked);
        });
    };
    const visivo::runlog::Answer first = readOnce(req);
    QVERIFY2(first.valid, qPrintable(first.error));
    QCOMPARE(first.rows.value(u"time"_s).size(), 2);
    // The second read asks from where the first stopped, with the file's fingerprint.
    req.offset = first.nextOffset;
    req.fingerprint = first.fingerprint;
    const visivo::runlog::Answer second = readOnce(req);
    QVERIFY(second.valid);
    QCOMPARE(second.rows.value(u"time"_s), QVector<double>{ 0.7 });
    QCOMPARE(reads, 2);
    const QJsonObject asked = backend.requests.last().body;
    QCOMPARE(qint64(asked.value(u"offset"_s).toDouble()), qint64(40));
    QCOMPARE(asked.value(u"fingerprint"_s).toString(), u"20:abc"_s);
    QCOMPARE(asked.value(u"path"_s).toString(), u"/run/sfr.txt"_s);
}

void TestParticleProfiles::anOlderBackendIsToldToUpdateItsRunLogRoute()
{
    MockBackend backend([](const Request &) -> Reply {
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    QVERIFY(backend.server.isListening());
    visivo::runlog::Request req;
    req.path = u"/run/sfr.txt"_s;
    const QString url = backend.url();
    const visivo::runlog::Answer answer = follow<visivo::runlog::Answer>([url, req]() {
        return BackendClient(url).runLogRead(req);
    });
    QVERIFY(!answer.valid);
    QVERIFY2(answer.error.contains(u"update"_s), qPrintable(answer.error));
}

void TestParticleProfiles::aBlackHoleSeriesIsParsedAndWrittenAsCsv()
{
    const bhh::SeriesResult r = bhh::parseSeries(blackHoleSeriesAnswer());
    QVERIFY(r.valid);
    QCOMPARE(r.series.size(), 1);
    const bhh::Series &s = r.series[0];
    QCOMPARE(s.id, qint64(5));
    QCOMPARE(s.points, 3);
    QCOMPARE(s.rowsPerPoint, 4000);
    QCOMPARE(s.column(u"mass"_s), (QVector<double>{ 1e5, 2e5, 3e5 }));
    // A hole in the data is NaN, and a column the run cannot give (no cosmic time) is empty.
    QVERIFY(std::isnan(s.column(u"mdot"_s)[1]));
    QVERIFY(s.column(u"time_gyr"_s).isEmpty());
    QVERIFY(s.column(u"nope"_s).isEmpty());
    QCOMPARE(s.mergers.size(), 1);
    QVERIFY(!s.mergers[0].inferred());
    QCOMPARE(bhh::mergerX(s.mergers[0], bhh::XAxis::Redshift), 4.0);
    QVERIFY(std::isnan(bhh::mergerX(s.mergers[0], bhh::XAxis::CosmicTime)));
    QCOMPARE(bhh::mergerX(s.mergers[0], bhh::XAxis::ScaleFactor), 0.2);

    const QStringList lines = bhh::toCsv(r).split(u'\n', Qt::SkipEmptyParts);
    // Comments first: the units, the binning and the mergers, said as what they are.
    QVERIFY(lines[0].startsWith(u"# Black-hole histories"_s));
    QVERIFY(lines[0].contains(u"mass in Msun"_s));
    QVERIFY(lines[1].contains(u"binned 4000 to a point"_s));
    QVERIFY(lines[2].contains(u"merger (swallow line): 7 absorbed by 5"_s));
    QCOMPARE(lines[3], u"id,time,redshift,time_gyr,mass,mdot,mdot_edd,eddington,eps_tot"_s);
    QCOMPARE(lines[4], u"5,0.1,9,,100000,0.1,1,0.1,0.1"_s);
    QCOMPARE(lines[5], u"5,0.2,4,,200000,,1,0.2,0.1"_s);   // no value: an empty field
    QCOMPARE(lines.size(), 7);
    // A refusal parses to a refusal.
    QVERIFY(!bhh::parseSeries(QJsonObject{ { u"valid"_s, false }, { u"error"_s, u"x"_s } }).valid);
}

void TestParticleProfiles::theLogsFolderIsRememberedPerRun()
{
    // The same run from any of its snapshots and from any particle type of one.
    const QString a = bhh::logsSettingsKey(u"/sim/run/snapdir_147/snap_147.0"_s);
    QCOMPARE(a, bhh::logsSettingsKey(u"/sim/run/snapdir_147/snap_147.1::gadget-type=5"_s));
    QVERIFY(a != bhh::logsSettingsKey(u"/sim/other/snapdir_147/snap_147.0"_s));
    QVERIFY(a.startsWith(u"blackHoleLogs/"_s));
    QVERIFY(!a.contains(u"/sim"_s));   // the key is no path: QSettings would nest it
    // Opened from one file of the folder (#729): the window says the whole folder is read; on
    // the folder itself it says nothing.
    const QString note = bhh::scopeNote(u"/sim/run/blackhole_details/blackhole_details_0.txt"_s,
                                        u"/sim/run/blackhole_details"_s, 256);
    QVERIFY(note.contains(u"blackhole_details_0.txt"_s));
    QVERIFY(note.contains(u"all 256 task files"_s));
    QVERIFY(note.contains(u"/sim/run/blackhole_details"_s));
    QVERIFY(bhh::scopeNote(u"/sim/run/blackhole_details"_s, u"/sim/run/blackhole_details"_s, 256)
                    .isEmpty());
    QVERIFY(bhh::scopeNote(QString(), u"/sim/run/blackhole_details"_s, 0).isEmpty());
    // A lone task file beside a table: the backend answers the file itself as its source, so the
    // window claims no folder (and not even where the path came back resolved).
    QVERIFY(bhh::scopeNote(u"/d/blackhole_details_0.txt"_s, u"/d/blackhole_details_0.txt"_s, 1)
                    .isEmpty());
    QVERIFY(bhh::scopeNote(u"/d/blackhole_details_0.txt"_s,
                           u"/private/d/blackhole_details_0.txt"_s, 1).isEmpty());
    QVERIFY(bhh::scopeNote(u"/data/current.log"_s, u"/run/blackhole_details_0.txt"_s, 1)
                    .isEmpty());   // a link to a lone file
    // A file named like its folder, mapped to it: the note stays.
    QVERIFY(!bhh::scopeNote(u"/run/bh_0/bh_0"_s, u"/run/bh_0"_s, 2).isEmpty());
    QVERIFY(bhh::scopeNote(u"/a/b/bh_1"_s, u"/a/b"_s, 0).contains(u"all the task files"_s));
}

void TestParticleProfiles::anOlderBackendIsToldToUpdateForTheBlackHoleRoutes()
{
    MockBackend backend([](const Request &) -> Reply {
        return { 404, QJsonObject{ { u"detail"_s, u"Not Found"_s } } };
    });
    bhh::Request req;
    req.source = u"/run/blackhole_details"_s;
    visivo::BackendTaskControl control;
    const QString url = backend.url();
    const bhh::Listing listing = follow<bhh::Listing>([url, req, &control]() {
        return BackendClient(url).blackHoleIndexFollowingTask(req, &control);
    });
    QVERIFY(!listing.valid);
    QVERIFY2(listing.error.contains(u"update"_s), qPrintable(listing.error));
    const QString lateUrl = backend.url();
    const bhh::SeriesResult series = follow<bhh::SeriesResult>([lateUrl, req]() {
        return BackendClient(lateUrl).blackHoleSeries(req, { 1 });
    });
    QVERIFY(!series.valid);
    QVERIFY2(series.error.contains(u"update"_s), qPrintable(series.error));
}
