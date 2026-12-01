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

## Driving it from elsewhere (#395)

Simulation movies (camera paths, fly-to, snapshot sequences with tracking) are a
different `frame` callback on the same `Job`: the callback sets the camera for frame
*i* (a keyframe interpolation, a tracked object, the next snapshot loaded
asynchronously, which is why `done` may be called later) and returns the picture;
`begin`/`end` hold the set-up and restore. Overlays (a redshift label, a scale bar)
are painted on the returned image in the callback, as the colour bar is for the
orbit. Nothing in `MovieExporter` knows about cubes. A path that renders on the
backend uses `RaytraceOutput`'s task and the same `MovieEncoder`.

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
