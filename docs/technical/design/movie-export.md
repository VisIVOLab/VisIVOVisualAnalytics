# Movie export (F3, #54)

Every movie of the client goes through one set of rules (`MoviePlan.h`), one
encoder (`MovieEncoder`) and, for what a viewer renders itself, one driver
(`MovieExporter`). User reference:
[Export Movie](../../user/reference/publication-output.md#export-movie).

## The movie paths

| Path | Where | What renders the frames | Size |
|---|---|---|---|
| Cube viewer, channel scan and camera orbit | `vtkWindowCube_Movie.cpp` | the client, from the viewer's own render window (`renderFrame`) | chosen |
| Ray-traced particles, volumes and layers | `RaytraceOutput.cpp` | the backend (`/v1/tasks/particle_render`, `/v1/tasks/volume_render`), downloaded frame by frame | chosen |

The ray-traced path already rendered on the backend, at a chosen size, with
progress and cancel; it keeps its frame pipeline and now shares the size list
(`movie::presets()`, a custom size through `MovieSizeChooser::askCustomSize`) and
the encoder. The cube path used to grab the live widget on the GUI thread under a
modal dialog, at the window's size, and to encode with a blocking `ffmpeg`; it is
the one rebuilt on `MovieExporter`.

## Pieces

- **`MoviePlan.h`** (pure, unit-tested): presets, even sizes for yuv420p, the
  frame's *fit* in a view of another shape (`coverFit`: camera field scale, tile
  count and the crop of the tiled read-back), the `ffmpeg` arguments, frame file
  names, and `Progress`, the state of a movie (rendering, encoding, done,
  cancelled or failed, an end being final).
- **`MovieEncoder`**: finds `ffmpeg` (the `PATH`, then Homebrew's and MacPorts'
  folders), encodes a folder of `frame_%05d.png` into an H.264 MP4 in a
  `QProcess` (no blocking, cancellable), or copies the frames into a folder when
  there is no `ffmpeg` or the output is not an `.mp4`. One place says what the
  machine will do (`outputNote()`).
- **`MovieExporter`**: the driver. A `Job` holds the frame count, rate, size,
  output and three callbacks. `begin(why)` takes what the frames need, `frame(i,
  done)` produces frame *i* and calls `done(image)` now or later (a null image skips
  the frame; the numbering has no gap), `end()` puts back what `begin` took, once,
  however the movie ends. Frames are asked for one per event-loop turn, written as
  PNG by `QtConcurrent` (at most three waiting, so a 4K movie does not fill memory),
  then encoded; it reports `progressed(fraction, text)` and `finished(ok,
  cancelled, message)`. A late `done` after a cancel is ignored (a generation count).
- **`renderFrame`** (`src/vtk/RenderExport.cpp`): one frame of a VTK window at a
  size independent of the window and of its shape. It reads the window back in tiles
  as *Save View As* does (the window is never resized), widens the camera's field
  by `Fit::fieldScale` for the transient of the read-back (view angle or parallel
  scale), and crops the tiles to the frame's shape, so a 16:9 frame of a 4:3 window
  shows the same scene, not a stretched one. A `prepare(bool)` callback brackets the
  read-back.
- **2-D Slice frames** (`LutColourBar::frameWithBars`, channel scan and time series):
  the axis labels and titles are 2-D actors laid out in the window's pixels, which a
  tiled read-back can neither enlarge nor keep in place. For a frame larger than the
  pane `renderexport::renderMagnified` grows the render window, its DPI and the line
  and tick widths together (`m_sliceExportScale` does the same for the overlay's pixel
  offsets), reads it back and puts everything back; a smaller frame is the pane
  reduced. The colour bar widgets are then painted over their column at the same
  scale and the result is fitted into the frame (never cropped or tiled).

## The cube orbit and the camera

The viewer's GL context is the GUI thread's, and the scene (a volume whose texture
lives on that context) cannot be cloned onto a second one without uploading the cube
again. The frames are therefore drawn on the viewer's own window, but never on the
user's camera pose for longer than one frame: `begin` keeps a copy of the camera
(`OrbitRun::base`), a frame sets the pose *i* x step on the window's camera inside
`renderFrame`'s `prepare(true)` and puts the user's back in `prepare(false)`, before
the next user event. The user can therefore turn the view during the export without
changing the movie, and is never left in the orbit's position. While a frame is drawn
`m_movieFrameActive` keeps the level-of-detail refinement and the linked-camera
trackers (3-D and the slice) from reading the transient pose as a move.

The channel scan fetches each channel on a worker (`fetchRemoteFieldSlice`), draws it
on the slice and reads it back; it shows each channel on screen while it records, as
before, and puts the original channel back in `end`.

## Simulation movies (#395)

Simulation movies (camera paths, fly-to, snapshot sequences with tracking) are a
different `frame` callback on the same `Job`: `SnapshotMovie::job()` builds it. The
callback asks for frame *i*, and the picture comes later (`done` is called when the
render has been read back), so the GUI is not held. The pieces:

| Piece | Where | What |
|---|---|---|
| `CameraPath.h` | pure | Keyframes (`CameraPath`: add, insert, replace, remove, move; `at(u)`, `cameras(n)`), a Catmull-Rom spline on the focal point and log distance / view angle / log parallel scale, and a squad spline (quaternions) on the orientation, direction and up together, so opposite ups roll instead of flipping, `flyTo`, and `camerasOf(motion)` that includes the card's `orbitCameras`. All on `framing::Camera` (`SubfindTargetFraming.h`), the camera every particle view already exchanges. |
| `SnapshotMoviePlan.h` | pure | `usableOutputs` (the timeline's `outputAvailable`, so unfinished outputs are skipped), `Schedule`: which output a frame shows and how far along the movie it is. |
| `ObjectTrack.h` | pure | `Track` (the last place, the last step, the search reach, the box and its origin: positions wrap into the snapshot's own range, `boxOrigin`; most bound IDs are `quint64`, `idFromVariant`; the backend's scalar filters compare integer columns with integers) and the rules: `matchInCatalogue` (most bound ID, then nearest of a similar mass), `fromPeak`, coasting. |
| `FrameStamp.h` | pure | The date text (`z = …` / `t = …`), the view height at the focal plane, the round scale-bar length and its label. |
| `SnapshotMovie` | worker + GUI | The backend half. |
| `SimulationMovieDialog` | GUI | The questions; `RaytraceOutput::renderMovie` is the only caller. |
| `RaytraceOverlay` | GUI | Paints the stamp (title, date at the top left, scale bar at the bottom left) next to the box and colour bar, so a still and a movie frame use the same drawing. |

**What runs where.** `SnapshotMovie::frame` runs on the GUI thread and starts a
`QtConcurrent` worker. The worker opens the frame's output on the backend when it is
not the one held (`/v1/catalogue/open`; the previous one is closed first, so only
one output is open at a time), creates the render task with
`RenderTaskHandle::create` (so the quit drain can cancel it), polls the task and
reads frame 0 (`BackendClient::fetchRenderFrame`), and removes the render. The
picture is stamped on the GUI thread (`Spec::annotate`, supplied by
`RaytraceOutput`), and the first frame's exposure is kept for the rest so frames do
not flicker. `abort()` sets a flag every blocking request of the worker watches
(`performGet`'s abort), so Cancel returns at once; the destructor waits for the
workers because they reach back into the object.

**Tracking pass.** With an object to follow, the first `frame()` call first runs a
pass over every output of the movie (`SnapshotMovieWorker::track`), walking out from
the output the object was picked in, so every frame's camera is known before the
first frame is rendered. For each output it opens the same-numbered catalogue of the
object's catalogue series (`/v1/points/series`), asks for the subhalo by most bound
ID (`most_bound_id =`) and for the objects in a sphere around the expected place
(`/v1/catalogue/query` with a spatial filter), and applies `matchInCatalogue`. When
that finds nothing, or the run has no catalogues, the output's particles are opened
and the density peak is asked for as the profile route's shrinking-sphere centre with
`start` and `initial_radius` (`CentreChoice` gained both, sent only when set). The
pass reports its progress through `SnapshotMovie::note`.

**Contexts.** `SimulationContext` is what the window knows (`simulationContext()` in
`vtkWindowCatalogue3D_Interaction.cpp`): the date and kpc per unit of the output on
screen (`snapshot.redshift`, `units.comoving`, `component.physical.x`), the box, the
series (the timeline's `paths`, `numbers` and effective availability) and the picked
SubFind object (position, radius by the framing order, most bound ID, mass) with the
output number it belongs to. A table that is not a snapshot (no snapshot metadata)
has no context, and its movie is the plain orbit as before.

A path that renders a single output stays on `RaytraceOutput`'s one task with many
cameras (one dataset, all frames in one render); only a run of outputs, which needs a
dataset per frame, goes through the exporter.

## Limits

- The GPU work is on the GUI thread: a frame holds the window for as long as the
  view takes to redraw `tiles`² times. The responsiveness is between frames. A
  true off-GUI render of the local view would need a second GL context with its own
  copy of the scene.
- The view has to be on screen: an off-screen pane has a placeholder size (the old
  export switched a one-pane layout to the needed view; that is no longer done, as the
  export no longer holds the viewer).
- Remote-rendered and ray-traced views are not recorded from this window (the first
  is the server's picture, the second has its own *Movie…*).
- 8K is allowed and slow from a small window; `renderexport::sizeProblem` caps a
  side at 16 384 pixels and a frame at 100 million.
