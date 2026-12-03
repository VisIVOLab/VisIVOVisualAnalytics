#ifndef ParticleSmooth_h
#define ParticleSmooth_h

// ParticleSmooth.h
// SPH-smoothed slices and gridded cubes of a gas table (issue #599), and the
// particles' velocity gridded for the velocity viewer (issue #34), as
// POST /v1/tasks/particle_smooth_slice, /particle_smooth_cube and
// /particle_velocity_field (and their plan routes, /v1/particle_smooth/{slice,cube}/plan
// and /v1/particle_velocity_field/plan) take and answer them:
// the request fields, the plan and the result parsed, the plane of the
// camera, the box a spatial selection describes, whether a window offers the
// product at all, and the words the dialog shows. The dataset and the filters
// come from the tabular query body BackendClient builds, as for the profiles
// (ParticleProfiles.h); these functions add the rest. The interpolation is the
// backend's (app/particle_smooth.py). Header-only and free of widgets so the
// unit tests reach it.

#include "ByteSize.h"
#include "gui/SubfindTargetFraming.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QVector>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

namespace visivo::smooth {

using Vec3 = std::array<double, 3>;
/// lo.x, lo.y, lo.z, hi.x, hi.y, hi.z
using Bounds = std::array<double, 6>;

/// ``Velocity``: vx, vy, vz on a grid over a box, one four-axis FITS the
/// velocity viewer opens (streamlines, arrows); the box and resolution are a cube's.
enum class Kind { Slice, Cube, Velocity };
enum class PlaneMode { AxisX, AxisY, AxisZ, Camera };
enum class Weighting { Volume, Mass };
/// How the box wraps: the dataset's own (a periodic snapshot states it), none,
/// or a length the user gives.
enum class PeriodMode { Dataset, None, Length };

/// The default number of voxels the backend allows (2^26), as millions in the
/// dialog's limit box: 64 Mi voxels.
inline constexpr int kDefaultMillionVoxels = 64;
/// The backend's hard ceiling (2^30), in the same unit.
inline constexpr int kMaxMillionVoxels = 1024;

/// The SPH kernels the backend draws and samples with (app/particle_raytrace.py,
/// SPH_KERNELS): the name a request carries and what the dialogs call it. One list for
/// the smoothed slice/cube dialog and the projected map's panel.
struct SphKernel
{
    const char *id;
    const char *label;
};
inline constexpr std::array<SphKernel, 3> kSphKernels{ { { "m4", "Cubic spline (M4)" },
                                                          { "wendland_c4", "Wendland C4" },
                                                          { "wendland_c6", "Wendland C6" } } };
/// The kernel a request names when it names none: the backend's for a table sized by smoothing lengths.
inline constexpr const char *kDefaultSphKernel = "m4";

/// ``name`` when it is one of kSphKernels, else the default ("auto", the Gaussian, a typo).
inline QString sphKernelOrDefault(const QString &name)
{
    for (const SphKernel &k : kSphKernels)
        if (name == QLatin1String(k.id))
            return name;
    return QLatin1String(kDefaultSphKernel);
}

/// "auto" in a ray-traced request: the kernel the run states (its parameters or compile options),
/// else the cubic spline, assumed (a snapshot's header carries no kernel).
inline constexpr const char *kAutoSphKernel = "auto";

/// ``name`` when it is one of kSphKernels, else "auto": what the ray-traced panel and the splat
/// widths send, so the backend can use the kernel the snapshot states (a typo, the Gaussian: auto).
inline QString sphKernelOrAuto(const QString &name)
{
    for (const SphKernel &k : kSphKernels)
        if (name == QLatin1String(k.id))
            return name;
    return QLatin1String(kAutoSphKernel);
}

struct Request
{
    Kind kind{ Kind::Slice };
    QString field;
    /// The three position columns the scene draws; empty: the backend's x, y, z.
    QStringList positionFields;
    QString kernel{ QStringLiteral("m4") };   ///< "m4", "wendland_c4" or "wendland_c6"
    double kernelScale{ 1.0 };
    Weighting weighting{ Weighting::Volume };
    bool normalise{ true };                   ///< Shepard; a mass weighting always is
    PeriodMode periodMode{ PeriodMode::Dataset };
    double period{ 0.0 };
    int millionVoxels{ kDefaultMillionVoxels };

    // A slice: the middle of the image, the plane, the window and its pixels.
    PlaneMode planeMode{ PlaneMode::AxisZ };
    Vec3 centre{ 0.0, 0.0, 0.0 };
    Vec3 normal{ 0.0, 0.0, 1.0 };   ///< a camera plane: towards the viewer
    Vec3 up{ 0.0, 1.0, 0.0 };       ///< a camera plane: the image's +y
    double width{ 1.0 };
    double height{ 1.0 };
    int pixels{ 1024 };

    // A cube: the box, in the table's units, and the voxels along its longest side.
    Vec3 lo{ 0.0, 0.0, 0.0 };
    Vec3 hi{ 1.0, 1.0, 1.0 };
    int resolution{ 128 };

    // A velocity field: subtract the mean velocity of the particles in the box.
    bool subtractBulk{ false };
};

inline QJsonArray vecJson(const Vec3 &v)
{
    return QJsonArray{ v[0], v[1], v[2] };
}

inline QString axisName(PlaneMode mode)
{
    switch (mode) {
    case PlaneMode::AxisX:
        return QStringLiteral("x");
    case PlaneMode::AxisY:
        return QStringLiteral("y");
    case PlaneMode::AxisZ:
        return QStringLiteral("z");
    case PlaneMode::Camera:
        break;
    }
    return {};
}

/// The plane of a slice as the request names it: an axis-aligned plane by its
/// axis (the centre's coordinate along it places the plane), any other by its
/// normal and up.
inline QJsonObject planeJson(const Request &req)
{
    QJsonObject plane{ { QStringLiteral("centre"), vecJson(req.centre) } };
    if (req.planeMode == PlaneMode::Camera) {
        plane.insert(QStringLiteral("normal"), vecJson(req.normal));
        plane.insert(QStringLiteral("up"), vecJson(req.up));
    } else {
        plane.insert(QStringLiteral("axis"), axisName(req.planeMode));
    }
    return plane;
}

/// Adds what a smoothing request holds besides the dataset and the filters
/// (@p body is the tabular query body BackendClient builds). The same body
/// goes to the plan route and to the task route.
inline void addSmoothFields(QJsonObject &body, const Request &req)
{
    // Not part of this request: a page of rows.
    body.remove(QStringLiteral("limit"));
    body.remove(QStringLiteral("offset"));
    body.remove(QStringLiteral("fields"));
    const bool velocity = req.kind == Kind::Velocity;
    // A velocity field takes the table's vx, vy, vz: no quantity to name.
    if (!velocity)
        body.insert(QStringLiteral("field"), req.field);
    if (req.positionFields.size() == 3)
        body.insert(QStringLiteral("position_fields"),
                    QJsonArray::fromStringList(req.positionFields));
    body.insert(QStringLiteral("kernel"), req.kernel);
    body.insert(QStringLiteral("kernel_scale"), req.kernelScale);
    const bool mass = req.weighting == Weighting::Mass;
    body.insert(QStringLiteral("weighting"), mass ? QStringLiteral("mass") : QStringLiteral("volume"));
    // The mass-weighted mean is always normalised: the backend refuses a
    // request that says otherwise, so none is sent.
    // A velocity field is always normalised too, and has the same refusal.
    if (!mass && !velocity)
        body.insert(QStringLiteral("normalise"), req.normalise);
    // No period: the dataset's own box, where it states one.
    if (req.periodMode == PeriodMode::None)
        body.insert(QStringLiteral("period"), 0.0);
    else if (req.periodMode == PeriodMode::Length)
        body.insert(QStringLiteral("period"), req.period);
    body.insert(QStringLiteral("max_voxels"),
                static_cast<double>(std::clamp(req.millionVoxels, 1, kMaxMillionVoxels))
                        * 1024.0 * 1024.0);
    if (req.kind == Kind::Slice) {
        body.insert(QStringLiteral("plane"), planeJson(req));
        body.insert(QStringLiteral("width"), req.width);
        body.insert(QStringLiteral("height"), req.height);
        body.insert(QStringLiteral("pixels"), req.pixels);
    } else {
        body.insert(QStringLiteral("lo"), vecJson(req.lo));
        body.insert(QStringLiteral("hi"), vecJson(req.hi));
        body.insert(QStringLiteral("resolution"), req.resolution);
        if (velocity && req.subtractBulk)
            body.insert(QStringLiteral("subtract_bulk"), true);
    }
}

/// The route of the task, and of its plan, for a kind.
inline QString taskRoute(Kind kind)
{
    switch (kind) {
    case Kind::Slice:
        return QStringLiteral("/v1/tasks/particle_smooth_slice");
    case Kind::Cube:
        return QStringLiteral("/v1/tasks/particle_smooth_cube");
    case Kind::Velocity:
        break;
    }
    return QStringLiteral("/v1/tasks/particle_velocity_field");
}

inline QString planRoute(Kind kind)
{
    switch (kind) {
    case Kind::Slice:
        return QStringLiteral("/v1/particle_smooth/slice/plan");
    case Kind::Cube:
        return QStringLiteral("/v1/particle_smooth/cube/plan");
    case Kind::Velocity:
        break;
    }
    return QStringLiteral("/v1/particle_velocity_field/plan");
}

// ── The plane of a camera ───────────────────────────────────────────────────

/// What a camera looks at, as a slice's plane: through its focal point, the
/// normal towards the viewer (the negated direction of projection), the
/// image's up the camera's, and a window as big as the view is at the focal
/// point (square: the view's aspect ratio is not known here).
struct CameraPlane
{
    Vec3 centre{ 0.0, 0.0, 0.0 };
    Vec3 normal{ 0.0, 0.0, 1.0 };
    Vec3 up{ 0.0, 1.0, 0.0 };
    double size{ 1.0 };   ///< the window's height, in table units
};

inline std::optional<CameraPlane> cameraPlane(const visivo::framing::Camera &camera)
{
    CameraPlane plane;
    Vec3 toViewer{ camera.position[0] - camera.focal[0], camera.position[1] - camera.focal[1],
                   camera.position[2] - camera.focal[2] };
    const double distance =
            std::sqrt(toViewer[0] * toViewer[0] + toViewer[1] * toViewer[1] + toViewer[2] * toViewer[2]);
    if (!(distance > 0.0) || !std::isfinite(distance))
        return std::nullopt;
    for (std::size_t i = 0; i < 3; ++i)
        plane.normal[i] = toViewer[i] / distance;
    plane.centre = camera.focal;
    plane.up = camera.viewUp;
    plane.size = camera.parallel
            ? 2.0 * camera.parallelScale
            : 2.0 * distance * std::tan(camera.viewAngle * 0.5 * 3.14159265358979323846 / 180.0);
    if (!(plane.size > 0.0) || !std::isfinite(plane.size))
        return std::nullopt;
    return plane;
}

inline std::optional<CameraPlane> cameraPlane(const QJsonObject &camera)
{
    const std::optional<visivo::framing::Camera> view = visivo::framing::cameraFromJson(camera);
    return view ? cameraPlane(*view) : std::nullopt;
}

// ── Replies that outlive the form ───────────────────────────────────────────

/// A reply from the backend or the view may arrive after the form it was asked
/// for has changed (another plane, another centre), and two asks may finish
/// out of order. Each ask takes a ticket; any edit that makes an earlier ask
/// obsolete invalidates the tickets given so far; a reply is used only when
/// its ticket is still the latest.
class ReplyTicket
{
public:
    /// A new ask: the ticket its reply must come back with.
    unsigned begin() { return ++m_latest; }
    /// The form changed under the asks in flight: their replies are not wanted.
    void invalidate() { ++m_latest; }
    bool current(unsigned ticket) const { return ticket == m_latest; }

private:
    unsigned m_latest{ 0 };
};

// ── The box of a spatial selection ──────────────────────────────────────────

/// The bounding box of the spatial filters (box and sphere regions) among
/// @p filters, where they all hold: the intersection of their boxes. Nothing
/// when there is no spatial filter, or when they do not overlap. Written for
/// any filter type with BackendTabularFilter's members: BackendClient.h
/// includes this header, so it cannot name that type here.
template<class Filter>
std::optional<Bounds> selectionBounds(const std::vector<Filter> &filters)
{
    std::optional<Bounds> out;
    for (const Filter &f : filters) {
        if (!f.isSpatial())
            continue;
        Bounds b{};
        for (std::size_t i = 0; i < 3; ++i) {
            if (f.shape == QStringLiteral("sphere")) {
                b[i] = f.centre[i] - f.radius;
                b[3 + i] = f.centre[i] + f.radius;
            } else {
                b[i] = std::min(f.minimum[i], f.maximum[i]);
                b[3 + i] = std::max(f.minimum[i], f.maximum[i]);
            }
        }
        if (!out) {
            out = b;
            continue;
        }
        for (std::size_t i = 0; i < 3; ++i) {
            (*out)[i] = std::max((*out)[i], b[i]);
            (*out)[3 + i] = std::min((*out)[3 + i], b[3 + i]);
        }
    }
    if (out)
        for (std::size_t i = 0; i < 3; ++i)
            if (!((*out)[i] < (*out)[3 + i]))
                return std::nullopt;
    return out;
}

inline Vec3 boundsCentre(const Bounds &b)
{
    return { 0.5 * (b[0] + b[3]), 0.5 * (b[1] + b[4]), 0.5 * (b[2] + b[5]) };
}

/// The box of the same size as @p current (a box already in the form), centred
/// on @p centre; none when @p current has no positive size to keep.
inline std::optional<Bounds> boxAround(const Vec3 &centre, const Bounds &current)
{
    Bounds out{};
    for (std::size_t i = 0; i < 3; ++i) {
        const double half = 0.5 * (current[3 + i] - current[i]);
        if (!std::isfinite(half) || !(half > 0.0) || !std::isfinite(centre[i]))
            return std::nullopt;
        out[i] = centre[i] - half;
        out[3 + i] = centre[i] + half;
    }
    return out;
}

/// Whether @p b has a positive extent along every axis and finite numbers.
inline bool usableBounds(const Bounds &b)
{
    for (std::size_t i = 0; i < 3; ++i)
        if (!std::isfinite(b[i]) || !std::isfinite(b[3 + i]) || !(b[i] < b[3 + i]))
            return false;
    return true;
}

// ── Whether a window offers the product ─────────────────────────────────────

/// What the window knows of the table that decides it.
struct Availability
{
    bool particleTable{ false };    ///< a simulation's particles, not a catalogue of objects
    bool cartesian{ false };        ///< positions are x/y/z columns
    bool onBackend{ false };        ///< the rows are a dataset the backend holds
    bool openedOnBackend{ true };   ///< the backend can be reached to open the product
    /// A snapshot's component description (the dataset's "component"), empty for a plain table.
    QJsonObject component;
    QStringList columns;            ///< every column name of the table
};

/// Whether the column names hold a smoothing length (the names the backend
/// looks for: hsml, SmoothingLength, smoothing_length).
inline bool hasSmoothingColumn(const QStringList &columns)
{
    for (const QString &c : columns) {
        const QString k = c.trimmed().toLower();
        if (k == QStringLiteral("hsml") || k == QStringLiteral("smoothinglength")
            || k == QStringLiteral("smoothing_length"))
            return true;
    }
    return false;
}

/// The suffix of a length box, from the unit the table states for its
/// positions ("kpc/h comoving"): every box of the form (centre, window, box
/// corners, period) is in that unit, because the backend takes table units and
/// writes the image's own axes in physical kpc. The usual short form for a
/// comoving length, "ckpc/h"; a unit the table states otherwise is kept; ""
/// for a table that states none.
inline QString lengthSuffix(const QString &unit)
{
    const QString u = unit.trimmed();
    const QString comoving = QStringLiteral(" comoving");
    if (u.endsWith(comoving))
        return QStringLiteral("c") + u.left(u.size() - comoving.size()).trimmed();
    return u;
}

/// Empty when the entry is offered, otherwise why it is not (shown by the
/// entry's tip, status tip and the message of a click on it). A snapshot's component must be gas (Gadget's type 0)
/// with a smoothing length; a plain table of particles is offered either way,
/// the backend estimating the lengths of one that has none from the distance
/// to the 32nd neighbour, as the projected maps do.
inline QString unavailableReason(const Availability &a)
{
    if (!a.particleTable || !a.cartesian)
        return QStringLiteral("Smoothed slices and cubes need a simulation's particles with "
                              "x, y and z positions.");
    if (!a.onBackend)
        return QStringLiteral("The particles are not held by the backend: open the snapshot "
                              "again to smooth them.");
    if (!a.component.isEmpty()) {
        if (a.component.value(QStringLiteral("catalogue_kind")).toString()
            == QStringLiteral("subfind"))
            return QStringLiteral("A SubFind catalogue lists objects, not gas particles.");
        const QJsonValue type = a.component.value(QStringLiteral("type"));
        if (type.isDouble() && type.toInt() != 0)
            return QStringLiteral("Only the gas particles have a smoothing length: open the "
                                  "gas component of the snapshot.");
        if (!hasSmoothingColumn(a.columns))
            return QStringLiteral("This component has no smoothing length (hsml) to smooth with.");
    }
    return {};
}

/// Whether the column names hold the three velocity components (vx, vy, vz).
inline bool hasVelocityColumns(const QStringList &columns)
{
    // The backend's own names, exactly: it reads these columns by name.
    return columns.contains(QStringLiteral("vx")) && columns.contains(QStringLiteral("vy"))
            && columns.contains(QStringLiteral("vz"));
}

/// Empty when the velocity field is offered, otherwise why not. Any particle
/// type with velocities: the backend takes the smoothing lengths from the
/// table's column, or estimates them from the neighbours of a loaded table,
/// and says so when it can do neither (dark matter of a snapshot read from
/// the files has no column).
inline QString velocityUnavailableReason(const Availability &a)
{
    if (!a.particleTable || !a.cartesian)
        return QStringLiteral("A velocity field needs a simulation's particles with x, y and z "
                              "positions.");
    if (!a.onBackend)
        return QStringLiteral("The particles are not held by the backend: open the snapshot "
                              "again to grid their velocities.");
    if (a.component.value(QStringLiteral("catalogue_kind")).toString()
        == QStringLiteral("subfind"))
        return QStringLiteral("A SubFind catalogue lists objects, not particles with velocities.");
    if (!hasVelocityColumns(a.columns))
        return QStringLiteral("These particles have no velocity columns (vx, vy, vz).");
    // A snapshot component read from the files without a smoothing length (dark
    // matter, stars) cannot be gridded: the backend estimates lengths only for a
    // table it holds in memory.
    if (!a.component.isEmpty() && !hasSmoothingColumn(a.columns))
        return QStringLiteral("This component has no smoothing length (hsml) to grid the "
                              "velocity with: only the gas of a snapshot has one. A plain "
                              "table of particles (a VBT or an IPAC file) gets it estimated "
                              "from the neighbours.");
    return {};
}

// ── The plan ────────────────────────────────────────────────────────────────

/// What the backend would make (the answer of a plan route).
struct Plan
{
    bool valid{ false };
    QString error;
    QVector<int> shape;
    qint64 voxels{ 0 };
    qint64 bytes{ 0 };
    qint64 peakMemoryBytes{ 0 };
    int passes{ 1 };
    bool fits{ true };
    QString reason;   ///< why it does not fit, "" when it does
    qint64 maxVoxels{ 0 };
};

inline Plan parsePlan(const QJsonObject &reply)
{
    Plan plan;
    plan.error = reply.value(QStringLiteral("error")).toString();
    const QJsonObject p = reply.value(QStringLiteral("plan")).toObject();
    for (const QJsonValue &v : p.value(QStringLiteral("shape")).toArray())
        plan.shape.append(v.toInt());
    const auto count = [&p](const char *key) {
        return static_cast<qint64>(p.value(QLatin1String(key)).toDouble());
    };
    plan.voxels = count("voxels");
    plan.bytes = count("bytes_estimate");
    plan.peakMemoryBytes = count("peak_memory_bytes_estimate");
    plan.maxVoxels = count("max_voxels");
    plan.passes = p.value(QStringLiteral("passes")).toInt(1);
    plan.fits = p.value(QStringLiteral("fits")).toBool(true);
    plan.reason = p.value(QStringLiteral("reason")).toString();
    plan.valid = reply.value(QStringLiteral("valid")).toBool(false) && plan.shape.size() == 3
            && plan.voxels > 0;
    return plan;
}

/// A reply the plan route could not give (no connection, an older backend
/// without the route): an invalid plan that says why.
inline Plan failedPlan(const QString &error)
{
    Plan plan;
    plan.error = error;
    return plan;
}

/// The plan as one short rich-text paragraph for the dialog: the grid, the
/// memory and the passes, or why it is refused.
inline QString planSummary(Kind kind, const Plan &plan)
{
    if (!plan.valid)
        return QStringLiteral("<b>Grid:</b> %1")
                .arg((plan.error.isEmpty() ? QStringLiteral("no plan") : plan.error).toHtmlEscaped());
    const QString grid = kind == Kind::Slice
            ? QStringLiteral("%1 × %2 pixels").arg(plan.shape.value(0)).arg(plan.shape.value(1))
            : QStringLiteral("%1 × %2 × %3 voxels")
                      .arg(plan.shape.value(0)).arg(plan.shape.value(1)).arg(plan.shape.value(2));
    const bool velocity = kind == Kind::Velocity;
    QString text = QStringLiteral("<b>Grid:</b> %1%2 (%3 values, %4 on disk)")
                           .arg(grid, velocity ? QStringLiteral(" × 3 components") : QString(),
                                QLocale().toString(plan.voxels * (velocity ? 3 : 1)),
                                visivo::formatBytes(plan.bytes));
    // The three components are made one after the other, each from its own read of the particles.
    if (kind != Kind::Slice)
        text += QStringLiteral("<br><b>Passes over the particles:</b> %1 &nbsp; "
                               "<b>Peak memory:</b> %2")
                        .arg(plan.passes * (velocity ? 3 : 1))
                        .arg(visivo::formatBytes(plan.peakMemoryBytes));
    if (!plan.fits)
        text += QStringLiteral("<br><b>Too large:</b> %1").arg(plan.reason.toHtmlEscaped());
    return text;
}

// ── What a click on Make does ───────────────────────────────────────────────

/// What the dialog does when Make is clicked. A click is never dropped: the
/// edit that has just lost focus restarts the grid check at the very moment
/// the button is pressed, so the grid on screen may be a moment behind the form.
enum class RunStep
{
    Ignore,         ///< a run is already under way
    Explain,        ///< the form cannot be asked yet (the camera was not read): say so
    Run,            ///< the grid on screen is this form's and fits: go
    WaitForPlan,    ///< ask for the grid now and run when it comes back, if it fits
};

/// @p camerasReading camera reads asked and not yet answered: the form is about
/// to change under them, so the grid on screen is not its own.
inline RunStep runStepOnClick(bool running, bool formReady, bool gridIsThisForms,
                              unsigned camerasReading = 0)
{
    if (running)
        return RunStep::Ignore;
    if (!formReady)
        return RunStep::Explain;
    return gridIsThisForms && camerasReading == 0 ? RunStep::Run : RunStep::WaitForPlan;
}

/// The run a click leaves waiting for the grid, and the rules that end the wait:
///  - a camera read asked after the click, or any edit of the form, cancels it
///    at once;
///  - a camera read that fails, of either kind, cancels it;
///  - only the replies to reads asked before the click may keep it, and it goes
///    on only once every one of them has been applied and a grid computed from
///    the form they wrote has come back (a grid that arrives earlier is for the
///    old camera inputs and is waited past).
class RunGate
{
public:
    enum class Reply { NotWaiting, KeepsRun, CancelsRun };
    enum class AfterPlan { NotWaiting, Wait, Run, Refused };

    bool pending() const { return m_pending; }
    unsigned camerasReading() const { return m_inFlight; }

    /// Make was clicked and the grid is behind the form.
    void arm()
    {
        m_pending = true;
        m_awaiting = m_inFlight;
        m_askedAtClick = m_asked;
    }

    /// The user edited the form (not a camera reply).
    void edited() { m_pending = false; }
    void cancel() { m_pending = false; }

    /// A camera read is being asked. @p cancelled tells that a waiting run was
    /// ended by it. Returns the read's number, to be given back with its reply.
    unsigned readRequested(bool &cancelled)
    {
        cancelled = m_pending;
        m_pending = false;
        ++m_inFlight;
        return ++m_asked;
    }

    /// A camera read was answered (@p ok: it gave a usable view), or dropped as
    /// out of date. KeepsRun: the caller applies it without cancelling the run.
    Reply readReplied(unsigned ask, bool ok)
    {
        if (m_inFlight > 0)
            --m_inFlight;
        if (!m_pending || ask > m_askedAtClick)
            return Reply::NotWaiting;
        if (!ok) {
            m_pending = false;
            return Reply::CancelsRun;
        }
        if (m_awaiting > 0)
            --m_awaiting;
        return Reply::KeepsRun;
    }

    /// A grid came back for the form as it then was.
    AfterPlan planArrived(bool fits)
    {
        if (!m_pending)
            return AfterPlan::NotWaiting;
        if (m_awaiting > 0)
            return AfterPlan::Wait;
        m_pending = false;
        return fits ? AfterPlan::Run : AfterPlan::Refused;
    }

private:
    bool m_pending{ false };
    unsigned m_asked{ 0 };
    unsigned m_askedAtClick{ 0 };
    unsigned m_inFlight{ 0 };
    unsigned m_awaiting{ 0 };
};

/// The status line when the grid that came back for a click is refused.
inline QString refusedGridStatus(const Plan &plan)
{
    if (!plan.valid)
        return plan.error.isEmpty() ? QStringLiteral("The backend gave no grid for this form.")
                                    : plan.error;
    return QStringLiteral("Not made: the grid is too large (see above).");
}

// ── The result ──────────────────────────────────────────────────────────────

struct Result
{
    bool valid{ false };
    bool cancelled{ false };
    QString error;
    QString path;       ///< the product's file, on the node that ran the task
    QString filename;   ///< its name in the workspace
    QVector<int> shape;
    QString valueUnit;
    qint64 particles{ 0 };
    qint64 kept{ 0 };
    qint64 dropped{ 0 };
    qint64 unresolved{ 0 };
    double minimum{ std::numeric_limits<double>::quiet_NaN() };
    double maximum{ std::numeric_limits<double>::quiet_NaN() };
    /// A velocity field: the box (Mpc) that makes the viewer place the grid as it is, 0: grid units.
    double viewerBoxMpc{ 0.0 };
};

inline Result parseResult(const QJsonObject &object)
{
    Result out;
    out.error = object.value(QStringLiteral("error")).toString();
    out.path = object.value(QStringLiteral("path")).toString();
    out.filename = object.value(QStringLiteral("filename")).toString();
    for (const QJsonValue &v : object.value(QStringLiteral("shape")).toArray())
        out.shape.append(v.toInt());
    out.valueUnit = object.value(QStringLiteral("units")).toObject()
                            .value(QStringLiteral("value_unit")).toString();
    const QJsonObject s = object.value(QStringLiteral("statistics")).toObject();
    const auto count = [&s](const char *key) {
        return static_cast<qint64>(s.value(QLatin1String(key)).toDouble());
    };
    out.particles = count("particles");
    out.kept = count("kept");
    out.dropped = count("dropped");
    out.unresolved = count("unresolved");
    if (s.value(QStringLiteral("min")).isDouble())
        out.minimum = s.value(QStringLiteral("min")).toDouble();
    if (s.value(QStringLiteral("max")).isDouble())
        out.maximum = s.value(QStringLiteral("max")).toDouble();
    out.viewerBoxMpc = object.value(QStringLiteral("viewer_box_mpc")).toDouble();
    // A product with no file to open is no product.
    out.valid = object.value(QStringLiteral("valid")).toBool(false) && !out.path.isEmpty();
    if (!out.valid && out.error.isEmpty())
        out.error = QStringLiteral("The backend sent no file.");
    return out;
}

/// Why a finished run must not be opened, "" when it can: no particle's
/// kernel touched the plane or box, so every value is blank. The backend
/// refuses such a run itself; this keeps an older one from opening a blank image.
inline QString emptyProductReason(Kind kind, const Result &r)
{
    if (r.kept > 0)
        return {};
    return QStringLiteral("None of the %L1 particles reaches the %2: move its centre%3 into the "
                          "data's extent, turn periodic wrapping on, or widen the kernel scale.")
            .arg(r.particles)
            .arg(kind == Kind::Slice ? QStringLiteral("plane") : QStringLiteral("box"),
                 kind == Kind::Slice ? QString() : QStringLiteral(" or corners"));
}

/// The tip of the Shepard box: the mass-weighted mean is a ratio of two sums,
/// so the box is ticked and greyed for it, and the tip says why.
inline QString normaliseTip(bool massWeighted)
{
    if (massWeighted)
        return QStringLiteral("Always on for the mass-weighted mean: it is a ratio of two sums "
                              "(m·A·W over m·W), so it is divided by the kernel sum by "
                              "definition. Choose the volume weighting to turn it off.");
    return QStringLiteral("Removes the bias where the kernels do not add up to one, at the "
                          "edge of the gas; voxels no kernel reaches are then blank. Leave it "
                          "off to get plain sums, such as a density.");
}

/// @p text with a place to break the line after each "_" and "/": a word-wrapped
/// label cannot break inside a file name, so one long name made the dialog as wide
/// as the name (914 to 1223 pt after a run, #637). The break is a zero-width
/// space, which prints nothing.
inline QString breakableAfterSeparators(const QString &text)
{
    QString out;
    out.reserve(text.size() + 8);
    for (const QChar c : text) {
        out += c;
        if (c == QLatin1Char('_') || c == QLatin1Char('/'))
            out += QChar(0x200B);
    }
    return out;
}

/// One line for the dialog's status after a run.
inline QString resultSummary(Kind kind, const Result &r)
{
    const QString cell = kind == Kind::Slice ? QStringLiteral("pixel") : QStringLiteral("voxel");
    const QString what = kind == Kind::Slice  ? QStringLiteral("smoothed slice")
            : kind == Kind::Cube              ? QStringLiteral("smoothed cube")
                                              : QStringLiteral("velocity field");
    QString text = QStringLiteral("Made the %1 (%2): %L3 particles, %L4 reached the grid")
                           .arg(what, r.filename)
                           .arg(r.particles).arg(r.kept);
    if (r.dropped > 0)
        text += QStringLiteral(", %L1 dropped (no finite position, value or weight)").arg(r.dropped);
    text += QStringLiteral(".");
    if (r.unresolved > 0)
        text += QStringLiteral(" %L1 kernels are smaller than half a %2: the field is only "
                               "exact where kernels span a few.").arg(r.unresolved).arg(cell);
    return text;
}

}   // namespace visivo::smooth

#endif   // ParticleSmooth_h
