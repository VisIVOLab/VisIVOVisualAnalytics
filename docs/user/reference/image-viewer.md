# Image viewer

The image viewer shows 2-D FITS images: single-plane maps, mosaics, moment
maps exported from a cube and other 2-D products. It opens when you open a
file the backend classifies as an image (*File ▸ Open…*). It also opens
dynamic spectra and beamformed data (time × frequency), with a set of
time-series tools in place of the sky tools (see
[Dynamic spectrum mode](#dynamic-spectrum-mode)).

For walk-throughs, see [Regions](../use-cases/04-regions.md),
[Catalogues, HiPS and cross-match](../use-cases/06-catalogues-hips-crossmatch.md)
and [Polarimetry](../use-cases/07-polarimetry.md).

## Window layout

- Left column: collapsible sections, as in the cube window. *LAYER SETTINGS*
  (the layer these controls edit, *Colour map* with its *Edit*, *Opacity*),
  *LAYERS* (the *Compare* control, the list, *＋ Add layer…*, and the Blend block with *Colour by wavelength* and *Save blend as PNG…*) and *OVERLAYS*.
  Every row has its label on the left and its control in one column.
- Inspector (*View ▸ Inspector Panel*): *Properties* (the dataset and its type,
  then the collapsible sections *DATASET* with the path, session, backend, unit
  and beam, *LAYER* and *WCS* with the axes), *Analysis* (every tool, grouped as in the Tools
  menu), *Parameters* (the settings of the tool in use, shown when you start
  it; if you move to another tab while a tool is on, *Parameters* carries a dot
  to say its settings are waiting there) and, on a backend dataset, *Copilot*.
  The Export recipe button of that tab saves a `visivo-recipe/1` file, which
  *File ▸ Replay Recipe…* reads back.
- Mode strip, in the row above the image, to the right of the *1 / 2 / 4* strip (the
  same row as the cube and particle windows' controls): *Pan*, *Probe*, *Region*,
  *Ruler*, *Annotate*, with the same gap under it as above it, so it does not touch the
  image. One mode is armed at a time and decides what a click on the
  image does; *Region* adds a shape strip (*Box*, *Circle*, *Poly*,
  *Annulus*, *Point*, *Line*, *Path*). A short line to the right says what the mode expects,
  and the same text shows over the image while the tool is armed (*Esc* cancels it).
  Where the row is too narrow (both side panels open in a small window), the hint is left
  out first, then the shape strip and the mode strip become drop-downs that read the
  armed choice.
  Every tool that takes the pointer is in ONE group, so arming one turns off the one before
  and the strip and the Inspector buttons always agree: the region shapes, *Pixel Probe*,
  *Profile*, *Ruler*, *Angle*, a text or arrow being placed, and the VLKB overlay picks.
  Display toggles (*Show Contours*, *Show Catalogue Overlay*…) and one-shot commands
  (*Estimate Noise…*, the exports) are not in it and do not end the tool in use.
  With nothing armed (*Pan*) the line reads: drag for the colour range,
  shift-drag or middle-drag to pan, wheel to zoom. In a narrow window the line is cut short with an ellipsis
  (hover it for the whole text).
- Status bar: cursor readout, coordinate frame, a *WCS* badge (yellow when
  the backend had to repair the header; the tooltip lists the changes) and a
  *full-res* badge once the full image has loaded. The cursor readout comes
  first: in a narrow window the data state leaves out its bounds, then the
  session, cache and other labels are squeezed out of the bar, so that the value
  with its unit and the sky position stay. A readout narrower still leaves out
  whole fields, the value last; the tooltip has the whole line.
- The image is framed inside the axes at any window width, and framed again
  when the window or a dock changes size, unless you have zoomed or panned.

The window first shows a downsampled preview and loads the full image in the
background. Very large images are shown at a reduced level of detail that
follows your zoom, getting finer as you zoom in and never coarser than the
level the image opened with: readouts and overlays always give full-resolution
pixel and sky coordinates, while the status bar says when a displayed pixel stands for a
block of source pixels (*each pixel the mean of N×N*, or *sampled: 1 pixel in
N×N*). Images over 256 MiB (as float32) get averaged overviews, built once on
the backend and kept in the exports folder under `.pyramids` (about 4/3 of the
image's float32 size; delete them to reclaim the space).

## File menu

- *Replay Recipe…*: reads a `visivo-recipe/1` JSON written by a tool's
  *Export recipe as JSON…*, lists its steps and, after you confirm, runs the
  ones that need only the dataset on the backend (spectral region and probe,
  image fit, angular power spectrum, skeleton). Steps that depend on an
  earlier answer or a mask, or whose route is not known, are listed as not
  replayed, with the reason. The answers are shown in a result window and can
  be saved as JSON.
- *Add Image Layer…* (⌘L, also *＋ Add layer…*): overlays another FITS image
  from the backend, aligned through both WCSs. A file that covers none of
  this image's sky is not added; you can choose *Open in New Window*, *Add
  Anyway* (the overlap check uses a bounding box, which can be wrong for a
  rotated field across RA = 0) or *Cancel*. An image with no celestial WCS
  is refused. Ctrl/Shift-click in the browser picks several files: they are
  added one after the other, and each one that does not overlap is reported
  (the first in a message, the others counted in the status bar). A spectral
  cube can be added too: it is shown as its first channel with data (the status
  line and the layer's name say which, and which Stokes plane for a polarisation
  cube), on any backend, placed through the same WCS alignment. A cube whose
  first two axes are not on the sky is refused.

Each layer is a card with its visibility box, name, colour-map strip, stretch
and opacity; the base layer is tagged `base`. Drag the cards to change the
stacking order. The visibility box is the only selector of the layers a
[Blend or a Blink](#layer-sets-step-swipe-panels-blend-and-blink) acts on: hide a layer to
take it out.

*Right-click ▸ Remove Layer*, or Delete or Backspace
on the selected card (there is no button for it above the list), takes a layer out of the window: it leaves the stack and
the list, and its data and contours are freed. The file it was loaded from is
never touched. The only layer of a window cannot be removed; close the window
instead. Removing the base layer rebuilds the window on the next layer (the
other layers are added again on top, and regions, annotations and measurements are
moved to its pixels through the sky), after a message that lists what is kept and what
is left behind. Each layer keeps its name, colour map, stretch, range, unit, opacity
and visibility, the new base's included; the contours and the derived maps are
left behind. A cube added as a layer comes back as a layer: it never becomes
the new base, because a window opened on it would be a cube window. A copy of
the new base image among the layers is not added again. The old
window closes only when the new one has every layer and region; if one could not
be moved, the old window stays open as it was and says so. Both windows carry a note in their title while this runs, and nothing can be removed from the old one until it ends.
Dragging a card moves its name, colour map, range, unit and role with it, and the colour bar, the Colour map panel and an open histogram stay on the layer that is selected. The `base` tag stays on the image the window was built on, wherever its card is dragged: only *Remove Layer* on the base hands the role to another layer.
Blink needs two layers and stops when only one is left; Step, Swipe and Panels stop too, and
the layers you had on come back. A derived map (a
Faraday, polarisation or spectral-index layer) is also a product in *Session
Data*, where *Remove from Session* does the same and, as it is not saved
anywhere, asks first. Other products in Session Data (a measurement, a
spectrum, a power spectrum, a figure) are removed the same way; Cmd/Ctrl or
Shift click selects several rows.

### Session Data in the image window

*Session Data* (left dock) lists what the window holds, under the image:

| Row | What it is | Double-click | Right-click |
|---|---|---|---|
| *Regions* | one row per region, with the sum and mean measured on it (for example `Box 1 · Box   Σ 12.35 Jy/beam  μ 0.04123`) | the statistics of the region; measures it first when it never was (a point or a region without area opens its properties). A region moved or resized since shows `(region changed)` after its numbers, and a double-click measures it again | *Properties…*, *Analyse*, *Clear Statistics* (forgets the numbers, keeps the region; *Analyse* or a double-click on the row measures it again), *Rename…*, *Hide*, *Delete*, *Export…* |
| *Overlays* ▸ *name · N sources* | one catalogue overlay (a file, a cross-match, *VLKB compact sources*, *VLKB filaments*…); each one has its own row | selects it: the Catalogue table shows its tab and its settings are in the Inspector | *Hide* or *Show*, *Colour…* (*Band Colours…* for VLKB compact sources, which opens the band colours in the Inspector), *Show Labels*, *Remove* |
| *Overlays* ▸ *Contours · name* | the image's own contours, and one row for each set of a layer or of a FITS file | the contour settings of that set in the Inspector | *Hide* or *Show*, *Colour…*, *Edit Levels…*, *Remove* |
| *Overlays* ▸ *Ruler 1 · 20.5′*, *Angle 1 · 91.2°* | a ruler or an angle that stays on the image, with its value | *Measurement Properties* in the Inspector | *Hide* or *Show*, *Properties…*, *Delete* |
| *Overlays* ▸ *Text 1 · …*, *Arrow 1 · …* | a note or an arrow placed on the image, with its text | nothing | *Hide* or *Show*, *Move…*, *Delete* |
| *QUAL*, *FIGU*, *SED* rows | Image Quality, a publication figure, a SED fit | *Image Quality*: the result window again. *FIGU*: the Publication Figure dialog with the options the figure was made with (*Open the File* is in the menu). *SED*: the SED window with its photometry and fits | *Remove from Session* and the entries above |

A region has no row of its own for its statistics: they are shown on the
region's row and opened from it. The Inspector's *Provenance* follows the
selected row: select a region on the image or in the list and it shows what was
measured on that region (or nothing, when nothing was), not the last tool that
ran.

*Contours · name* for the image's own contours appears when you first turn
contours on (*Tools ▸ Contours*); a window that has not drawn any shows no such
row. Unticking it later keeps the row, *Remove* takes it away.

Every other product row that has something on screen to put away has the same
check box as a region or an overlay: a power spectrum, an extracted spectrum, the
skeleton overlay, the numbers of an image-noise estimate, a SED window. Untick a
plot or a result window and its tab or window closes while the product stays in
the list; tick it, or double-click the row, and it comes back. Untick the
skeleton overlay and it is hidden. *Remove from Session* is still the only way to
delete a product and free what it holds. A layer has no second box here: the
layer list shows and hides it, and a file or a figure has nothing to put away.

In the Inspector, *Provenance* writes a number with the same significant digits
as the rest of the window (a pixel scale of 11.5, not 11.499999999983999), and a
long value, such as the slope of a power spectrum, takes the full width under its
label instead of wrapping in a narrow column.

Each overlay row has a check box (the *Overlays* node ticks or clears all of
them), a colour swatch, and *Remove* in its menu or on Delete or Backspace.
*Remove* takes the overlay off the image and frees what it held (a catalogue's
sources and labels, the contour lines and the pixels read for a file's
contours); the file is never touched. The swatch of a set of contours is the
colour of its lines; when they are coloured by level it shows those colours in
stripes. *Colour…* gives a set of contours one
colour for all its lines (the colour map and per-level colours stay in the
contour panel); a catalogue loaded from the VLKB is coloured by band, so it has
no single colour to set (each band's colour is in the Catalogue overlay block of the
Inspector, see below). A SED window stays alive, hidden, while a row of its
fits exists, so the row can show it again; removing the last of its rows closes
it and frees its data.

## Header

Click the *IMAGE* tag in the toolbar to see the FITS header of the layer
selected in the list (the window title and the path under *FITS Header* name its
file), then *Edit…* to change, add or remove keywords. With layers stacked, select
the layer first: the base image is only the first of them. The result is saved as
a new file in the Workspace; the original is never changed. `SIMPLE`, `BITPIX`, `NAXISn`,
`BSCALE`, `BZERO` and `BLANK` cannot be edited. On saving, the backend reports
the WCS the edited header describes.

## WCS menu

- *Galactic*, *FK5*, *Ecliptic*: the frame of the coordinate readout and of the
  axes. A window opens in the frame the file is in, read as the FITS standard
  and astropy read it: `RA`/`DEC` axes in *FK5* (*RA (J2000)*, *Dec (J2000)*,
  in hours and degrees), `GLON`/`GLAT` in *Galactic*, `ELON`/`ELAT` in
  *Ecliptic*. `RADESYS` and `EQUINOX` say which equatorial system: an ICRS
  file is titled *RA (ICRS)*, an FK4 (B1950) one is converted to J2000 (FK4 without E-terms,
  `RADESYS = FK4-NO-E`, is shown as written: the axes are titled *RA (FK4-NO-E)*, no frame
  of this menu is checked and Galactic and Ecliptic are greyed out, and a catalogue overlay
  is refused with a message, since it cannot be placed without a conversion), and a
  header with neither is taken as ICRS. Your choice in this menu then wins for
  the window.
- *Sexagesimal*, *Decimal*: the coordinate format.

When the header has `BMAJ` and `BMIN` (and optionally `BPA`), the beam is drawn
as an ellipse in the bottom-left corner.

The axes rows of *Inspector ▸ Properties* (*Axis 1* to *Axis 3*, in the *WCS*
section after *Status*, in the same label-and-value rows as the cube window)
list each axis as its `CTYPE`, its `CUNIT` and its step. A window shows one plane, so every axis beyond the two sky axes is
marked *collapsed*, for example *VRAD (m s-1, collapsed)*: it is a coordinate of
the plane, not the unit of the values (that is *Unit*, below).

*Inspector ▸ Properties* shows the *Unit* and the *Beam* (the same rows exist in
the cube viewer):

- *Unit*: `BUNIT`, or, when the header has none, the unit read from `TEMPSCAL`,
  `BTYPE` or `LABEL` marked *(no BUNIT)*; the tooltip says which keyword it
  came from. Spectrum axes say the same (*Intensity (K, no BUNIT)*). It follows
  the selected layer: another layer shows its own `BUNIT`, read from its header
  (the *(no BUNIT)* inference applies to the base image only). When the header
  has no `BUNIT`, *Set unit…* states it (K, Jy/beam, mJy/beam…; nothing is
  converted): the colour bar, readouts, statistics, spectra, moments and
  exports use it from then on, shown *(typed)*, and products written to FITS
  carry it as `BUNIT` with a `COMMENT` saying it was typed. It is kept with the
  file, not written into it; *Edit…* changes it and *Clear* forgets it. A
  `BUNIT` in the header cannot be overridden.
- *Beam*: the size and where it came from, *(header)* or *(set by user)*.
  When the header has no complete beam, *Set beam…* asks for the major axis,
  the minor axis (same as major if left at zero) and the position angle, in
  arcsec and degrees. The beam is kept with the file, so per-beam quantities
  and their errors use it in every later session; *Edit…* changes it and
  *Clear* forgets it. A beam in the header cannot be overridden.

## View menu

- *Show WCS Axes*: ticks with sky coordinates along the bottom and left edges
  of the view, following pan and zoom. The axes run the whole frame of the
  view, not only the image: zoomed out or panned past the border (or over a
  layer larger than the first), the ticks go on, reading the coordinate of
  the point under them, through the file's own projection and rotation (read
  from its header), so the labels stay right tens of degrees from the image;
  the cursor readout uses the same projection. Where that point is not on the
  sky (outside a SIN disc, beyond a pole) the tick is left blank. Every layer is placed on the grid
  of the first one, so the axes always follow its WCS. When the image is
  small, only every second or fourth x label is written so they do not overlap.
  Each tick is labelled with the coordinate of the point where it sits, in the
  frame chosen in the *WCS* menu. When that frame is rotated against the file's
  own (an equatorial image shown in Galactic coordinates), the pixel axes are no
  longer lines of constant longitude or latitude: the ticks are exact where they
  are drawn, but a straight line from a tick across the image does not follow
  that coordinate.
- *Blink Layers*: alternates the visible layers (with fewer than two visible it
  uses all of them) every 250 ms (the *Blink / Compare* card sets the
  interval, 50 to 1000 ms). Needs two layers. When it stops, the layers you had
  on are back.
- *Step Through Layers*: shows one layer at a time; see
  [Layer sets](#layer-sets-step-swipe-panels-blend-and-blink). The same switch is the *Step*
  segment of the *Compare* control above the layer list.
- *Swipe Layers*: a divider across the image with one layer on each side; see
  [Layer sets](#layer-sets-step-swipe-panels-blend-and-blink). The same switch is the *Swipe*
  segment of the *Compare* control.
- *Compare in Panels*: cuts the window into panels, one layer in each, on one
  camera; see [Layer sets](#layer-sets-step-swipe-panels-blend-and-blink). The same choice
  is the *1 / 2 / 4* strip above the image.
- *Blend*: sums the colours of the visible layers instead of painting each over
  the one below (see *Blend and colour by wavelength* below). The same switch is
  the *Blend* segment of the *Compare* control above the layer list.
- The *Compare* control (*Overlay | Blend | Swipe | Step*) is the one place on the
  left that chooses how the layers are shown together: *Overlay* paints each over the
  one below, the others are the modes described below. *Blend*, *Swipe* and *Step*
  are greyed, with the reason in the tooltip, while the window has one layer.
- *Colour by Wavelength…* (greyed until *Blend* is on): switches the tool on; its
  layers and *Apply* are a block of the right Inspector's *Parameters* tab. *Apply*
  gives the layers you pick black-to-colour maps (N images, N hues from red to
  blue). The *Colour by wavelength* button of the Blend block under the *Compare*
  control switches the tool on too.
- *Inspector Panel*: shows or hides the Inspector.
- *Colour Map Panel*: shows or hides the colour map editor as a panel under the
  image (also the *Colour map* button at the right of the toolbar). See
  [Colour map and stretch](#colour-map-and-stretch).
- *Diagnostics*: the application log, including load errors and WCS repairs.

## Colour map and stretch

- *Color map*: the colour table, with a preview of each.
- *Edit*: the 2-D LUT editor, in a window of its own. Drag the Min and Max
  lines on the histogram or type them; the colour map and the scale (Linear,
  Log, Sqrt, Square, Power γ) are set here, and *Apply* sends them to the layer.
- *Colour Map Panel* (*View* menu, or the *Colour map* button in the toolbar):
  the same editor as a panel under the image, so no window covers the data. It
  edits the selected layer as you change it, with no *Apply*: a colour map or a
  scale choice, a Min or Max typed in (applied when you leave the field), a line
  dragged on the histogram (applied when you let go). Select another layer and
  the panel shows that layer's range and stretch. Its title names the layer.
  *Close* or the toggle hides it; *Open in window* puts the editor back in its
  own window. Once you have opened the panel, *Edit* opens the panel too; use
  *Open in window* to make *Edit* open the window again. The choice is
  remembered for the next image; an image always opens with the panel closed.
- Layer opacity: blends the selected layer over those below.
- Dragging with the left button on the image changes the colour range of the
  selected layer, the one the colour bar and the *Edit* editor show: the
  horizontal motion widens or narrows the range, the vertical motion moves it up
  or down. There is no second window/level state behind it. Pan with the middle
  button, or with Shift held while dragging with the left one (a trackpad or a
  Magic Mouse has no middle button), and zoom with the wheel or a two-finger
  scroll. The cube's 2-D panes and the compare panes work the same way. With a
  tool armed (Region, Ruler, Annotate, Probe) a Shift-drag belongs to the tool and does
  not pan; the wheel and the middle button still zoom and pan, so the image can be
  framed while drawing (the same while a box is drawn for a VLKB overlay). A left
  press made while another button is held, during a pan for instance, draws nothing.
- *View ▸ Reset Display* brings the selected layer back to a linear stretch and
  to the autoscaled range it opened with. The colour map, the opacity and the
  camera are kept.
- `r` or *Shift+R* fits the whole image inside the axes again, in every panel when
  *Panels* is on. No click on the image is needed: the key works with the pointer
  over it, or anywhere in the window outside a text field or a list. Linked views
  follow. The colour range is kept. The other single keys of the underlying graphics
  library (`3` for stereo, `w`, `s`, `p`…) do nothing.

The colour bar's labels are the data values at five evenly spaced places along it, for
every scale (Linear, Log, Sqrt, Square, Power). A scale that crowds most of the colours into a
small part of the range, such as a Power of 0.1, crowds the values too: they are written with
three digits (as many decimals as a narrow range needs, so a Power over 833 to 834 still reads
833.6, 833.8, 833.9) and a label that would repeat the one below it is left out, so the bar reads
*833, 834, 881, 1673* and not *833.309, 833.310, 834.127, ...*.

The *Color map* list includes the single-hue maps *Purples*, *Blues*, *Greens*,
*Reds*, *Greys* and *Oranges*, which run from white to the hue, and the same
names ending in `_r`, which run from the hue to white. They are the ColorBrewer
sequential schemes, the ones most often used for simulation output on a light
background. The cube, point-cloud and VR pickers list them too.

Blank (NaN) pixels are transparent.

## Layer sets: step, swipe, panels, blend and blink

With several layers there are five ways to compare them, and each one is
driven by the layers' own boxes in the list.

- *Step*: *View ▸ Step Through Layers*, or *Step* in the *Compare* control
  above the layer list. One layer is shown at a time, the one selected
  in the list at first. The arrows next to the box, or PgDn and PgUp while the
  image or the layer list has the focus, show the next or previous layer (after
  the last comes the first). The layer on screen is named in the status bar and
  beside the arrows, and it is selected, so the layer settings are its own. The
  contours, regions and annotations of the other layers stay drawn, since they
  are placed by sky coordinates, not by the image. Turning *Step* off puts back
  the layers you had on. While it is on, a click on a layer's visibility box
  is remembered for then. Step turns Blink and Blend off, and the
  other way round.
- *Swipe*: *View ▸ Swipe Layers*, or *Swipe* in the *Compare* control. A line crosses the image, with one layer on each side of
  it; drag the line (the cursor changes over it) to uncover the other layer. It
  starts in the middle of what is on screen, with the base layer against the
  selected one (or, when the base is selected, the next visible layer). Each layer
  card shows two chips while it is on: click *L* or *R* on a card to put that layer left or
  right of the line (a layer already on the other side swaps places). The two icons under
  *Compare* make the line vertical (first layer on the left) or horizontal (the chips
  then read *T* and *B*, first layer above). Each
  layer keeps its own colour map, range and opacity, set on its card. The split is
  fixed to the sky, so it stays put while you pan and zoom, and the contours,
  regions and annotations stay drawn. The other layers are hidden while it
  is on, and come back when you turn it off. Swipe cuts a layer along its pixel
  rows and columns, so it is refused for a layer drawn rotated against the base.
  Swipe turns Step, Blink and Blend off, and the other way round. The colour bar
  beside the image is the one of the layer selected in the list.
- *Panels*: the *1 / 2 / 4* strip above the image (the same strip as the cube and
  particle windows), or *View ▸ Compare in Panels*. *1* is the plain
  window; *2* cuts it into two panels side by side, and a second click on *2* stacks them
  (the choice is kept; *View ▸ Stack Two Panes* is the same switch); *4* makes 2 × 2. Each panel has the header the panes of the cube
  and particle windows have: its title is a dropdown of the layers, the layer it shows
  (picking one that another panel shows swaps the two), and the ⤢ button makes that panel
  fill the view (the same button restores the layout). All the panels share one camera,
  so a pan or a zoom in any of them moves all of them and the layers stay aligned on the
  sky; each layer is already placed in the base image's plane, so nothing has to be
  linked. The active panel has the blue border and dot: click a panel (or its header) to
  make it active and select its layer, so the colour map, range and scale in the
  Inspector are that layer's. Regions, contours, annotations, catalogue sources, the sky
  axes and the probe cursor are drawn in every panel; the axes keep a right margin of half
  the widest x label, so the last x label is whole however narrow the panel. The mouse readout reports the base
  image under the pointer, in whatever panel it is. Each panel has its own colour bar
  right of its plot, inside the panel and never over the data, as tall as the picture (so it
  stays clear of the x axis and its labels, in a wide panel as well as a tall one; at least 60 px
  long, and it follows the picture as the panel is fitted, not a zoom or a pan you make afterwards), titled with its own unit
  (the brightness unit for an intensity map, degrees for a polarisation angle, rad/m^2
  for a rotation measure, none for a ratio or a spectral index); the plots are all the
  same size, so a panel whose bar is narrower keeps the room of the widest. A panel too
  narrow for its bar shows a slimmer one, and says so when it has to leave it out.
  Adding, removing or dragging a layer keeps each panel on its layer;
  with fewer layers than panels the extra panels stay empty, and with fewer than
  two layers the mode ends. The panels turn Step, Blink, Swipe and Blend
  off, and the other way round; the other layers are hidden while it is on and come
  back when it ends. Each panel's header has the *⤴* pop-out button of the cube and
  particle panes: it moves the panel's layer into a window of its own, with the layer's
  colour map, stretch, range and colour bar, and the panel keeps its place in the grid
  with a note saying *In its own window* (the layout does not re-flow). *⤵* in the panel
  or in the window, or closing the window, docks it back. The window is a display of that
  layer: it has its own pan and zoom, and the regions, contours, annotations and tools of
  the main view are not drawn in it. Changing the layout, ending the mode or removing the
  layer docks the panel. Viewport streaming of a very large image follows the view of
  the top-left panel.
- *Blend*: *Blend* in the *Compare* control, or *View ▸ Blend*. The visible
  layers are added in colour; see below.
- *Blink*: cycles the visible layers one after the other (any number from two),
  not only layers 0 and 1. With fewer than two visible, it cycles all of them.

There is no per-layer tick for these two: the visibility box is the only selector.

Blend and Blink are not part of a saved session: the image window does not save
its layers' state.

## Blend and colour by wavelength

By default a layer is painted over the ones below it, weighted by its
opacity (*Overlay*). A red, a green and a blue layer drawn that way wash each
other out, and where all three are bright the result is never white. With *Blend* on
(the *Blend* segment of the *Compare* control above the layer list, or *View ▸ Blend*)
the colours of the visible layers are added per pixel and clipped at full
brightness, and a layer's opacity is its weight in the sum. The visibility
box is the only selector: hide a layer to take it out of the sum. Layers keep
their own colour map, range and stretch; those are the channel controls of the
blend, and changing any of them on a layer's card updates the picture.

While *Blend* is on, a block under the *Compare* control holds *Colour by
wavelength* and *Save blend as PNG…* (one under the other, each as wide as the
list), with a line saying what they do. They are not shown in the other modes (the *View* entries are greyed, with the reason).
Switching *Blend* off closes *Colour by wavelength*.

The colour bar strip beside the image shows one small bar per blended layer,
named after the layer (a long file name is shortened in the middle), in place of
the single bar. The strip never takes more than a quarter of the window's width:
with many layers the bars go slim and, if that is still too much, stand in two or three
rows one above the other. A slim bar keeps every label that fits its height (three on a
short bar), a short name (the layer's name without the words all the layers share, so
"Hi-GAL Mosaic 160 um" reads "160 um") and its unit; hover it for the whole name (side strips only). A bar's top colour is the
colour the picture adds at that value, after the balance of *Colour by wavelength*.
*Publication Figure…* draws
the blend as it looks on screen, with the same bars beside the plot.
While *Blend* is on the picture is the sum alone: the layers themselves are
not drawn under it, so nothing outside the blend shows through where the
sum is empty, and the screen matches the saved PNG. Their visibility boxes
keep showing what you had on, and a change you make there is what comes back.
Switching *Overlay* back on restores normal blending and the layers you had on;
no layer is changed.

The sum is made on the base image's grid, from the layers as they are placed
over it (scale and rotation from their WCSs), with bilinear resampling. Pixels
where no visible layer has data stay transparent. A base image of more than
about 2.5 million pixels is blended at a reduced size for display; the saved
PNG is always at the base image's full size.

*Colour by wavelength* (the button in the Blend block, or *View ▸ Colour by
Wavelength…*) shows the layers in the Inspector's *Parameters* tab; tick the
ones to colour and drag them into order. Only the layers that overlap the base
image start ticked, so an image of another field is not pre-selected (tick it
yourself if you want it). When every layer's header gives a wavelength the list
starts with the longest on top, and a layer added while the tool is on is placed
by its wavelength too; once you drag a row yourself the order is yours, and a
layer added after that joins at the end. Add images with *+ Add layer…* in the
layer list; the list follows layers added, renamed or removed while the tool is
on. Switch the tool off (*View ▸ Colour by Wavelength…* again) to take the block
away: the colours stay on show, because they are the layers' own display state
(their colour maps), and the status bar says so.

*Apply* gives the ticked layers a black-to-colour map in list order and full
opacity; N images get N hues from red (the longest wavelength) to blue. With
three images the maps are *PureRed*, *PureGreen* and *PureBlue*; with two, red
and blue; with four or five, red, yellow, green, cyan and blue by hue; beyond
five the hues repeat, starting with magenta (*PureMagenta*). Put the longest
wavelength first. Layers you leave unticked are hidden.

With more than three hues the primaries are not used equally: five hues (red,
yellow, green, cyan, blue) put green in three of them, so a bright pixel would
come out a washed-out green rather than white. *Apply* therefore also fixes a
balance for the set it coloured: if the hues' top colours add up to totals T_R,
T_G, T_B, colour channel *c* of those layers is multiplied by
min(T_R, T_G, T_B) / T_c, which never brightens a channel (with five hues green
is scaled to 2/3), so the red, green and blue totals are equal. Three, four and
six hues are already balanced and are not changed. The balance belongs to the
applied set, so hiding a band to inspect it does not change the colours of the
others; running *Apply* again recomputes it. A layer whose colour map you change
by hand (even to another hue) or that the tool did not colour is not balanced.
The colour bars beside the image, the saved PNG and the Publication Figure all
use the balanced colours.

Afterwards set each layer's range and
stretch on its card (select the layer, then *Edit* or drag on the image); you
can change a map by hand at any time, for example to use a different hue for
one band.

*Save blend as PNG…* in the Blend block (also *File ▸ Export ▸ Save Blend as
PNG…*) writes the blend at full resolution, the pixels only, with transparency
where there is no data.

The single-hue maps that run from black to the hue, for composites, are
*PureRed*, *PureGreen*, *PureBlue*, *PureCyan*, *PureMagenta* and *PureYellow*.

## Overlays list

One row per overlay drawn on the image (catalogue sources, labels,
polarisation vectors, WCS axes, annotations), each with its object count. A
row is a switch, the same one as the matching menu entry; it is greyed out
when nothing is loaded.

## Tools menu

The *Tools* menu and *Inspector ▸ Analysis* list the same tools in the same
groups.

### Tools ▸ Spectral

- *Extract Spectrum*: only in dynamic-spectrum mode. Collapses the waterfall
  over the selected region's bounding box, or over the whole image when no
  region is selected.

### Tools ▸ Regions

- *Box Region Stats*, *Circle Region Stats*, *Polygon Region Analysis*,
  *Annulus Region Analysis*: arm a region shape. Drag on the image (polygon:
  click the vertices, double-click to close).
- *Point Region*: click a pixel for its value and position, also inside a region (a click
  on a region's edge or handle still selects it). The same holds for the *Line* and *Path*
  shapes and for *Profile*: a drag that starts inside a box draws the line, it does not move the box. It is kept in the region
  list and written to region files. Lines and polylines are drawn with *Tools ▸
  Measure ▸ Profile* (below), or with the *Line* and *Path* shapes of the mode strip's
  *Region* mode.
- *Estimate Noise…*: the RMS and σ_MAD of the image over its source-free
  pixels (below).
- *Region Properties…* edits the selected region (it is not an analysis, so it is not in this
  list): double-click the region, right-click ▸ *Properties…*, or *Edit ▸ Region Properties…*.
  *Undo Region Edit*, *Redo Region Edit* and *Delete Region* are in the *Edit* menu too; the
  right-click menu of a region has *Properties…*, *Analyse*, *Background Region* and *Delete*.
- *HI Mass*: the distance for the HI mass of a region on a moment-0 map,
  typed in *Inspector ▸ Parameters* with the formula
  M_HI = 2.356 × 10⁵ D² S under it. Greyed unless the map shown is an HI flux
  (Jy/beam km/s, Jy km/s and the like).
- *Import Region (CRTF/DS9)…*, *Export Region (CRTF/DS9)…*: read and write
  region files.

While you drag, a box in the bottom-left corner shows the running sum (Σ) and
mean (μ) in the unit of the image, for example `Box 1 · Σ 3.67e+08 MJy/sr · μ 3527
MJy/sr`; on regions over about 200 000 pixels these are sampled and marked
`≈`. The numbers are those of the base layer: with more than one layer (always in
panels) the box names it, for example `Box 1 · Hi-GAL Mosaic 160 um (base) · Σ …`,
because the other layers hold other values under the same region. A cutout from the
archive is named by its label (`Hi-GAL Mosaic 160 um`), without the position and the hash its
file name carries; in a narrow panel the name is shortened, then moved above the numbers,
then left out, but the numbers and their unit always show. A point reads the
displayed pixel nearest to it, also on an overview, where it falls between sampled
pixels. On release, the *Region Analysis* window gives count, minimum, maximum,
*Sum* (the plain sum of the pixel values, in the image's unit, for example
Jy/beam; the flux is that sum divided by the beam area, see *Flux* below), mean, median, *Std dev*
(about the mean), *RMS (√⟨x²⟩)* (about zero, what CASA `imstat` calls rms; the
two differ by the mean, so a region on a source with a pedestal has an RMS
well above its standard deviation) and σ_MAD (1.4826 × the median absolute
deviation). A *Peak* section gives the maximum and its position: the pixel
(0-based, as in the probe readout) and the sky position in the frame and format
set in the WCS menu. For an unresolved source the peak in Jy/beam is its flux
density. The window opens as a tab of the [result row](#result-plots) under the image,
named *<region> stats* (the sections stand side by side and long ones fill several columns, so a region's numbers fit the row without scrolling (the row opens tall enough for them, up to 60 % of the window); notes are paragraphs under them, and a popped-out tab reflows to the width of its window): one tab per region (measuring the region again replaces its tab,
measuring another adds one, so regions can be compared), and deleting the region closes
its tab. The tab takes the region's new name when it is renamed, and says so when the
region was moved or resized after the measurement. The same figures are in the product's
parameters in Session Data (and in an exported recipe), and the region's row there keeps
its Σ / μ line. A double-click on that row brings the
tab back.
When the view is reduced, or the region reaches beyond the loaded
part of the image, these are computed on the full-resolution file, and the
subtitle says what they were computed on, and which layer (the base) when the window
holds several. Mean, median, *Std dev*, RMS and σ_MAD carry the unit like the sum and the
peak, in the window and in the product's parameters. Quote these figures, not the live
readout. *Flux* gives the beam size and area Ω = π·BMAJ·BMIN/(4 ln 2) in
pixels when there is a beam, the region's flux with its error in the unit the
image allows, and the peak SNR in σ_MAD: Jy (or Jy km/s on a moment-0 map) for
Jy/beam, Jy/pixel and MJy/sr images; *Mean W* and *Σ W ΔΩ* in K km/s arcsec²
for an image in K, which is not converted to Jy; no flux, with the reason, for
an unknown unit or a Jy/beam image without a beam. The rules, the error and
the background are those of the cube viewer ([Region flux](region-pv-noise.md#region-flux-and-hi-mass)):
a background region's mean is subtracted and its error added, or the noise of
the loaded pixels gives the error, and a map that looks masked gets a
warning. A map integrated over frequency stays in Jy Hz here (an exported map
carries no rest frequency). On a moment-0 map, *HI mass* follows at the
distance set with *Tools ▸ Regions ▸ HI Mass*. With Stokes layers
loaded, per-Stokes values follow (integrated Jy over the same beam area, mean PA in degrees, mean
P/I in percent).

**Point and line regions.** A *point* is read at once: the window gives the
value at the pixel (or says it is blank) and its position, pixel and sky. A
*line* is drawn by dragging from one end to the other; on release a *Profile
Along Path* window plots the value along it against the distance from its start
in arcsec (pixels when the image has no sky coordinates). The profile is sampled
every pixel along the line, by bilinear interpolation, from the file at full
resolution whatever the view's level; a sample off the image or touching a blank
pixel is left out. The window's *Save PNG* and *Save CSV* write it. Lines are
listed, moved, reshaped and deleted like the other regions; *Region Properties…*
sets the ends by numbers.

**Paths and the profile along them.** *Tools ▸ Measure ▸ Profile* is one tool for a
straight line and for a polyline. Switching it on arms the drawing and shows its
settings in *Inspector ▸ Parameters*: *Draw* chooses *Line* (drag) or *Polyline* (click each
vertex, double-click or right-click to finish), and a path drawn is read at once. It is
listed as *Line n* or *Polyline n*. Starting a region, the ruler or the probe switches
the tool off, as they do each other. Drag a vertex to move it, drag the path to move it
all; right-click on the path for *Add Vertex Here* and on a vertex for *Remove This
Vertex*, or type the vertices in *Region Properties…*. The settings are the path it
cuts along (the selected line or polyline), the *Sampling width* in pixels (with the
arcsec it is, once a profile has been taken: 1 reads the pixels on the path;
more averages that many parallel cuts, one pixel apart, across each leg), and
*Measure*. The plot has the distance along the path in arcsec on the horizontal
axis and the value in the image's unit; a straight polyline through collinear
vertices gives exactly the profile of the line between its ends. Each profile is
also kept in *Session Data* with the path it was taken on. A path in the file
formats: ds9 `segment`, CRTF `polyline`. *PV in linked cube* (same page) cuts a
PV diagram along the path in the cubes of the Link Views group.

**Estimate Noise.** *Tools ▸ Regions ▸ Estimate Noise…* gives the RMS (√⟨x²⟩)
and σ_MAD of the image over pixels with no source in them, from the file at full
resolution. With regions marked as *background* in *Region Properties…* it
averages their values and lists each region's own beside the average and the
scatter between them, so that a region sitting on faint emission shows as the
odd one out; with none (or if you choose it) it clips the whole image at 3σ
about the median, iterating, in blocks (memory stays bounded on a 10⁴ × 10⁴
image; a sample of at most 4 million pixels fixes the window, and every pixel
is then measured inside it). For a Jy/beam image the window also gives the beam
area in pixels and the same noise per pixel, in Jy/pixel (Jy/beam divided by
the beam area): for an image in another unit the conversion is not shown. The numbers
open as an *Image Noise* tab of the [result row](#result-plots); estimating again
replaces that tab.

The regions are also listed in *Session Data*, under a *Regions* node, where
each can be selected, hidden, renamed, deleted or exported
([Regions in Session Data](region-pv-noise.md#regions-in-session-data)).

Selecting, moving and reshaping regions, typing positions in a sky frame, the
file formats and linked 2-D views are described in
[Regions, PV diagrams and noise](region-pv-noise.md).

### Linking to a cube

- *Linked* (the button at the right of the mode strip's row, also *View ▸ Link
  Views*): joins the Link Views group of the cube windows. Pan, zoom and cursor then
  follow between this image and the cubes that have Link Views on, by sky coordinates.
  It is greyed until a cube window is open.
- *Send Selected Region to Linked Cube*, *Send All Regions to Linked Cube*:
  copy regions to the cube's slice, placed on the same sky.
- *Extract PV in Linked Cube*: cut a PV diagram in the cube along the selected
  line region. Right-click a line region for *Add Vertex Here* and *Remove This
  Vertex*.

See [Link an image and a cube](publication-output.md#link-an-image-and-a-cube).

### Tools ▸ Catalogue

Needs a celestial WCS.

- *Load Catalogue Overlay…*: draws the sources of a delimited text table
  (`.csv`, `.tsv`, `.txt`) with `RA` and `DEC` columns in degrees. A `.reg` or
  `.crtf` file chosen here is read as regions.
- *Cross-match with Catalogue…*: queries *Catalogue* (`simbad`, `2MASS`,
  `NVSS` or `FIRST`) around the image and overlays the sources that fall on
  valid pixels. *Search radius* is in arcseconds; the search always covers at
  least the image half-diagonal. At most 500 sources are kept, spread evenly
  over the field, and the result says when it was truncated. Every column the
  catalogue returns is kept and appears in the table and in *Export Catalogue…*
  (a unit is part of the column's name, as in *Jmag [mag]*); SIMBAD is also asked for
  the object type, spectral type, parallax, redshift and the V, B and K
  magnitudes. The backend must have network access. Catalogue coordinates are equatorial: switch *WCS ▸
  FK5* to compare them with the table.
- *Show Catalogue Overlay*, *Show Catalogue Labels*: show or hide the markers
  and the names of the selected overlay without unloading. The source selected in the table or on the
  image always shows its name, in the colour of the selection ring, bold and on a
  dark plate, whatever *Show Catalogue Labels* says; the other labels keep the
  overlay's colour.
- *Clear Catalogue Overlay*: removes the selected overlay, its markers and its table
  tab; the other overlays stay. *Clear All Catalogue Overlays* removes every one.
- *Overlay VLKB Compact Sources*, *Overlay VLKB Filaments*, *Overlay VLKB
  Bubbles*: arm a pick (the button reads on, the cursor is a cross and the hint over the
  image says so), then query the VLKB over a rectangle you drag, or over the whole image
  footprint with one click, and overlay the result. Click the button again, press *Esc*
  or choose another tool to cancel the pick.
- *VLKB Catalogue Query…*: preset or hand-written ADQL queries on the VLKB
  catalogues over a Galactic box prefilled with the footprint.
- *Export Catalogue…*: writes the overlay to CSV, with the sky frame named in
  the header, and every column the catalogue has; the radius, angle and outline columns
  are written only when some exported source has a size or an outline. When some sources are hidden (see
  below) it asks whether the file holds the shown sources only or all of them.

Several catalogue overlays can be on the image at once, for example the VLKB
compact sources on top of the VLKB filaments, or a file next to a cross-match. Each
load is its own overlay with its own row under *Overlays* in Session Data (name,
check box, colour, *Show Labels*, *Remove*) and its own tab above the table, in a
colour of its own; loading the same catalogue again (the same file, or the same query)
replaces that overlay, keeping its row, colour, visibility, labels and the bands you
switched on, instead of adding a copy. Two files of the same name from different folders
are two overlays, the second named with its folder. *Selected overlay* means the tab that is current
or the row that is selected: the Tools entries above, *Fit SED* and *Export
Catalogue…* act on it. A click on the image selects the nearest source of any
visible overlay and selects that overlay too. *Publication Figure…* draws every
visible overlay (the *Catalogue overlays* option of its *Overlays* tab); when together
they have more outlines than the backend draws, the large ones are thinned evenly and the
dialog says which. Hiding an overlay also deselects its source.

In a band-merged VLKB catalogue the *Catalogue overlay* block of the Inspector lists
the bands present. The check box shows or hides a band; click the swatch or the
band's name to choose its colour. The choice is remembered for the next session and
is used on the image and in the publication figure. *Reset colours* gives every band
its default again.

The sources are listed in a table under the image. The columns are as wide as
their contents and the free width stays empty after the last one. Click a row to highlight
the source, double-click to zoom to it, right-click for *Fit SED of this
source…* and *Zoom to this source*. The *Shape* column is the drawn shape
(*Point*, *Ellipse*, *Polyline*); an object type that a catalogue gives is a column of its
own. *Size* and *Angle* are there only when some source has a size, so a point catalogue
or a cross-match has neither. The table, the file formats and the VLKB
catalogues are described in [Catalogues, HiPS, and SAMP](catalogues-hips.md);
fitting in [SED fitting](sed-fitting.md).

To keep only some sources on the image (for a figure, say), pick them: Cmd-click
(Ctrl on Linux and Windows) or Shift-click rows of the table, or Cmd-click sources
on the image, each picked source getting a selection ring. Then right-click in the
table for *Show only selected (N)*, *Hide selected (N)* or *Show all sources*. A hidden
source is not drawn, labelled or picked, and is left out of *Publication Figure…*; it
stays in the table, in grey italics with "(hidden)" after its name, and in the export, so it can be brought back. The overlay's
row in Session Data and its tab then read *12 of 788 shown*. Reading the same catalogue
again (the same file, or the same query) keeps the same sources hidden.

### Tools ▸ Contours

- *Show Contours*: contours of the image itself (the image the window was opened
  on). Their settings are in *Inspector ▸ Parameters* while the tool is on (see
  below). Contours of the other layers are started from the *Contours of* box.
- *Contours of Another Image…*: contours computed from another FITS image (for
  example a radio moment 0 over an optical image), drawn where its WCS puts it on
  this image. They start at 3, 5, 10 and 20 σ of that file, in one colour, and at
  -3 σ, dashed, for a radio image (Jy/beam, or a beam in the header). Where σ
  says nothing about the file (it is zero outside a mask, or the values are all
  positive, as in a density from a simulation) they start at eight logarithmic
  levels between the 5th and the 99.5th percentile of its positive values, and
  the panel says so. Several
  can be stacked; the *Contours of* box at the top of the Parameters tab
  chooses which set the settings below are for, so another file's contours take
  the same controls as the image's own.
- *Export Contour Lines…*: writes the contour lines that are drawn, not the image
  they come from, for every contour set that is shown, each with its own levels,
  colours and width (see below). The dialog asks for the format: a DS9 region
  file (`.reg`, polygons that open in DS9 and CARTA) or a table of vertices
  (`.csv`).
- *Clear All Contours*: removes every contour set, those of the layers and of the
  files, and switches the image's own off.

#### Contours from any layer

Every image layer in the layer list can have contours of its own, shown together
with those of the other layers over whatever is on screen. A layer's contours are
placed by the layer's WCS, as the layer itself is, so a layer on another pixel
grid or turned against the first lines up with it.

1. Turn on *Show Contours* (or load a file with *Contours of Another Image…*): the
   contour settings appear in *Inspector ▸ Parameters*. With more than one layer
   or set, the *Contours of* box shows at the top.
2. The box lists *This image* (the first layer), every other layer by the name
   the layer list shows, and then the contour files. It follows the layer list:
   click a layer there and the box moves to it.
3. A layer that has no contours yet is listed as it is. Pick it and tick *Show
   contours*: they start with the usual levels (3, 5, 10, 20 σ of that layer
   for a radio image), and the settings below are for them alone. Pick another
   layer and do the same: the sets are drawn together, each with its own levels,
   smoothing, colours and width.
4. *Show contours* shows or hides the set that is picked; a hidden set is listed
   as *(hidden)* and keeps its settings. *Delete* (next to *Show contours*) removes that set
   alone (for *This image*, it also switches them off and the next *Show
   Contours* starts again from the usual levels). A layer taken out of the layer
   list takes its contours with it.

*Show Contours* in the Tools menu and the toolbar is always the contours of *This
image*; turning it on moves the box there.

From a cube viewer, *Tools ▸ Overlay Slice on an Open Image* sends the current
slice here as a contour overlay. It starts from the usual levels, like any other
set, is listed in the *Contours of* box under the name of the slice, and is
edited the same way.

The contours have no controls anywhere else: not in the layer list, not in a row
menu and not in a dialog. The *Contours of* box, the *Show contours* box, *Delete*,
the settings and *Export Contour Lines…* are one block, the same in the cube viewer
(see [Cube viewer](cube-viewer.md#contours)).

The contour settings are the same in the image viewer, for contours from
another file, and in the cube viewer's slice and maps (*Show Contours* there):

| Setting | What it does |
| --- | --- |
| *Levels* | How the levels are chosen. *Count, Lower to Upper*: *Count* levels from *Lower* to *Upper*, both included. The image's own contours, and a cube's slice contours, start with *Lower* and *Upper* at the range of the colour bar, not at the data's minimum and maximum (one compact peak far above the rest would leave a single tiny contour); they follow the colour bar until you type a bound. A cube's slice contours start as *n × σ of the noise* (3, 5, 10, 20 σ, the usual choice for a line cube; the noise is the one *Estimate Noise* measured, else that of the channel on screen), or as *Count* levels over the slice's colour range when you locked that range. Levels or bounds you set yourself are kept. *n × σ of the noise*: multiples of the noise *σ* (default 3, 5, 10, 20; a negative multiple such as -3 is a level below zero), with *Also -n σ* for the negative levels. *Logarithmic*: *Count* levels spaced geometrically from *Lower* to *Upper* (both above 0). *List*: the levels you type, separated by commas. |
| *Noise σ* | The noise for the σ levels, in the unit of the data. *Estimate* fills it. For the image's own contours it is the sigma-clipped RMS of the whole image, the number *Tools ▸ Regions ▸ Estimate Noise…* reports; for another file, or when the image is not open on the backend, it is 1.4826 × the median absolute deviation of the pixels, which bright sources hardly move. In the cube viewer it is the noise of the channel on screen. |
| *Smooth* | A Gaussian smoothing of the pixels before they are contoured, with its σ in pixels or in arcsec. The image itself is not changed, and blanked pixels stay blank. *Off* leaves the pixels as they are. |
| *Colour* | *One colour* (a picker), *Colour map over the levels* (a map spread over the levels, lowest to highest), or *Colour per level* (colours typed lowest first, repeated when there are more levels than colours). |
| *Line width* | In pixels. |
| *Dash negative levels* | Draws the levels below zero as dashed lines. |

Under the settings the panel lists the noise and the levels in use. If the
settings give no levels (an unknown noise, a list that is empty, a
logarithmic range that reaches 0) the reason is shown under the settings and
nothing is drawn.

An image of more than four megapixels (a 10 000 × 10 000 continuum image, for
example) is contoured on one pixel in every n along each axis, so that the
contours appear at once; the panel says so ("Large image: ..."). The contours
are built in the background and the previous ones stay on screen until the new
ones are ready. The dashes of the negative levels are a length on the screen,
and follow the zoom.

*Export Contour Lines…* writes the lines of every set that is shown (the image's, the
layers' and the files', each with its own style) as a DS9 region file, a polygon for each
closed contour and a segment for one that leaves the image, each with its
colour, width, dash and its level as a tag (for levels in σ also the noise,
`sigma=`, and the multiple, `n_sigma=`); or as a table of vertices (CSV: level,
line number, whether it closes, vertex, and the two coordinates). The
coordinates are in the sky frame you pick (the frame of the window comes first)
or in image pixels (1-based); sky positions use the dataset's WCS on the
backend, so they need the image to be open there. The file loads in DS9 on top
of the same image. The lines are joined and sent in the background, with a
progress box that can cancel; the export is of the contours as drawn (on a
thinned image, the thinned ones), and refuses contours of more than two million
segments, which are mostly noise. A line that crosses a blanked (NaN) pixel is
cut there.

### Tools ▸ Measure

- *Pixel Probe* (⌘P / Ctrl+P, the *Probe* mode): click or hover to read the pixel
  value in `BUNIT` and its profile.
- *Profile*: draw a line (drag) or a path (click the vertices, double-click to finish) and
  the values along it are plotted (see *Paths and the profile along them* above). The hint
  over the image says which; *Esc* cancels. The plot's header reads *Profile along Line 1*
  and has no spectral-line buttons.
- *Ruler (Distance)*: click two points. A dashed line follows the pointer from the
  first click, with the distance read as it moves; the second click fixes it. The
  distance is shown in pixels and, with a WCS, in arcseconds, arcminutes or degrees
  (great-circle distance).
- *Angle (3 Points)*: click A (the end of the first arm), B (the vertex) and C (the end
  of the second arm); the lines and the angle at B in degrees follow the pointer once
  A and B are placed.
- A finished ruler or angle stays on the image, as a solid line, until you remove it: you can
  measure again, switch tools or pan and the earlier ones remain, as many as you like. Each is a
  row under *Overlays* in Session Data (`Ruler 1 · 20.5′`, `Angle 1 · 91.2°`) with a check box to
  hide it and *Remove* in its menu and on the Delete key. Right-click on a ruler or an angle on
  the image has *Properties…* and *Remove* too. There is no *Clear Measurement* button.
- *Measurement Properties*: *Properties…* in either menu, a double-click on the line, or a
  double-click on its Session Data row opens, in *Inspector ▸ Parameters*, the colour, the line
  width, the line style (solid, dashed, dotted) and the size of its reading, with *Bold* and *Halo*
  for the reading. A custom colour is used for the line and its reading; *Default* is the orange
  line with the yellow reading. Changes show at once, in every panel, and the last style you set
  is the start of the next ruler or angle (also the dashed line you see while placing it). A
  measurement carries its style to the new window when the image is replaced; the Publication
  Figure does not draw measurements.
- While a ruler, an angle or an annotation waits for a click, a line at the top of the
  image says which click is next. *Esc* cancels the one being placed and nothing else (a
  second *Esc* leaves the tool); the ones already on the image stay.
- Delete or Backspace with the image in focus and no region selected removes the measurement
  being placed, else the ruler or angle selected in Session Data (the only one, when there is
  just one); with a region selected the key deletes the region.
- *Clear All Measurements*: removes every ruler and angle.
- Placing a note or an arrow never changes the colour range, whether you click or drag.
- *Clear Statistics* on a region (its row in Session Data, or a right click on the region in the
  image) forgets its numbers and hides the Σ / μ box in the bottom-left corner; the box returns
  when the region is moved, another is selected and this one selected again, or it is measured
  again.

### Tools ▸ Statistics

- *Pixel Histogram*: 256-bin histogram of the base layer, in the unit the
  window shows (the horizontal axis names it), with two markers, Low (red) and
  High (green), that are the colour range. Drag a marker on the plot and the
  image follows while you move; a marker stops at the other one, and the labels
  stay inside the plot whatever the range. The histogram follows the layer
  the colour bar is on (select another layer and it counts that layer's pixels in
  its unit), the markers follow the colour-map editor, and changing the display
  unit counts the pixels again. A marker stays inside the plotted range;
  with *Clip* on, the view widens to keep a colour-range end you set beyond the 99.5 % value on
  the plot, so it can be dragged, and the far outliers stay out. An end still at the data's
  minimum or maximum (the default) does not widen it: it is drawn at the edge of the plot with
  its value in the label. On a logarithmic stretch the low end of
  the colour map cannot be zero or negative: the marker keeps the value you gave
  it, and a dotted line with *colour map from …* in its label shows where the map
  really starts. `Clip to 0.5–99.5 %` bins over a robust range (on by default); *Log
  counts* uses a logarithmic count axis. It opens in the result row (below).
- *Gaussian Components*: fits elliptical Gaussians to the selected region
  (position, size, position angle and flux with errors, sizes with the beam
  taken out), draws them as ellipse regions and opens the model and residual
  as layers. See [Gaussian components of a
  region](region-pv-noise.md#gaussian-components-of-a-region).

### Result plots

Every plot a tool of the image window draws, and the numbers of its tools (region
statistics, the noise estimate, a result reopened from Session Data), opens as a tab in one row
under the image (the cube, the 3-D catalogue and the vector-field windows have the same row):
the row / column profile of
the pixel probe, the profile along a path, the pixel histogram, an extracted
spectrum, the angular power spectrum, a pulse profile, the CO isotopologue (LTE) results,
the table of a Gaussian-components fit and the SED of a catalogue source. The row stays hidden
until the first plot, takes about a quarter of the window and keeps the height
you drag it to: grab the divider above the row (a thin bar that turns blue under
the pointer) and move it.

- A tab is switched to with a click. Its **✕** closes it, and a closed plot is
  deleted with the curves it held; its Session Data row stays. Removing the
  row of a spectrum or a path profile closes its tab too.
- **Pop out** (the button on the right of the row's title, the tab's
  right-click menu or a double-click on the tab) moves the plot into a window of
  its own, for a second screen. *Dock in the window* in that window, or the row's
  title menu, puts it back as a tab. Closing the window closes the plot.
- One plot per subject: asking again for the histogram, or for the profile of
  the same path, replaces the tab. Two different paths give two tabs. A result
  that has a Session Data row (LTE, a fit table, a SED with its fits) is shown
  again by that row's box or a double-click, and *Remove* closes its tab. LTE and
  the fit table add a tab per run, so runs can be compared. The
  tab of a SED holds its photometry and fits: its **✕** puts it away (a click on
  the source again, or a fit's row, brings it back as it was) and removing the last
  row of its fits deletes it. A SED of the same source with other photometry is another tab.
  Only a real pop-out is a separate window.
- The row's title menu (*Results ▾*) lists the open plots and numbers, then the plots this window can
  open but has not: *Pixel histogram*, *Row / column profile*, *Profile along a path*,
  *Angular power spectrum* and, for a dynamic spectrum, *Extracted spectrum* and *Pulse
  profile*. Choosing one runs what the Tools menu entry of that plot does (for the
  profile along a path and the power spectrum, that switches the tool on and its
  settings appear in *Inspector ▸ Parameters*). One that cannot be opened now is
  greyed with the reason after it, for example *(no image)*, *(needs the image on a
  backend)* or *(set a period first)*. The menu ends with *Close all plots*.
- A tab that holds several plots (the row / column profile of an image) has a
  **Stacked** button in the row's title bar (and in its window's bar when it is
  popped out): the plots go side by side or one above the other. The choice is kept
  between sessions and applies to every such tab. Until you choose, the shape of the
  place decides: side by side in the row, stacked in a window you make tall.

**Row / column profile.** The probe (*Tools ▸ Measure ▸ Profile*) plots the
pixel values along the row and along the column through the pointer, side by
side. With a celestial WCS a row that runs along the longitude (or a
column along the latitude) is plotted against it, in the frame of the readout,
and an axis whose coordinate falls with the pixel runs backwards so the plot
reads like the image. When the image is shown in another frame, or its header
rotates it, a row cuts across both coordinates: the axis is then the angular
offset from the pointer along the row (negative one way, positive the other, in
degrees, arcminutes or arcseconds as fits), and the title names only the pointer's
position. Without a celestial WCS the axes are in pixels. Leaving the probe for a region tool
keeps the plot as a tab, frozen at its last position, and the probe brings it back;
close the tab to end it.

### Tools ▸ Structure

- *Angular Power Spectrum*: P(ℓ) of the map with its fitted slope.
- *Skeleton / Voids*: traces filaments or voids and draws them on the map.

Settings are in *Inspector ▸ Parameters*; each run is a product. See
[Cosmology tools](cosmology.md).

### Tools ▸ Annotations

- *Add Text Annotation…*: type the text, then click to place it. The mode strip
  switches to *Annotate* and a line above the image asks for the click; *Esc*
  cancels.
- *Add Arrow Annotation…*: type an optional label, then place the arrow in either of two
  ways: press at the tip, drag to where the label goes and release; or click the tip and then
  click the label. The arrow follows the pointer in both. The line above the image
  says which gesture is expected; *Esc* or a right click cancels. A press and release within a few
  pixels is a click, and the label is then placed by the next click.
- Each note and arrow is a row under *Overlays* in Session Data (`Arrow 1 · bright knot`,
  `Text 2 · …`) with a check box to hide it, *Move…* (click where it goes now; *Esc* leaves it
  where it is) and *Delete* in its menu and on the Delete key. The *Annotations* count in the
  Overlays block of the left dock counts them. With *Annotations* switched off there, the rows
  are unticked and greyed (a tick would change nothing), and exported figures leave the
  annotations out.
- *Properties…* on an annotation (right-click it on the image or on its Session Data row, or
  double-click it) opens *Annotation Properties* in *Inspector ▸ Parameters*: the text, the
  colour, the font size, *Bold*, *Halo* (a shadow behind the text so it reads on any image)
  and, for an arrow, its width, line (solid, dashed, dotted) and head size. The colour, width,
  line and size fields are the ones of *Region Properties*. Changes show at once, in every
  panel; a field left at *Default* is the look an annotation had before it could be styled
  (yellow, bold, 14 px, 2 px wide, a head of 8 image pixels). The style you set last is the
  one the next annotation starts with (editing a note leaves the arrow fields of that style as they were). A note cannot be emptied: the field goes back to its last words, with a hint; delete the annotation to remove it. The dashes and the head are in image pixels, so they
  follow the zoom as the arrow does. The Session Data row takes the annotation's colour.
- *Clear Annotations*: removes them all.
- *Save Annotations…*, *Load Annotations…*: JSON file (default name
  `<fits-name>.annotations.json`), with each annotation's style; a file saved before the style
  existed loads with the default look. The Publication Figure draws the same colour, weight, halo and line
  style (the halo as an outline of the opposite tone). Units: the window draws the font size and
  the arrow width in screen pixels; the figure draws them as points at its print size. The head is
  in image pixels in both, so it is the same share of the picture in the figure.

### Tools ▸ Polarisation

These work on 2-D Stokes images loaded as layers, pixel by pixel in the
client. For full-Stokes cubes use the cube viewer
([Polarimetry](polarimetry.md)).

- *Load Stokes Q/U/V Companions…*: finds the Q, U and V files next to the
  Stokes I file (on the backend's filesystem) by their names, reports what it
  found and what is missing, and loads them as layers. You can locate missing
  ones by hand. Names with no extension work too (`AGN_SHORES_I` finds
  `AGN_SHORES_Q` and `AGN_SHORES_U`).
- *Compute Pol. Intensity (P)*: P = √(Q² + U²).
- *Compute Pol. Angle (PA)*: PA = ½ atan2(U, Q), in degrees from −90 to +90,
  north through east.
- *Compute Frac. Pol. (P/I)*: P / I, clamped to 0 to 1. Its colour bar shows no unit (it is a ratio); a polarisation angle reads deg, a rotation measure rad/m^2, P and debiased P the base's unit.
- *Compute Debiased P*: √(max(0, Q² + U² − σ²)), with σ the mean MAD-based
  noise of Q and U over the whole field; the layer name shows σ. For rigorous
  work use a per-pixel noise map.
- *Compute Spectral Index…*: α = log(S_B/S_A) / log(ν_B/ν_A) from two layers
  and their frequencies in GHz. Both layers must be on the same pixel grid;
  pixels with a flux ≤ 0 are skipped. For maps on different grids use
  *Combine ▸ Pixel Math / Spectral Index…* in the Data Hub, which reprojects
  the second map (beams are not matched: smooth both to a common resolution
  first). Two maps that do not overlap on the sky are refused; a partial
  overlap is computed and the result reports how much of the first map it
  covers.
- *Compute Faraday RM…*: fits PA = PA₀ + RM·λ² to three or more (Q, U, ν GHz)
  layer triplets; RM in rad m⁻². PA is not unwrapped, so the result is only
  right while |RM·Δλ²| < π/2 between consecutive frequencies; for larger RM
  use *Rotation Measure Synthesis…* in the cube viewer.
- *Show Polarization Vectors*: line segments along PA with length ∝ P. In
  *Inspector ▸ Parameters*: *Grid step (px)* (default 12), *SNR threshold*
  (P above N × the MAD-based σ of P, default 3.0) and *Length scale* (10 % to
  300 %). The orientation assumes north up and RA increasing to the left
  (`CDELT1` < 0); check it on a rotated WCS.

Each computed map is a new layer, usable with contours, regions and export.
Multi-channel Stokes cubes must first be reduced to 2-D maps in the cube
viewer (a single channel, or a moment 0 over a channel range); the procedure
is on [Polarimetry](polarimetry.md).

### Tools ▸ Products

- *Publication Figure…*: renders the map as a PNG on the backend, with a
  stretch (linear, log, sqrt, asinh, power), colour map, optional title, sky
  grid and a colour bar labelled with `BUNIT`. Saved in Workspace Exports. With
  several layers it first asks which one to draw: the selected layer is
  preselected, any other layer with a file can be picked (a smoothed or
  regridded layer, for instance), and the blend is offered when Blend mode is on
  (and preselected, as it draws what is on screen). The figure takes that layer's
  own colour map, range and stretch, and the dialog says at its top what it is
  drawing. The row it adds to Session Data records it (*Drawn from*), and opening
  the row draws the same layer again (it is found by its file, not its name); if
  that layer or the blend is gone, the selected layer is drawn with its own colours
  and range, not the ones the row stored. A layer other than the base image is drawn
  without the window's contours, regions and annotations (they are placed on the
  base image's pixels), and the dialog says so. A layer read from a cube shows one
  plane of it and is not offered.
- *Image Quality / Artifacts*: blanked fraction, dynamic range, noise, and
  striping and negative-bowl indicators. A striping value of 1 000 000 is the
  ceiling, for perfectly uniform bands. The numbers open in a result window
  like the other measurements, and the row it adds to Session Data reopens it.
  The row of a publication figure opens this dialog again with the options the
  figure was rendered with, so it can be changed and rendered again.

Both use only the first plane of data with more than two axes.

### Tools ▸ Export

- *Smooth / Regrid…*: Gaussian smoothing (*FWHM* in pixels, shown in
  arcseconds) and/or *Regrid (shrink)* by an integer *Factor*, computed on the
  backend and added as a layer. It works on the **selected layer**: the dialog
  names the image it uses (with its size and pixel scale) and, with several
  layers, lets you pick another one. The original is kept. The result is a new
  layer named after what was done (`Hi-GAL 500 µm · smoothed 36″`,
  `… · regrid ÷2`), with a row in Session Data that records the input and the
  parameters; to go back, remove that layer like any other. Blank pixels stay blank; the beam in the
  header grows with the kernel (in quadrature), and a Jy/beam map is rescaled
  so its integrated flux is unchanged. *Combine* chooses mean (surface
  brightness) or sum (per-pixel units such as Jy/pixel) for the regrid;
  *Automatic (from BUNIT)* decides from the header. SIP distortion terms are
  rescaled with the pixel size.

### File ▸ Save FITS As…

Writes a layer of the window as a FITS file where you choose. With several layers it asks
which one. When the layer is shown in another brightness unit than its file carries (see
[Display units](#display-units)), a note says that it is written in the unit shown (values and
`BUNIT`); a layer left in its own unit is written as it is. The message after the save names the
unit written. A name without `.fits` gets it (typing
`ov.fits` gives `ov.fits`, not `ov.fits.fits`, in this and every other save panel: a name
that ends in its extension twice is shortened to one, and when the shortened name is a file
that exists the window asks before replacing it), and
an existing file of that name asks before it is replaced. The panel opens in the folder last
used for FITS files, else next to the data, else in Documents, never in the folder the app was
started from; each kind of file (FITS, JSON, PNG, CSV) has its own last folder. A copy stays in Workspace
Exports, where the Data Hub's *Workspace Exports* panel can download, reopen or delete it.
*File ▸ Export ▸ Save Blend as PNG…* writes the blend (also *Save blend as PNG…*
in the Blend block under *Compare*).

## Display units

A map in Jy/beam and one in mJy/beam are compared in one unit. The *UNITS* section
of the left dock (also *View ▸ Units*) has *Show as*, the same control as the cube
viewer's: for a Jy-family `BUNIT` (`Jy/beam`, `mJy/beam`, `Jy/pixel`) Jy, mJy or
µJy with what stands next to the Jy kept; for kelvin, K or mK. It only scales
what is displayed; the file on disk is never changed. The colour bar, the
cursor readout, the region statistics, sums and fluxes, the line profile, the
noise estimate and the contour levels are in the unit shown. A colour range or
contour levels you typed keep their physical value when you switch, and the
image is read again in the new unit, where you were looking; a region
measurement still running is dropped (measure again), and an open profile is
labelled and plotted in the new unit. *Export to
Workspace as FITS…* writes the copy in the unit shown, with the matching `BUNIT`
(`uJy/beam` for µJy) and a `HISTORY` line saying the values were multiplied.
*Publication Figure…* is drawn and labelled in the unit shown (its colour range and
colour bar included), *Image Quality / Artifacts* reports its minimum, maximum, mean,
median and noise in that unit with the unit named, the *Pixel Histogram* axis names
it, *Export Contour Lines…* writes it with the levels (a `level_unit` tag in the DS9
file, `level[unit]` in the CSV heading), the peaks, background, residual rms and the model and residual maps of *Fit
Image* are in it, and a threshold or pruning level typed for *Skeleton / Voids*
is read in it.

*Show as* follows the selected layer, and each layer keeps its own choice (select another
layer and the row shows that layer's unit and what its file can be shown in; a layer whose
file has no `BUNIT`, and a map computed in the window, offer none). Choosing a unit for a layer
other than the base multiplies its pixels, its colour range and its contours in place, so its
colour bar, histogram, Colour map range, the blend and its RGB legend, *Save FITS As…* and the
polarisation maps made from it all use that unit; the base image is read again in its unit, as
above. While a layer is in another unit the window keeps a copy of its file's values, so any
chain of choices ends on exact values when you return to the file's unit; a unit in which a
value would overflow is refused with a message. The choice moves with the layer when its card is dragged and goes with it when it is
removed; it is not remembered for the next window (only the base's choice is). The cursor
readout, the region statistics, the profile and the other analysis tools read the base image
and name its unit, whichever layer is selected. A map
made from several layers (P, P/I, polarisation angle, debiased P, spectral index,
rotation measure) takes every layer in the unit the base is shown in, so P/I is the
same fraction whatever unit is chosen. A file with no `BUNIT` is exported from the unit
the viewer reads for it (K from `TEMPSCAL` or `BTYPE`, or the unit you typed). The
choice is remembered for the file on its backend (the same path on another
machine is another file), so the next window on it opens in the unit you
last chose; a unit typed for the file afterwards (*Set unit…*) ends it. The
section is absent when the unit is unknown: the backend decides what a unit
can be shown in, and a unit it cannot read is offered no conversion. The
velocity axes of a cube open in km/s; see
[Display units](cube-viewer.md#display-units).

## Dynamic spectrum mode

The viewer switches to this mode for a FITS image with one time-like axis
(`TIME`, `MJD`, `UTC`) and one frequency-like axis (`FREQ`, `FREQUENCY`,
`WAVE`, `AWAV`), for HDF5 beamformed files (`.h5`, `.hdf5`, `.hdf`,
`.bfdata`, including LOFAR BFData) and for PSRFITS files. HDF5 and PSRFITS
inputs are converted on the backend to a FITS file, `<source>.dynspec.fits`,
kept in the backend's cache (never next to the data, which may be read-only).
Sampling values missing from an HDF5 file default to 1.0.

In this mode the axes read *Time* and *Frequency* with their units, the
status bar shows a *Dynamic Spectrum* badge, and the beam, catalogue, frame
and polarisation tools are off. Colour maps, histogram, regions, measurements,
annotations and blink still work (region statistics without the beam-aware
section).

The *Time-Series Tools* card runs on the backend:

- *Dedispersion (DM, pc cm⁻³)* and *Compute Dedispersion*: shifts each
  channel by Δt = 4148.808 s · DM · (1/ν² − 1/ν_ref²), ν in MHz, with ν_ref the
  top of the band. Writes `<source>_DM<value>.fits` to Workspace Exports.
- *Pulse profile (period, s)* and *Compute Pulse Profile*: folds the
  frequency-averaged time series at the period into 64 phase bins (after
  dedispersion, if a DM is set) and plots it with σ_MAD and peak SNR. A peak
  SNR above 5 is the usual detection threshold.
- *RFI mask (σ-clip, σ-MAD multiple)* and *Compute RFI Mask*: flags pixels
  that deviate from their channel's median by more than N × 1.4826 × MAD
  (default 5). Writes a uint8 mask (0 good, 1 flagged) to Workspace Exports
  and reports the flagged fraction.

Details: [Image viewer: methods and implementation](../../technical/methods/image-viewer.md)
(PSRFITS and HDF5 reading, statistics on reduced views, the polarisation
formulas), [Dynamic spectra API](../../technical/backend-api/dynspec.md),
[Brick pyramid: images](../../technical/design/brick-pyramid.md#images).
