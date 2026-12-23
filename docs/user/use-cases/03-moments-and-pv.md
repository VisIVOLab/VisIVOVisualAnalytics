# Moment maps and position-velocity diagrams

You will collapse an HI cube into maps of intensity, velocity and dispersion,
then cut a position-velocity diagram along the galaxy's major axis.

## You need

- The cube `WALLABY.fits` from the demo data: the WALLABY galaxy
  J100903-290239, 196 × 280 pixels and 109 channels, with an optical
  velocity axis in m/s, so the velocity maps come out in km/s.
- The basics of the cube window from [First steps](01-first-steps.md).

## Steps

### Moment maps

1. Open `WALLABY.fits` with *File ▸ Open…*. Step through the channels once to
   see which ones hold the galaxy's emission; the channel bar shows each
   channel's velocity.

2. Optional: measure the noise first with *Tools ▸ Statistics ▸ Estimate
   Noise...* on a line-free part of the cube. The moment parameters then offer a
   threshold of 3σ of that measurement.

3. Choose *Tools ▸ Maps ▸ Compute Moment*. Its parameters open in *Inspector ▸
   Parameters*, under *MOMENT MAPS*. They do not block the window, so you can
   keep looking at the cube while it computes.

4. Set the parameters:
   - *Moment order*: *M0: Integrated intensity*.
   - *Channel range*: the first and last channel with emission. Leaving out
     line-free channels keeps their noise out of the map.
   - Leave *Enable threshold mask* on. With no noise estimate, *Auto
     threshold (≈ 3σ)* is chosen; with one, *3σ of the noise
     estimate*.

   The channel range and mask are remembered for this cube.

5. Press *Compute*. The map replaces the channel in the *2D Slice* pane and
   appears in *Session Data*. The status bar sums it up: order, unit, channel
   range and mask.

6. Compute *M1: Intensity-weighted mean* and *M2:
   Spectral dispersion σ* the same way. Each is a new row in *Session
   Data*.

7. Choose *Four panes* in the pane toggle and double-click the three moment
   rows in *Session Data* to place them. Keep the *3D View* in the fourth
   pane.

   ```{figure} img/03-moments-and-pv-2.png
   :alt: Four panes with the 3-D view and the moment 0, moment 1 and moment 2 maps of the WALLABY galaxy.
   :width: 100%

   M0, M1 and M2 of the same galaxy, each with its own colour map.
   ```

### A PV diagram along the major axis

8. Click in the moment 1 pane so that it is the active pane. Tools work in
   the active pane.

9. Choose *Tools ▸ Spectral ▸ Extract PV Diagram…*. The cursor becomes a
   cross. Click on one side of the disc, then on the other, along the line
   where the velocity changes fastest (from the reddest to the bluest part of
   the map). Double-click or right-click to finish the path; the status bar
   reminds you while you draw.

10. The diagram is computed on the backend at full resolution and opens in a
    pane. A pane that was showing the channels keeps the name *2D Slice* and
    follows the channel bar; the path is drawn on the map you drew it on.

    ```{figure} img/03-moments-and-pv-3.png
    :alt: The PV path drawn across the moment 1 map and the resulting PV diagram in the next pane.
    :width: 100%

    The path on the velocity field and the diagram it gives.
    ```

11. Adjust the cut while *Extract PV Diagram* is on. Drag a handle to move a
    vertex, drag the path to move it, Shift-drag to rotate it, double-click
    the path to add a vertex, right-click a vertex to remove it. The diagram
    follows every change.

12. In the diagram's footer, *Width* averages a band across the path (in cube
    pixels). *Smooth curve* follows a curved path through the vertices, for a
    warp or a spiral arm. *New path* starts another cut: the diagram you are on stays in
    Session Data, with its path (shown while its row is selected), and the new one is
    *PV diagram 2*. In a small pane (one of four)
    the diagram keeps at least half of it: the path and sampling boxes above it
    shrink to one line (*Details* opens them in a popup) and the export, range and region
    buttons wait behind *More…*, which opens them in a popup, so the diagram
    keeps its size (its axes at least 80 px across).

13. Choose the diagram's colour map and, if you want, contours. With its pane
    active, *Inspector ▸ Display* has a *Color map* list. For contours choose
    *Tools ▸ Contours ▸ Show Contours*; in *Inspector ▸ Parameters* the
    *Contours of* box stands on *PV diagram*. For 3, 5 and 10 σ type `3, 5, 10`
    in the multiples of the σ levels. The PNG and the PDF the diagram saves have
    the same map and lines.

14. Save. *Save as FITS…* writes the diagram to the Workspace Exports, with
    the offset and the cube's own spectral axis in the header and every
    vertex in `HISTORY`. *Save as PNG…* saves the picture, or a PDF if you
    pick that format. To keep a moment
    map, click its pane and choose *Tools ▸ Export*; the entry carries the
    map's name (*Export … as FITS…*).

15. To measure the map itself, choose *Tools ▸ Regions ▸ Box Region Analysis*
    and drag a box on the *Moment 0* pane. The panes you can draw in get an
    amber border. *Analyse* (right-click the region) gives the statistics of
    the moment map, and the Inspector names the map it measured. The region
    joins the window's region list, so it shows on the slice and on the other
    map panes too, and moving it in one pane moves it everywhere.

16. With *Tools ▸ Views ▸ Link Views* on, the 2-D slice and the map panes
    share pan and zoom: zoom into the galaxy on one pane and the others
    follow. *Shift+R* on any of them resets them all.

## What you get

The moment 0 map is the integrated intensity, in the cube's unit times the
spectral unit (the status bar names it): where the gas is and how much. Moment 1 is the
intensity-weighted mean velocity, drawn with a diverging colour map: a
rotating disc shows a gradient from one side to the other, and the direction
of the gradient gives the kinematic major axis. Moment 2 is the velocity
dispersion. It is not the line's FWHM; for that, use *Tools ▸ Spectral ▸
Line-width Map*.

Moments and PV diagrams follow *WCS ▸ Spectral Axis*. With a radio or optical
velocity in a chosen reference frame (and, if you set one, your own rest
frequency), moment 1 and 2 are in km/s on that axis, moment 0 is the sum of
intensity times channel width in km/s (for example Jy/beam km/s), and the
PV diagram's vertical axis and the channel-map panel titles are in the same
quantity and frame. A moment or PV saved as FITS states the quantity
(`SPECQNT`), the frame (`SPECSYS`) and the rest frequency (`RESTFRQ`). A saved
PV of an optical velocity is resampled to a linear axis, and its `HISTORY`
says so. The channel range stays in channel numbers.

The unit follows too (*WCS ▸ Spectral Axis ▸ Unit*, m/s or km/s): a cube
written in m/s and one written in km/s give the same moment 1 in km/s once
both are shown in km/s. With *Show as* set to mJy/beam, moment 0 is in
mJy/beam km/s, and a saved moment or PV carries that `BUNIT`. See
[Display units](../reference/cube-viewer.md#display-units).

The threshold mask keeps noise pixels out of M1 and M2, where they would
give velocities far outside the band. VisIVO Visual Analytics also blanks any
M1 value outside the cube's velocity range, even without a mask.

In the PV diagram the horizontal axis is the offset along the path in
arcseconds, starting at 0 on the first vertex, and the vertical axis is the
velocity. A rotating disc gives an S-shaped curve: the flat parts at both
ends are the rotation speed seen at the galaxy's inclination, and the centre
crosses the systemic velocity. Asymmetries between the two arms point to a
warp or to gas outside the disc.

## Next

- [Moment maps](../reference/moment-maps.md): all the orders, how to
  choose channels and thresholds, and common pitfalls.
- [Regions, PV diagrams, noise](../reference/region-pv-noise.md): the PV
  diagram in detail and the noise estimate.
- [Spectral analysis](../reference/spectral-tools.md): line-width maps
  and baseline subtraction.
