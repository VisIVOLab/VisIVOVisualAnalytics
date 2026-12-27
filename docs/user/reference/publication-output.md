# Figures, movies and linked views

Tools for getting results out as figures, movies, annotated images, region
files and FITS products, and for keeping several cube viewers in step while you
compare them.

| Task | Command | Viewer |
|---|---|---|
| A figure with preview, fonts, titles, overlays, beam, scale bar and compass: PNG, PDF, SVG or EPS | *Tools ▸ Products ▸ Publication Figure…* | image |
| An animation | *Tools ▸ Export ▸ Export Movie…* | cube |
| A still of a 3-D view: PNG (also with a transparent background), PDF or SVG | *Tools ▸ Export ▸ Save View As…* (cube), *View ▸ Save View As…* (volume table, point viewer) | cube, volume table, points |
| Labels and arrows | *Tools ▸ Annotations ▸ Add Text Annotation…*, *Add Arrow Annotation…* | image |
| Views kept in step | *Tools ▸ Views ▸ Link Views* | cube |
| Regions for CASA or DS9 | *Tools ▸ Regions ▸ Import Region (CRTF/DS9)…*, *Export Region (CRTF/DS9)…* | both |

## Publication Figure

*Tools ▸ Products ▸ Publication Figure…* renders the current image on the
backend. The dialog has the options on the left and a preview on the right. The
preview is the backend's own figure at low resolution and is redrawn a moment
after each change, so what you see is what *Render* writes. The dialog starts
from the window: its colour map, stretch and colour range, its sky frame, its
contours, regions and annotations. With no change in the dialog the figure is
the window's own, not the plain one-click figure (Inferno, linear, 99.5 %
clip) that a request naming nothing gets. The window's own colour map is the first entry of the list
(*Glow (window)*, say), drawn with the exact colours the window shows, whatever
the map is, a hand-made one included. The dialog opens at once and narrows its list when the
backend answers, keeping what you had chosen.

| Tab | Options |
|---|---|
| *Image* | *Colour map*: the viewer's colour maps that the backend can set (`Inferno`, `Viridis`, `Magma`, `Plasma`, `Cividis`, `CoolWarm`, `Gray`, the white-to-hue maps `Purples`, `Blues`, `Greens`, `Reds`, `Greys`, `Oranges` with their `_r`, and a few with a close stand-in, such as `Glow` as `hot`; the dialog says under the list when the chosen one is only close to the window's, and the figure repeats it among its notes; matplotlib's own `hot`, `cubehelix`, `turbo` and a few more follow after a separator). *Stretch*: `linear`, `sqrt`, `squared`, `log` (the window's logarithm), `asinh`, `sinh`, `power` with its exponent. *Minimum* and *Maximum* as the window shows them, or *Clip at* a percentile of the pixels. |
| *Text* | *Title*, *X axis title* and *Y axis title* (the sky axes' names by default), the font (`sans-serif`, `serif`, `monospace`, or a family installed on the backend) and the sizes in points of the title, the axis titles, the tick labels and the colour bar label. |
| *Axes* | *WCS sky grid*; blank (NaN) pixels are left white, not painted with the top colour; *Coordinate frame* of ticks and grid (`native`, `fk5`, `icrs`, `galactic`, `ecliptic`; the window's Galactic or Ecliptic choice is the starting value); *Tick format* (`auto`, `sexagesimal`, `degrees`); the colour bar on or off, on the right, left, top or bottom, with its label (the data's `BUNIT` by default); the bar is as long as the picture, not the box around it, so it stays clear of the other axis' labels, and it stands beyond the tick labels and the axis title of its own side, whatever the picture's shape; a horizontal bar has as many ticks as its length allows, with a common power of ten written once at its end. |
| *Overlays* | *Beam*, the header's (or the one typed for the dataset) as an ellipse of its true size and orientation; *Scale bar*, angular, with a length in arcsec, arcmin or degrees (the length is typed once a unit is picked; with *auto* it is a round length, written in the unit that suits the image: arcsec below 60″, arcmin below 60′, else degrees, unless you pick one); *Compass*, north and east of the frame the ticks and grid are in, as the pixel grid has them (b and l for Galactic), so an image drawn with another frame than its own gets that frame's compass. Each goes in the corner you pick. *Contours of the window* (the image's own and every other set the window shows, whether from a layer or a file, all together, with the levels, colours, widths and dashes you see), *Regions*, *Text and arrow annotations* and *Catalogue overlays* (every catalogue overlay that is shown, each in its colour, and a VLKB band in its band's colour) are drawn when the window has them. |
| *Output* | *Format* `png`, `pdf`, `svg` or `eps` (vector for the last three: in an SVG the labels stay <text> elements and in a PDF or EPS they are embedded TrueType, so an editor or a journal can change them); width and height in inches; resolution in dpi (200 by default); *Trim the white margin* (on by default, so the file is a little smaller than the size asked for). |

For a *Blend of layers* the *Image* tab has no colour map, stretch or range: the
figure draws the picture the window shows, so the tab lists one read-only row per
channel (its colours, the layer, its stretch and its range in the unit that layer is
shown in). Those are set in the window's layer cards. The *Colour bars (one per
channel)* box in *Axes* switches the three bars on or off. A bar's title
(`name (unit)`) is kept inside the figure: it is set on two lines, then wrapped at its
spaces, and only then made smaller.

Anything that is asked for and cannot be drawn is said, not skipped: a beam
needs `BMAJ` and `BMIN` in the header, the scale bar and the compass need a sky
grid, and a font that is not installed on the backend is refused rather than
replaced. The preview shows these notes under the picture, and *Render* repeats
them.

*Render* writes the file into the backend's Workspace Exports and lists it among
the image's products. The message that follows offers to open it (this works
when the backend shares your machine's file system) and to save a copy
anywhere, which also works for a remote backend. For data a reader will judge
quantitatively, prefer a perceptually uniform colour map (`viridis`, `inferno`,
`magma`). The `log` stretch is the window's: colours evenly spaced in the logarithm of
the value, a minimum at or below zero raised to a positive floor as in the
window, so preview and window agree.

A figure does not record how it was made. Note in the caption the channel range
of a moment map and any mask, the stretch and a hand-set colour range, the beam,
and for a [Kinematic Lasso](kinematic-lasso.md) selection its *Reach* and λ_v.

## Export Movie

*Tools ▸ Export ▸ Export Movie…* in the cube viewer.

| Field | What it does |
|---|---|
| *Mode* | *Channel scan (2D channel maps)* steps through the channels, recording the 2-D slice (each frame with the contours of its channel, kinematic-model contours included). *Camera orbit (3D view)* turns the 3-D camera a full 360°. The list offers only the modes that apply (no scan for a volume without a spectral axis, no time series without the outputs of a run), and opens on the mode you used last. |
| *First channel*, *Last channel* | Channel range of a scan; the full range by default. |
| *Orbit frames (360°)* | Number of frames in an orbit. |
| *Frame size* | 720p, 1080p (default), 4K, 8K, a square 2048 × 2048, or *Custom* width and height. It does not depend on the window: a 1080p movie comes out of a small window, and the window is not resized. |
| *Frames per second* | Playback rate. A 300-channel scan at 30 fps lasts 10 s. |
| *Colour bar* | Orbit, and a time series of the 3-D view: draws the colour bar of the 3-D view in a strip beside the picture. Off when the view shows none. |
| *First output*, *Last output*, *Every n-th output* | Time series only: which of the run's outputs the movie goes through (positions 1 to N in the *Time series* section). An output that does not open is left out. |
| *View to record* | Time series only: one of the panes on screen, listed by its title (*3D View*, *2D Slice*, a variable such as *prs (dyn/cm^2)*), or *All panes as laid out* (two or four panes). Nothing has to be rearranged first. The 3-D view is drawn at the frame size; the 2-D Slice is recorded as below; any other pane, and all of them, are read from the screen as they stand, with their colour bars, and fitted into the frame. |
| *Each output's own colour range* | Time series only. Off (default): the colour range each pane shows when you start holds for every frame, so the frames compare; this covers the main variable and the variables shown in other panes. On: each output is coloured over its own data. |
| *Stamp the time and the output* | Time series only: writes the output's number and its simulation time (in the units the window shows) in a band above the picture, never over the data, the axes or the colour bars. |

Only the rows of the chosen mode are shown. The dialog says what you will get (frames, size, length) and whether an MP4 can be
made. The movie is an MP4 (H.264) when `ffmpeg` is installed, saved where you choose
(your Movies folder is offered first); without `ffmpeg` it is a PNG sequence in a
folder you choose. The dialog says so before you start.

**The viewer stays usable.** The export runs in the background with a progress
window you can leave open or cancel; nothing is written for a cancelled movie. Frames
are drawn one at a time between the things you do, and the PNG files and the MP4 are
written on other threads. A frame is as long as one redraw of the view, so a heavy
volume still pauses the window for that long, once per frame. An orbit uses its own
camera, a copy of the view's at the start: you can turn, zoom or change the view
while it records without changing the movie, and the view is never left in the
orbit's position. The channel scan shows each channel on the slice as it records
it, so do not scrub the slice during a scan; the channel you were on is put back
at the end.

In the camera orbit, a frame of another shape than the window's shows the same
scene, wider or taller, not a stretched one. The orbit reads the window back in tiles,
so a large size from a small window takes more time per frame than a small one (4K
from a window a quarter of its size is sixteen redraws a frame).

A 2-D Slice frame (channel scan, or a time series of the slice) is the pane as it
stands on screen, with its axes, titles and colour bars, fitted into the frame size
with background on the sides that are left over. A frame larger than the pane is
rendered at that size, with text, lines and colour bars enlarged by the same factor,
so it stays sharp. With *View ▸ Colour Bars* off the frames have no bar.

**Time series.** *Time series (outputs of the run)* appears in the *Mode* list when the
run has several outputs (see [PLUTO output](pluto-output.md#a-runs-outputs-as-a-time-series)).
Set the view first (variable, colour map and range, threshold, slice, panes, camera);
the movie then steps through the outputs by itself, draws each with the view as it was
when you started, and writes one frame per output. The window changes output as it does
when you press *Next*, so you see the run go by and can keep working in other windows;
the progress window shows the frame and *Cancel* stops it. While it records, the progress window keeps the cube window from being closed: a view that is closed or changed would corrupt the frames. Cancel first if you must close it. Changes you make to the
view while it records are not in the movie, and the *Time series* controls are off until
it ends. Every frame is drawn in a window made from the view as it was when you started, so
the first output is opened once more even if you are on it. When it ends, or is cancelled, the
window returns to the output it was on (opened again) with the view as it was before the movie, and the outputs read for the movie are closed, as in
any step, and the cube window is left in front (the progress window is a tool window of the cube window and never takes the keyboard from it). Closing the cube window while the movie is still being written (the way back to the starting output included) cancels it and closes the window at once. It works in *Local*, *Remote* and *Auto* render modes; a 3-D view drawn on the
server is recorded from the picture it streams: after each step the movie waits until the view
has had no command and the stream no new frame for a moment.

Limits: the view to record (the 2-D Slice for a scan, the 3-D view for an orbit) has to
be on screen in a pane, and a scan is refused while the slice shows a map instead of
the channels. The orbit records the 3-D view rendered on this machine: in *Remote*
render mode it asks you to switch to *Local*, and the ray-traced view makes its movies
with its own *Movie…* button. Overlays are what the view draws (the axes box, and
the colour bar if asked); a larger size than the window leaves the orientation marker
out, as in *Save View As*.

The ray-traced views use the same size list and the same encoder (see
[Ray-traced volumes](raytraced-volumes.md) and [Ray-traced particles](raytraced-particles.md)).

## Save View As

*Tools ▸ Export ▸ Save View As…* in the cube viewer, and *View ▸ Save View As…* in the
volume-table and 3-D point viewers, saves the 3-D view as a figure.

| Field | What it does |
|---|---|
| *Format* | *PNG image*; *PDF* or *SVG*, in which the axes, colour bar and title are vectors (text stays text) over the render, which is an image inside the file. |
| *Size* | The view's size, 2× or 4× it, or a width in pixels. The height follows the shape of the view and the camera is kept. The 3-D scene is rendered again at that size, not enlarged. A side is at most 16 384 pixels and a picture at most 100 million pixels; the dialog says when a size is too large. |
| *Transparent background* | PNG only. The picture has an alpha channel: nothing is drawn where the scene is empty, and a translucent volume fades into it. |
| *Axes, colour bar and title* | On by default. In a PNG the axes box and orientation marker the view draws stay as on screen (the orientation marker only at the view's size: a larger picture leaves it out) and the colour bar is added; in a PDF or SVG they are all redrawn as vectors (the box with the name and range of each axis). *Title* is optional and drawn at the top left. |

A PDF or SVG page is the size of the view on screen, so its text reads at the size it
has in the window; the render inside it has the pixels of the chosen size. The
render itself is a raster: a ray-cast volume has no vector form.

A view rendered on the backend (*Remote*) is saved as the frame the server last streamed,
at the size it was streamed in and with its own background, so the size and
transparent options are off; the colour bar and title are added. The ray-traced views
keep their own picture output, at up to 8K (see [Ray-traced volumes](raytraced-volumes.md)
and [Ray-traced particles](raytraced-particles.md)).

## Annotations

In the image viewer, *Tools ▸ Annotations*:

- *Add Text Annotation…*: places a text label on the image.
- *Add Arrow Annotation…*: places an arrow.
- *Clear Annotations*: removes them all.
- *Save Annotations…*, *Load Annotations…*: write them to a file and read them
  back, to rebuild a figure later or pass it on.

Annotations are fixed in image coordinates, so they stay on their feature when
you zoom or change the stretch.

Each annotation has a style (colour, font size, bold, halo, and for an arrow its width, line
and head size), set in *Annotation Properties* (right-click an annotation ▸ *Properties…*, or
double-click it). It is saved with *Save Annotations…* and drawn in the Publication Figure
as the window shows it: the default colour is the window's yellow, and the font size and the
arrow width are the window's own at its zoom when you open the dialog, so a text and an arrow
cover the same share of the picture as on screen, whatever the figure's size (the arrow head is
in image pixels, as in the window). The halo is thin and proportional to the font, and a note is
cut at the picture's edge, so a long one never runs into the colour bars. Annotations saved
before this change, or sent without the zoom, keep the size they were given in points.

## Link Views

*Tools ▸ Views ▸ Link Views* in the cube viewer keeps several cube viewers
showing the same thing. Enabling it aligns the linked viewers at once. The chips
beside the button switch each part on or off (for example, link the channel but
not the camera when the cubes cover different areas).

| Linked | How |
|---|---|
| Camera | Relative to each cube's data bounds, so cubes of different sizes on the same sky frame the same region. Rotation, pan, zoom, camera presets and reset are followed. |
| 2-D pan and zoom | Shared by the 2-D slice and product panes in the window and in linked windows on the same sky grid; an image window in the group follows by sky (see below). Changing channel or resizing a pane is not shared. |
| Channel | Matched by spectral value, not channel index, so cubes with different channel widths show the same velocity. Both cubes need a trustworthy spectral axis; with one in frequency and one in velocity, check a known line first. |
| Colour | Colormap and stretch, adopted at the next change. |
| Representation and blend | Volume or isosurface; Composite, MIP or MinIP. |

## Link an image and a cube

An image and a cube of the same sky share the cube viewers' *Link Views*: switch
*Linked* on in the image viewer (the button of its toolbar, or *View ▸ Link Views*) and in the cube window, and
the two follow each other in sky coordinates. There
is one link, the same one that keeps cubes in step; the image is another kind of
peer in it. Turn *Link Views* off in either window to leave the group.

| Linked | How |
|---|---|
| Pan and zoom | By sky centre and angular height, not by pixels: the cube's slice (and the map panes of that cube window) shows the same patch of sky as the image, however different their pixel size, projection or sky frame. North is not turned, so two images rotated against each other keep their own orientation. The cube's *camera* chip gates it. |
| Cursor | An orange crosshair in each window at the other's cursor position, found by sky position and not by pixel; nothing is drawn where that position is outside the window's own image. Between two linked cubes it works the same way, in the slice. The cube's *camera* chip gates it. |
| Regions | *Send Selected Region to Linked Cube* and *Send All Regions to Linked Cube* in the image viewer (*… to Linked Image* in the cube viewer) copy regions to the windows in the group, placed on the same sky. |
| PV path | In the image viewer, select a line region and use *Extract PV in Linked Cube*: the cube cuts a PV diagram along its vertices. |

The commands that send regions or a PV path to the group (*Send Selected Region
to Linked Cube*, *Send All Regions to Linked Cube*, *Extract PV in Linked Cube*,
and the *PV in linked cube* button of *Profile*) are greyed until both
ends are in the group: a cube window with *Linked* on and this image with *Link
Views* on. They grey again when either leaves it. Their tooltip says what is
missing: the cube's *Linked*, this window's *Link Views*, a selected region, or
a selected line.

Both datasets need a celestial WCS; a window whose dataset has none does not
follow, and regions cannot be sent to it. The view and the cursor are those of the
cube's 2-D slice, so the slice must be on screen. A region sent across keeps its shape and its sky
position: the backend places it on the sky with the first image's WCS and back on
the pixels with the second's, the same conversion as the region properties
editor, so a circle stays a circle and a box turns with the other grid. Regions
the other image does not cover are listed in the report that opens.

A path is a line or polyline region (drawn with the Polyline or the Line tool);
right-click it and choose *Add Vertex Here* where the cut has to bend, or *Remove
This Vertex*. *Profile* shows its *PV in linked cube* button for the
same purpose. In the cube, the PV
diagram is the one of *Extract PV Diagram…*: width, spectral range and the path
editing work as usual, and the path stays editable.

## Regions in and out

*Import Region (CRTF/DS9)…* and *Export Region (CRTF/DS9)…*, under
*Tools ▸ Regions* in both viewers, read and write the CASA (CRTF) and DS9 formats.
Lines that cannot be read are listed with the reason.

- A region in another sky frame than the image's is moved onto the image through
  its WCS, angle included. Sizes keep their own units.
- ds9 files in `fk5` (`j2000`), `fk4` (`b1950`), `icrs`, `galactic`, `ecliptic`,
  `image` or `physical` are read. Files in ds9's `wcs` (`wcsa` to `wcsz`),
  `linear`, `amplifier` or `detector` systems are refused: save them again in a
  supported system.

Check a region you depend on by a round trip (export, reopen in the original
tool), especially polygons and annuli. See [Regions](../use-cases/04-regions.md).

## FITS products

For data you will measure again, export FITS. In the cube viewer, *Tools ▸
Export* has one entry whose label follows the focused pane:

- *Export Sub-Cube as FITS…* (3-D view): the selected region, with WCS.
- *Export Current Channel as 2-D FITS…* (2-D slice): one plane.
- *Export … as FITS…* (a moment or another map): the map with its own units.

All go to the Workspace Exports folder with their WCS. See
[Cube viewer](cube-viewer.md).

Details: [Linked views](../../technical/design/linked-views.md) and
[Movie export](../../technical/design/movie-export.md).
