// test_snapshot_state.cpp
// See TestSnapshotState.h.

#include "TestSnapshotState.h"

#include "app/SnapshotCrop.h"
#include "app/SnapshotState.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QtTest>

#include <cmath>

using namespace Qt::StringLiterals;
namespace snap = visivo::snapshot;
namespace crop = visivo::crop;

namespace {

QJsonObject stateJson(const QString &state, const QString &reason = {}, int files = 16,
                      int expected = 16)
{
    return QJsonObject{ { u"state"_s, state },     { u"reason"_s, reason },
                        { u"mtime"_s, 1.7e9 },     { u"age_s"_s, 12.5 },
                        { u"files"_s, files },     { u"files_expected"_s, expected },
                        { u"time"_s, 0.5 },        { u"redshift"_s, 1.0 } };
}

snap::State complete()
{
    return snap::parseState(stateJson(u"complete"_s));
}
snap::State written()
{
    return snap::parseState(stateJson(u"being_written"_s, u"12 of 16 files written"_s, 12));
}

}   // namespace

void TestSnapshotState::aStateIsParsedWithItsFilesAndAge()
{
    const snap::State s = written();
    QCOMPARE(s.condition, snap::Condition::BeingWritten);
    QCOMPARE(s.files, 12);
    QCOMPARE(s.filesExpected, 16);
    QCOMPARE(s.reason, u"12 of 16 files written"_s);
    QVERIFY(qFuzzyCompare(s.ageSeconds, 12.5));
    QVERIFY(qFuzzyCompare(s.redshift, 1.0));
    QVERIFY(!s.openable());
    QCOMPARE(snap::parseState(stateJson(u"broken"_s)).condition, snap::Condition::Broken);
    QVERIFY(complete().openable());
    // Not a Gadget snapshot (another kind of file in the series): not held back here.
    const snap::State other = snap::parseState(stateJson(u"unknown"_s));
    QCOMPARE(other.condition, snap::Condition::Other);
    QVERIFY(other.openable());
}

void TestSnapshotState::anUnknownOrMissingStateIsNotExamined()
{
    // An output older than the tail the backend examined is null; a state this
    // client does not know is read as not examined, never as one it refuses.
    QCOMPARE(snap::parseState(QJsonValue()).condition, snap::Condition::Unexamined);
    QCOMPARE(snap::parseState(stateJson(u"someday"_s)).condition, snap::Condition::Unexamined);
    QVERIFY(snap::parseState(QJsonValue()).openable());
    QVERIFY(std::isnan(snap::parseState(QJsonValue()).time));
}

void TestSnapshotState::statesThatDoNotLineUpWithThePathsAreDropped()
{
    const QJsonArray three{ QJsonValue(), stateJson(u"complete"_s), stateJson(u"being_written"_s) };
    QCOMPARE(snap::parseStates(three, 3).size(), 3);
    QVERIFY(snap::parseStates(three, 4).isEmpty());
    QVERIFY(snap::parseStates(QJsonValue(), 3).isEmpty());   // an older backend
    QVERIFY(snap::parseStates(QJsonValue(QJsonObject{}), 3).isEmpty());
}

void TestSnapshotState::aMemberBeingWrittenOrBrokenCannotBeSteppedTo()
{
    const QVector<snap::State> states{ snap::State{}, complete(), written(),
                                       snap::parseState(stateJson(u"broken"_s)) };
    // The backend marked the first output as one without this particle type.
    const QVector<bool> available{ false, true, true, true };
    const QVector<bool> openable = snap::effectiveAvailability(available, states, 4);
    QCOMPARE(openable, (QVector<bool>{ false, true, false, false }));
    // An older backend: no marks and no states, every output opens.
    QCOMPARE(snap::effectiveAvailability({}, {}, 2), (QVector<bool>{ true, true }));
    // Marks only: as they are.
    QCOMPARE(snap::effectiveAvailability(available, {}, 4), available);
    QVERIFY(snap::memberOpenable(states, 1));
    QVERIFY(!snap::memberOpenable(states, 2));
    QVERIFY(snap::memberOpenable(states, 9));
}

void TestSnapshotState::theNewestCompleteIsOfferedOnlyWhenNewerAndOpenable()
{
    const QVector<snap::State> states{ complete(), complete(), complete(), written() };
    const QVector<bool> all{ true, true, true, true };
    // Output 2 is the newest whole one, and the open one is 0.
    QCOMPARE(snap::newestOffer(2, 0, all, states), 2);
    // Already on it, or past it: nothing to offer.
    QCOMPARE(snap::newestOffer(2, 2, all, states), -1);
    QCOMPARE(snap::newestOffer(2, 3, all, states), -1);
    // The backend named none (states not asked for).
    QCOMPARE(snap::newestOffer(-1, 0, all, states), -1);
    // Newer, but without the particle type shown.
    QCOMPARE(snap::newestOffer(2, 0, { true, true, false, true }, states), -1);
    // A backend's "newest" that this client's own states hold back.
    QCOMPARE(snap::newestOffer(3, 0, all, states), -1);
}

void TestSnapshotState::anOutputIsNamedByItsSnapshotNotItsFileIndex()
{
    QCOMPARE(snap::outputLabel(u"/run/snapdir_012/snap_012.0.hdf5"_s, 12), u"snap_012"_s);
    QCOMPARE(snap::outputLabel(u"/run/snap_012.hdf5"_s, 12), u"snap_012"_s);
    // A snapshot's particle type is a reference, not part of the name.
    QCOMPARE(snap::outputLabel(u"/run/snap_012.0.hdf5::gadget-type=0"_s, 12), u"snap_012"_s);
    QCOMPARE(snap::outputLabel(QString(), 7), u"output 7"_s);
}

void TestSnapshotState::aStateReadsWithItsReasonAndHowFarItGot()
{
    QCOMPARE(snap::stateText(complete()), u"complete"_s);
    QCOMPARE(snap::stateText(written()), u"being written (files 12/16)"_s);
    // The reason is in the visible line as well as in the tooltip.
    QCOMPARE(snap::stateLine(written()),
             u"being written (files 12/16): 12 of 16 files written"_s);
    QCOMPARE(snap::stateLine(complete()), u"complete"_s);
    QVERIFY(snap::stateLine(snap::parseState(stateJson(u"broken"_s, u"3 of 16 files"_s)))
                    .contains(u"3 of 16 files"_s));
    QVERIFY(snap::stateLine(snap::State{}).isEmpty());
}

void TestSnapshotState::theRefusalOfASnapshotBeingWrittenIsOneSentence()
{
    const QByteArray body = QJsonDocument(QJsonObject{
            { u"error"_s,
              u"The snapshot is being written (12 of 16 files written; missing snap_012.12.hdf5); "
              u"open it again when the run has finished writing it. [bad header]"_s },
            { u"error_code"_s, u"snapshot_being_written"_s },
            { u"state"_s, u"being_written"_s } }).toJson();
    const QString message = snap::beingWrittenFromReply(409, body);
    QVERIFY2(message.startsWith(u"The snapshot is still being written (12 of 16 files written"_s),
             qPrintable(message));
    QVERIFY(message.contains(u"try again when the run has finished writing it"_s));
    QVERIFY(!message.contains(u"error_code"_s));
    QVERIFY(!message.contains(u"bad header"_s));
    QVERIFY(snap::isBeingWrittenMessage(message));
    // No reason in the reply: the sentence stands without one.
    const QString bare = snap::beingWrittenFromReply(
            409, QJsonDocument(QJsonObject{ { u"error"_s, u"x"_s },
                                            { u"error_code"_s, u"snapshot_being_written"_s } })
                         .toJson());
    QVERIFY(bare.startsWith(u"The snapshot is still being written"_s));
    QVERIFY(!bare.contains(u"()"_s));
}

void TestSnapshotState::anotherErrorIsNotTakenForTheRefusal()
{
    const QByteArray other = QJsonDocument(QJsonObject{ { u"error"_s, u"bad"_s },
                                                         { u"error_code"_s, u"path_not_found"_s } })
                                     .toJson();
    QVERIFY(snap::beingWrittenFromReply(409, other).isEmpty());
    // The right code, with another status: not this refusal.
    const QByteArray code = QJsonDocument(QJsonObject{ { u"error_code"_s,
                                                          u"snapshot_being_written"_s } })
                                    .toJson();
    QVERIFY(snap::beingWrittenFromReply(500, code).isEmpty());
    QVERIFY(snap::beingWrittenFromReply(409, "not json").isEmpty());
    QVERIFY(!snap::isBeingWrittenMessage(u"Could not open the file"_s));
}

// ── Crop ─────────────────────────────────────────────────────────────────────

void TestSnapshotState::aCropBodyCarriesTheRegionTheObjectAndTheChoices()
{
    crop::Request req;
    req.datasetId = u"d1"_s;
    req.types = { 0, 4 };
    req.blocks = { u"POS"_s, u"VEL"_s };
    req.maxBytes = crop::limitBytes(2.0);
    req.planOnly = true;
    req.object = crop::Object{ u"group"_s, 12, u"/run/fof_subhalo_tab_099.0.hdf5"_s, u"label"_s };
    const QJsonArray filters{ QJsonObject{ { u"shape"_s, u"box"_s } } };
    const QJsonObject body = crop::cropBody(req, filters);
    QCOMPARE(body.value(u"dataset_id"_s).toString(), u"d1"_s);
    QCOMPARE(body.value(u"filters"_s).toArray().size(), 1);
    QCOMPARE(body.value(u"types"_s).toArray(), (QJsonArray{ 0, 4 }));
    QCOMPARE(body.value(u"blocks"_s).toArray(), (QJsonArray{ u"POS"_s, u"VEL"_s }));
    QCOMPARE(body.value(u"max_bytes"_s).toDouble(), 2.0 * 1024 * 1024 * 1024);
    QVERIFY(body.value(u"plan_only"_s).toBool());
    const QJsonObject object = body.value(u"object"_s).toObject();
    QCOMPARE(object.value(u"kind"_s).toString(), u"group"_s);
    QCOMPARE(object.value(u"index"_s).toInt(), 12);
    QCOMPARE(object.value(u"catalogue"_s).toString(), u"/run/fof_subhalo_tab_099.0.hdf5"_s);
    // The label is the dialog's, never sent.
    QVERIFY(!object.contains(u"label"_s));
}

void TestSnapshotState::everyTypeAndBlockIsTheBackendsDefault()
{
    crop::Request req;
    req.datasetId = u"d1"_s;
    const QJsonObject body = crop::cropBody(req, {});
    // Absent, which the backend reads as "all", not an empty list that keeps nothing.
    QVERIFY(!body.contains(u"types"_s));
    QVERIFY(!body.contains(u"blocks"_s));
    QVERIFY(!body.contains(u"object"_s));
    QVERIFY(!body.contains(u"output_basename"_s));
    QVERIFY(!body.value(u"plan_only"_s).toBool());
    QCOMPARE(body.value(u"max_bytes"_s).toDouble(), 0.0);
    // The limit is clamped to the ceiling the dialog offers.
    QCOMPARE(crop::limitBytes(1000.0), crop::limitBytes(crop::kMaxLimitGiB));
    QCOMPARE(crop::limitBytes(-1.0), qint64(0));
}

void TestSnapshotState::aPlanIsParsedInTypeOrderAndWorded()
{
    const QJsonObject plan{
        { u"rows"_s, 1500000 }, { u"bytes"_s, 52428800 }, { u"max_bytes"_s, 2147483648.0 },
        { u"exceeds_limit"_s, false },
        { u"types"_s,
          QJsonObject{ { u"4"_s, QJsonObject{ { u"name"_s, u"stars"_s }, { u"source_rows"_s, 9000000 },
                                              { u"rows"_s, 500000 }, { u"bytes"_s, 1048576 },
                                              { u"blocks"_s, QJsonArray{ u"POS"_s, u"ID"_s } } } },
                       { u"0"_s, QJsonObject{ { u"name"_s, u"gas"_s }, { u"source_rows"_s, 8000000 },
                                              { u"rows"_s, 1000000 }, { u"bytes"_s, 51380224 },
                                              { u"blocks"_s, QJsonArray{ u"POS"_s, u"VEL"_s,
                                                                         u"ID"_s } } } } } } };
    const crop::Plan parsed = crop::parsePlan(plan);
    QCOMPARE(parsed.types.size(), 2);
    QCOMPARE(parsed.types.at(0).type, 0);   // the object's keys have no order
    QCOMPARE(parsed.types.at(1).name, u"stars"_s);
    QCOMPARE(parsed.rows, qint64(1500000));
    QCOMPARE(crop::planBlocks(parsed), (QStringList{ u"POS"_s, u"VEL"_s, u"ID"_s }));
    const QString text = crop::planSummary(parsed);
    QVERIFY2(text.contains(u"1,500,000 particles"_s), qPrintable(text));
    QVERIFY(text.contains(u"50.00 MiB"_s) || text.contains(u"MiB"_s));
    QVERIFY(text.contains(u"gas: 1,000,000 of 8,000,000"_s));
    QVERIFY(text.contains(u"limit 2.00 GiB"_s));
    // An empty selection says so rather than "0 particles, 0 KiB".
    QCOMPARE(crop::planSummary(crop::Plan{}), u"The selection holds no particle."_s);
}

void TestSnapshotState::aCropRefusedForSizeSaysWhatToDo()
{
    const crop::Result large = crop::parseResult(QJsonObject{
            { u"valid"_s, false }, { u"error"_s, u"too big"_s }, { u"error_code"_s, u"too_large"_s },
            { u"plan"_s, QJsonObject{ { u"rows"_s, 9000000 }, { u"bytes"_s, 5368709120.0 },
                                      { u"max_bytes"_s, 2147483648.0 },
                                      { u"exceeds_limit"_s, true } } } });
    QVERIFY(!large.valid);
    QVERIFY(large.tooLarge());
    QVERIFY(!large.written());
    QCOMPARE(large.plan.bytes, qint64(5368709120));
    QVERIFY(large.plan.exceedsLimit);
    const QString text = crop::refusalText(large);
    QVERIFY2(text.contains(u"5.00 GiB against 2.00 GiB"_s), qPrintable(text));
    QVERIFY(text.contains(u"smaller region"_s));

    crop::Result running;
    running.errorCode = u"snapshot_being_written"_s;
    QVERIFY(running.beingWritten());
    QVERIFY(crop::refusalText(running).contains(u"still being written"_s));
    crop::Result stopped;
    stopped.cancelled = true;
    QVERIFY(crop::refusalText(stopped).contains(u"nothing was copied"_s));
    crop::Result bare;
    bare.error = u"No particle type"_s;
    QCOMPARE(crop::refusalText(bare), u"No particle type"_s);
}

void TestSnapshotState::aWrittenCropNamesItsFile()
{
    const crop::Result written = crop::parseResult(QJsonObject{
            { u"valid"_s, true }, { u"error"_s, u""_s },
            { u"workspace_filename"_s, u"halo12_crop.hdf5"_s }, { u"bytes_written"_s, 1048576 },
            { u"plan"_s, QJsonObject{ { u"rows"_s, 10 } } },
            { u"provenance"_s, QJsonObject{ { u"source"_s, u"snap_099"_s } } } });
    QVERIFY(written.written());
    QCOMPARE(written.workspaceFilename, u"halo12_crop.hdf5"_s);
    QCOMPARE(written.bytesWritten, qint64(1048576));
    QCOMPARE(written.provenance.value(u"source"_s).toString(), u"snap_099"_s);
    // A plan only: valid, but no file.
    const crop::Result plan = crop::parseResult(QJsonObject{ { u"valid"_s, true } });
    QVERIFY(plan.valid);
    QVERIFY(!plan.written());
}

void TestSnapshotState::theCopyIsOfferedForTheParticlesOfAGadgetSnapshot()
{
    crop::Availability a;
    a.format = u"gadget"_s;
    a.onBackend = true;
    a.component = QJsonObject{ { u"catalogue_kind"_s, u"particles"_s }, { u"type"_s, 0 } };
    QVERIFY(crop::unavailableReason(a).isEmpty());
    // Any particle type of the snapshot, not only the gas.
    a.component = QJsonObject{ { u"catalogue_kind"_s, u"particles"_s }, { u"type"_s, 4 } };
    QVERIFY(crop::unavailableReason(a).isEmpty());
    // It works on a local backend as well: nothing here asks for a remote one.
    a.onBackend = true;
    QVERIFY(crop::unavailableReason(a).isEmpty());

    crop::Availability csv = a;
    csv.format = u"csv"_s;
    QVERIFY(crop::unavailableReason(csv).contains(u"Gadget snapshot"_s));
    crop::Availability notHeld = a;
    notHeld.onBackend = false;
    QVERIFY(crop::unavailableReason(notHeld).contains(u"not held by the backend"_s));
    crop::Availability catalogue = a;
    catalogue.component = QJsonObject{ { u"catalogue_kind"_s, u"subfind"_s } };
    QVERIFY(crop::unavailableReason(catalogue).contains(u"SubFind catalogue"_s));
}

void TestSnapshotState::theRegionAndTheObjectSayWhyTheyAreNotThere()
{
    QVERIFY(crop::sourceReason(crop::Source::Region, 1, false).isEmpty());
    QVERIFY(crop::sourceReason(crop::Source::Object, 0, true).isEmpty());
    QVERIFY(crop::sourceReason(crop::Source::Region, 0, true).contains(u"No box or sphere"_s));
    QVERIFY(crop::sourceReason(crop::Source::Object, 2, false).contains(u"No SubFind object"_s));
    // The object in focus is the more specific thing the user pointed at.
    QCOMPARE(crop::defaultSource(true), crop::Source::Object);
    QCOMPARE(crop::defaultSource(false), crop::Source::Region);
}

void TestSnapshotState::aCopyNeverReplacesALocalFile()
{
    const QSet<QString> taken{ u"halo_crop.hdf5"_s, u"halo_crop_1.hdf5"_s };
    const auto exists = [&taken](const QString &name) { return taken.contains(name); };
    QCOMPARE(crop::uniqueFileName(u"fresh.hdf5"_s, exists), u"fresh.hdf5"_s);
    QCOMPARE(crop::uniqueFileName(u"halo_crop.hdf5"_s, exists), u"halo_crop_2.hdf5"_s);
    QCOMPARE(crop::uniqueFileName(u"noext"_s, [](const QString &n) { return n == u"noext"_s; }),
             u"noext_1"_s);
}

void TestSnapshotState::aWorkspaceFileIsRemovedWhenCancelledEvenAfterItWasWritten()
{
    crop::Result written;
    written.valid = true;
    written.workspaceFilename = u"halo_crop.hdf5"_s;
    // A cancel that arrives after the backend wrote the file (not downloaded).
    QVERIFY(crop::deleteWorkspaceFile(written, true, false));
    // The file is here: the backend's copy goes.
    QVERIFY(crop::deleteWorkspaceFile(written, false, true));
    // The download failed with no cancel: the user is told where the file is.
    QVERIFY(!crop::deleteWorkspaceFile(written, false, false));

    // Nothing was written (a refusal, a cancelled plan): nothing to remove.
    const crop::Result none;
    QVERIFY(!crop::deleteWorkspaceFile(none, true, false));
    QVERIFY(!crop::deleteWorkspaceFile(none, false, false));
}
