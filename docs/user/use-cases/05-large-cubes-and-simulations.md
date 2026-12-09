# Large cubes and simulations

You will open a 32 GB simulation density, look at it as a quick preview, have
the backend render it at full resolution, and bring out detail where you zoom
in.

## You need

- The density of a PLUTO run: `rho.0000.flt`, a 2048³ grid of single-precision
  values (32 GB), with the run's `flt.out` and `grid.out` in the same folder.
  The values span about seven decades, from 1.8 × 10⁻¹² to 2.1 × 10⁻⁵.
  The screenshots on this page use the density of a supernova remnant model
  by S. Orlando (INAF, Osservatorio Astronomico di Palermo), described in
  [Orlando et al. 2025, A&A 696, A188](https://scixplorer.org/abs/2025A%26A...696A.188O/abstract).
- About 40 GB of free disk on the backend's side, once, for the cube's brick
  pyramid (a set of coarser copies the backend builds the first time it needs
  them).
- A GPU on the machine running the backend. Your own Mac works when you are
  logged in at it; on a cluster, see
  [Working with a backend on a cluster](09-backend-on-a-cluster.md).

## Steps

### Open the density

1. Choose *File ▸ Open…*. In the file browser, *All supported files* lists
   PLUTO output; *File type* ▸ *PLUTO simulation output* shows only `.flt` and
   `.dbl` files. Select `rho.0000.flt` and press *Open*.

2. The cube window opens in well under a second. Nothing is copied: the
   backend reads the variable in place in the file. The grid is uniform and
   Cartesian, so the axes are X, Y and Z in the simulation's units. Tools that
   need a spectral axis or sky coordinates, such as moment maps and PV
   diagrams, are not offered, because the third axis is space. The other
   variables of the output (pressure, velocity) are in this same window, in
   *Session Data* and in each pane's title menu: with 2 or 4 panes each pane
   can show its own, on the same slice and time step, and no window is opened
   per variable (see [A variable in each pane](../reference/pluto-output.md#a-variable-in-each-pane)).

3. The 3-D view shows a preview: a smaller cube made from the full one. The
   status line names it, for example *Preview: every 8th voxel*. A small
   chip in the 3-D pane's header, *Preview · every 8th voxel*, says the full
   cube is above the limit for this window. Click it for *Load full
   resolution* and *Switch to Remote*; hover for the reason. Do not load
   32 GB into the viewer.

4. The density spans many decades, so use a logarithmic colour scale: next to
   *Color map* in the *DISPLAY, 3D* section, press *Edit*, choose the *Log* scale and press *Apply*.

   ```{figure} img/05-large-cubes-and-simulations-1.png
   :alt: The 2048-cubed PLUTO density as a preview in the 3-D view on a log colour scale, drawn on this machine (Local).
   :width: 100%

   The preview of the 32 GB density on a log colour scale. This window was
   taken after the pyramid existed, so its status line reads *Preview: block
   means* and the chip is not there.
   ```

### Render it on the backend

5. In the 3-D pane's header, the *Auto / Local / Remote* switch (also *View ▸
   Rendering*) decides where the cube is drawn. *Local* draws the preview on
   this machine's GPU. Choose *Remote*, or *Switch to Remote* in the chip's menu.

6. The first time, the backend builds the cube's brick pyramid. The preview
   stays and the chip shows *Preparing the cube for full resolution on the
   backend…* with a percentage. For this cube it takes about a minute on a
   fast disk. When it ends, the remote view appears by itself.

7. The remote view draws the cube from the pyramid, a few blocks at a time:
   fine near where you look, coarse elsewhere.

   ```{figure} img/05-large-cubes-and-simulations-2.png
   :alt: The same density rendered remotely from its brick pyramid, with Remote selected in the pane header.
   :width: 100%

   The full-resolution view rendered by the backend.
   ```

### Level of detail on your own GPU

8. Switch back to *Local*. Now that the pyramid exists, the preview is made
   of block means instead of every Nth voxel, so thin filaments do not flicker
   or vanish. The status line says so: *Preview: block means, pyramid level
   3*.

9. Zoom in on a dense region and stop. About 200 ms after the camera stops,
   the viewer reads the part in view at a finer level and swaps it in once it
   has arrived. The status line then names the detail, for example *Detail:
   level 0 in x 512..1023, y 512..1023, z 768..1023; elsewhere block means,
   pyramid level 3*. Zoom out and it goes back to the plain preview.

   ```{figure} img/05-large-cubes-and-simulations-3.png
   :alt: A zoomed 3-D view of the density with the refined part sharper than the preview around it, and the status line naming the level of detail.
   :width: 100%

   The part in view refined to level 0, inside the block-mean preview.
   ```

10. To fix the detail on one box, choose *Tools ▸ Views ▸ Refine Selected
    Box…*. The box starts from the selected region, or from the middle half of
    the cube; an amber box in the volume follows the bounds while you edit
    them (*Z* counts from 0, like X and Y). Press *Refine*. A level-0 box of
    512 × 512 × 256 cells took about 3 seconds from the click on a local
    backend. The box stays whatever the camera does, until *Tools ▸ Views ▸
    Clear Refined Box*.

11. The settings are in *Settings ▸ General ▸ Large Cubes*: *Level of detail*,
    *Refine automatically when the view settles* and the *Detail budget*,
    the memory the fine blocks may use.

### Cut, contour and take apart in the VR headset

These steps need a Meta Quest 3 paired with the desktop, as in
[From the desktop to the VR headset](08-vr-from-the-desktop.md).

12. With the density open, choose *Tools ▸ Views ▸ Show on Headset*. The
    headset shows it as a simulation volume, on a log scale. Press *X* for
    the hand menu.

13. Clipping plane. On the *Range* tab, set *Plane* to *On*. The plane hides
    one side of the volume and the cut face shows the density on it. Pick
    the *Clipping plane* tool (*A* opens the tool palette), then hold the
    trigger to carry and tilt the plane; the stick up and down moves it along
    its normal. *Flip* shows the other side, *Snap* aligns it with the
    nearest axis, and *Slab* keeps only a slab between two parallel planes
    (the stick left and right sets its thickness). *Reset* puts it back.

14. Isosurfaces. On the *Display* tab, open *Surfaces ▸* and press *+ Add*.
    The backend computes the surface on the full-resolution data. Move
    *Level* (on this field it moves in decades) and set *Colour* and
    *Opacity*; an opaque surface also covers the glow in front of it, so
    lower the opacity to see both. Add up to four levels, or choose
    *Surfaces only* to hide the volume. *Export* saves the picked surface as
    *PLY* or *glTF* in the Workspace Exports, in the simulation's own
    coordinates.

15. Exploded view. On the *Display* tab, open *Explode ▸*. Set *Pieces* to
    *Value ranges* and *3*: the density is split into three ranges between
    the threshold and the colour max. Choose a *Layout* (*Row*, *Column* or
    *Ring*) and press *Explode*; *Spread* sets the distance between the
    pieces, and a grip inside a piece moves it. *Assemble* puts the model
    back together.

## What you get

The preview, the remote view and the refined boxes all show the same data at
different sampling. A block-mean preview voxel is the mean of the block it
stands for, so it keeps the total mass of a block; the strided preview is a
sample and can miss a structure thinner than its step. The status line always
tells you which one you are looking at.

The pyramid is built once per file and reused by every later remote view,
refinement and headset session, also after a restart. Opening the cube never
starts a build by itself.

The same steps work for any large FITS cube and for VisIVO Binary Table
volumes such as `volumesnap63.bin` from the demo data (a 512³ dark-matter
density, which you can also load at full resolution).

## Next

- [PLUTO simulation output](../reference/pluto-output.md): what to open,
  variables and axes.
- [Spectral cube viewer](../reference/cube-viewer.md): the preview, the
  level of detail and Auto / Local / Remote in detail.
- [Simulations](../reference/simulations.md) and
  [Ray-traced volumes](../reference/raytraced-volumes.md).
- [From the desktop to the VR headset](08-vr-from-the-desktop.md): the same
  density in a Meta Quest.

## Data credits

The PLUTO density shown on this page is from the model described in
Orlando, S., et al. 2025, A&A, 696, A188
([abstract](https://scixplorer.org/abs/2025A%26A...696A.188O/abstract)),
used with the author's permission.
