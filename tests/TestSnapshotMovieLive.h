#ifndef TestSnapshotMovieLive_h
#define TestSnapshotMovieLive_h

#include <QObject>

// A simulation movie against a live backend (issue #395): skipped without
// VISIVO_MOVIE_E2E_URL, _TOKEN and _DIR (a synthetic run, made with
// backend/scripts/generate_demo_data.py: six snapshots of a clump moving 8 units
// an output through a periodic box, and a SubFind catalogue of the first four).
class TestSnapshotMovieLive : public QObject
{
    Q_OBJECT

private slots:
    void aRunIsFilmedFollowingItsObject();
    void aCancelledRunStopsAtOnce();
};

#endif // TestSnapshotMovieLive_h
