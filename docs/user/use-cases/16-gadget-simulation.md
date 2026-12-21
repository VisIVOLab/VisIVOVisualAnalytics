# Checking a cosmological simulation

You will open a Gadget snapshot as the run wrote it, look at the
density–temperature diagram of all its gas in one action, compare density,
temperature and sound speed on the same structure, measure how fast the gas
falls onto it in units of its own sound speed, and make an SPH-smoothed slice
and cube of it for a figure. These are the checks a simulation group runs on
every new snapshot of a run; each one reads the whole gas population from the
files, so none needs the particles loaded first.

## You need

- The Gadget snapshot `DemoData/Gadget/snap_148`: a format-2,
  little-endian snapshot in 16 files, `snap_148.0` to `snap_148.15` (11 GB),
  at z = 0 with h = 0.72. It holds 44,805,605 gas particles, 58,839,936 dark
  matter, 543,870 disk, 1,606,625 bulge, 28,037,745 star and 2,625 black-hole
  particles. Positions are in comoving kpc/h and masses in 10¹⁰ M☉/h; the box
  is 1,000,000 kpc/h across.
- A running backend; the local one is enough. On a Remote backend next to the
  run the same steps read the files there, and only the results travel.

## Steps

### Open the snapshot

1. Choose *File ▸ Open…*, go to `DemoData/Gadget/snap_148` and open
   `snap_148.0`. Any file of the snapshot names all 16. The *Open simulation
   snapshot* dialog says what it holds:

   > Gadget format 2, little-endian snapshot (16 files) at z = 0: 44805605 gas,
   > 58839936 dark matter, 543870 disk, 1606625 bulge, 28037745 stars, 2625
   > black holes. Each particle type opens as a table of points.

   ```{figure} img/16-gadget-simulation-1.png
   :alt: The Open simulation snapshot dialog for snap_148, listing the particle counts of the six types, with Component to open set to gas.
   :width: 60%

   Each particle type opens as a table of points.
   ```

2. Set *Component to open* to *gas* and press *OK*. The 3-D points window opens
   on a sample of the gas: the status bar reads *Local · sample 20,000 of
   44,805,605 rows*, and *Load all* says the table is too large to load whole.
   Besides the blocks of the snapshot (`rho`, `u`, `hsml`, `ne`, `sfr`…) the
   gas has derived columns: `temperature` (from `U` and `NE`), `entropy`,
   `sound_speed` (km/s) and `n_h`, the hydrogen number density in cm⁻³.

   ```{figure} img/16-gadget-simulation-2.png
   :alt: The 3-D points window of the gas of snap_148, Gaussian splats coloured by rho over a filament and a bright halo, the catalogue table below, status bar reading Local sample 20,000 of 44,805,605 rows.
   :width: 100%

   A sample of the gas, as Gaussian splats coloured by density.
   ```

### The phase diagram of all the gas

3. Switch on *Tools ▸ Phase Diagram (all gas)* (or press **ρ–T** on the gas entry
   of the Data Hub's recent list, which opens no 3-D window; its parameters
   then sit above the plot in the window). The diagram of
   all 44,805,605 gas particles is computed from the files in about 8 s: n_H
   against temperature, both logarithmic, each bin weighted by mass. The total
   is 3.74895 × 10¹⁴ M☉, all of it binned, none dropped. The colour bar is the
   mass per bin in M☉; the note at the top left gives the conversions used
   (*physical units, h = 0.72, a = 1 (z = 0); X_H = 0.76*). The three contours
   enclose 50, 90 and 99 % of the mass: here the bins of at least
   1.08 × 10¹² M☉, 2.71 × 10¹¹ M☉ and 1.89 × 10¹⁰ M☉.

   ```{figure} img/16-gadget-simulation-3.png
   :alt: The phase diagram of all the gas of snap_148, log n_H from about -11 to 0 against log temperature from 2 to 9, coloured by mass per bin with a colour bar in solar masses, three contours at 50, 90 and 99 % of the mass, and the note physical units h = 0.72 a = 1 X_H = 0.76.
   :width: 80%

   Density against temperature of every gas particle, weighted by mass.
   ```

   The diffuse gas lies along the cool, low-density branch on the left; the gas
   heated by shocks fills the warm–hot region above it; the dense gas that
   cools and forms stars sits at the right. n_H runs from 6.7 × 10⁻¹³ to
   7.4 cm⁻³ and T from 49 K to 1.9 × 10⁹ K.

4. *Save FITS…* writes the histogram with the mass per bin in M☉ (`BUNIT`), a
   log10 WCS per axis, the exact bin edges, the counts, the contour levels and
   the snapshot's provenance (`SNAPPATH`, `REDSHIFT`, `HUBBLE`, `XH`). *Save
   CSV…*, *Save PNG…* and *Save PDF…* write the table and the figure. The
   *Density* menu also offers the overdensity ρ / ⟨ρ_b⟩, when the run states
   its Ω_b (in its parameter file); this snapshot came without one, so the
   choice is greyed and says so.

### Density, temperature and sound speed side by side

5. Back in the 3-D window, zoom on the bright halo and press *Compare
   quantities* in the pane toolbar. Three linked panes show the same particles
   and camera coloured by `rho`, `temperature` and `sound_speed`; moving one
   moves the others. Here the sound speed runs from 3.9 to 2,470 km/s and the
   temperature from 680 K to 2.8 × 10⁸ K in the sample. The fourth pane of the
   grid stays free for another quantity (*Tools ▸ Quantities ▸ Add Another Quantity…*; the figure
   shows `entropy` there).

   ```{figure} img/16-gadget-simulation-4.png
   :alt: Four linked panes of the gas around the halo, coloured by rho, temperature, sound_speed and entropy, each with its colour bar, the Session Data listing the four quantities.
   :width: 100%

   The same structure in density, temperature, sound speed and entropy.
   ```

### How fast the gas falls in

6. Select a particle in the halo's core and open *Tools ▸ Selection
   Diagnostics… ▸ Profile*. Set *Centre* to *Point*, press *Selected particle*,
   keep *Spherical shells* and 32 logarithmic shells, tick *Radial Mach number
   v_r / c_s* in *Quantities* and press *Compute*. Each particle's radial
   velocity, relative to the centre's and without the Hubble flow, is divided
   by its own sound speed; negative values fall in. All 44,805,605 gas
   particles are binned in about 30 s.

   The same particle can centre a region: in *Select 3-D region…* choose
   *Sphere* and press *Selected particle* under *Around* (or *SubFind object*,
   which also brings the group's radius), then *Tools ▸ Selection Diagnostics*
   with *Diagnostic* set to *Histogram* gives the sum, median and percentiles of any quantity over the
   particles inside.

   ```{figure} img/16-gadget-simulation-5.png
   :alt: The Selection Diagnostics Profile tab with the radial Mach number v_r / c_s against r in comoving kpc/h on a log axis, the median near zero inside 1000 kpc/h and falling to about minus 6 near 8000 kpc/h, with the 16th and 84th percentiles.
   :width: 80%

   The radial Mach number of the gas around the halo: median and 16–84 %.
   ```

   Inside about 1,000 kpc/h the gas is nearly at rest against its sound speed
   (median −0.1 to −0.3). Further out the infall becomes supersonic: the median
   passes −1 near 2,700 kpc/h and reaches about −5 to −6 between 6,000 and
   10,000 kpc/h, where the coldest gas of the filaments falls at more than
   15 times its sound speed (the 16th percentile). That is the region where
   accretion shocks around the halo heat the infalling gas. *Save CSV…* gives every shell with the
   factors to physical units.

### Splats as wide as each particle

7. In *SOURCE REPRESENTATION*, with *Shape* on *Gaussian splats*, set *Splat
   width* to *Smoothing length*. Each splat is now as wide as its particle's
   `HSML`: the dense core stays sharp and the diffuse gas around it smooth. The
   colour bar says what is drawn, *visual smoothing (Gaussian, adaptive
   width)*: a picture of the density, not a measure of it.

   ```{figure} img/16-gadget-simulation-6.png
   :alt: The gas around the halo drawn as Gaussian splats as wide as each particle's smoothing length, the colour bar captioned visual smoothing (Gaussian, adaptive width).
   :width: 100%

   Splats sized by each particle's smoothing length.
   ```

### An SPH-smoothed slice and cube for a figure

8. For numbers with units, switch on *Tools ▸ Smoothed Slice / Cube*; its
   parameters are in *Inspector ▸ Parameters*. Keep
   *Make* on *Slice* and *Plane* on *Normal to z*, pick *The selected
   particle* in *Set the centre from…*, set *Window width* and *Window height*
   to 6,000 ckpc/h and *Image width* to 1024 pixels, *Quantity* `rho`, the
   *Cubic spline (M4)* kernel, *Volume (SPH)* weighting and *Divide by the
   kernel sum* ticked. The *Grid* line shows the grid before anything runs (*1024 × 1024
   pixels, 4.0 MiB on disk*). Each pixel is Σ (mⱼ/ρⱼ) Aⱼ W(|r − rⱼ|, hⱼ) over
   the particles whose kernel reaches it, with the snapshot's own smoothing
   lengths.

   ```{figure} img/16-gadget-simulation-7.png
   :alt: The Smoothed Slice / Cube parameters in the Inspector: rho, Slice, normal to z, the centre of the selected particle, window 6000 by 6000 ckpc/h, image width 1024 pixels, cubic spline M4, volume weighting, the grid line reading 1024 by 1024 pixels.
   :width: 40%

   The slice is planned before it runs.
   ```

9. Press *Make slice*. In about 8 s the slice opens in the image window as a
   FITS image of ρ in g cm⁻³ (`BUNIT`), with axes in physical kpc: the window
   of 6,000 ckpc/h is 8,333 kpc at z = 0 with h = 0.72, 8.14 kpc a pixel. Every
   image tool works on it.

   ```{figure} img/16-gadget-simulation-8.png
   :alt: The image window with the smoothed density slice through the halo in the Inferno colour map, axes X and Y in kpc from -4162 to 4162, colour bar in g cm-3.
   :width: 100%

   The SPH-smoothed density through the halo, in g cm⁻³.
   ```

10. Switch the dialog to *Cube*, set the box to 6,000 ckpc/h around the same
    centre and 128 voxels along its longest side: the plan reads *128 × 128 ×
    128 voxels (8.0 MiB on disk), 1 pass over the particles, peak memory
    32.0 MiB*. *Make cube* opens it in the cube window, 65.1 kpc a voxel, ρ in
    g cm⁻³: slices, moments, isosurfaces, volume rendering and VR all work on
    it.

    ```{figure} img/16-gadget-simulation-9.png
    :alt: The cube window with the 128 cubed SPH-smoothed density cube of the halo, 2-D slice and colour bar in g cm-3.
    :width: 100%

    The same interpolation on a uniform grid.
    ```

### While the run is still writing

The checks above are meant for a run that has not finished: each new snapshot
can be looked at the day it is written, with the backend next to the run on
the cluster. Two things help there.

11. A snapshot that is still being written is told apart from a finished one.
    The files of `DemoData/Gadget/box_128/snap_091` are
    eight; with only the first six copied into a folder, as a run writes them
    one by one, opening `snap_091.0` says, on the status-bar strip:

    > Could not open snap_091.0: The snapshot is still being written (6 of 8 files written; missing
    > snap_091.6, snap_091.7) — try again when the run has finished writing
    > it.

    ```{figure} img/16-gadget-simulation-10.png
    :alt: Information box saying the snapshot is still being written, 6 of 8 files written, missing snap_091.6 and snap_091.7.
    :width: 60%

    A snapshot with missing files is not opened half-read.
    ```

    No wrong counts come out of a half-written file. Once the last two files
    are there and have not changed for the backend's settle time (30 s by
    default), the same file opens as usual: 2,080,726 gas, 2,097,152 dark
    matter, 241,445 star and 1,309 black-hole particles in 8 files. In a
    window that steps through a series of snapshots, the timeline card looks
    for new outputs every minute (*Look for new outputs every*, *Look now*),
    lists the ones still being written with the reason, skips them, and offers
    *Go to newest* without moving the view by itself; the diagnostics dialogs
    have *Run again on newest snapshot*
    ([Gadget snapshots](../reference/gadget-snapshots.md#a-simulation-that-is-still-running)).

12. To work on a region with full interactivity, copy it to your computer. In
    the gas window of `snap_148`, choose *Select 3-D region… ▸ Sphere* in the
    Inspector's *Analysis* tab, centre it on the halo of step 6 with a radius
    of 1,500 ckpc/h and press *Apply*: 10,567,025 of the 44,805,605 gas
    particles are inside. Then choose *Tools ▸ Copy Region to This Computer…*.
    The plan comes first, per particle type. With all four types the sphere
    holds 33,432,503 particles, 2.89 GiB, over the 2.00 GiB limit, and the copy
    is refused with what to change.

    ```{figure} img/16-gadget-simulation-11.png
    :alt: Copy Region dialog listing gas, dark matter, stars and black holes of the sphere, 33,432,503 particles, 2.89 GiB against a 2.00 GiB limit, with the message that it is too large.
    :width: 60%

    The plan of the whole sphere: too large for the limit.
    ```

13. Untick dark matter, stars and black holes and press *Update plan*: the gas
    alone is 10,567,025 particles, 1.42 GiB. Keep *Open the copy when it is
    here* ticked and press *Copy to this computer*.

    ```{figure} img/16-gadget-simulation-12.png
    :alt: Copy Region dialog with only gas ticked, 10,567,025 particles, 1.42 GiB with a limit of 2.00 GiB, Open the copy when it is here ticked, Copy to this computer enabled.
    :width: 60%

    The gas of the sphere fits.
    ```

14. The backend writes the particles of the region to a Gadget HDF5 file, with
    the header and units of the snapshot kept, the client brings it home
    (`snap_148_crop.hdf5`, 1.42 GiB, in about 15 s on the local backend) and
    removes it from the backend's Workspace Exports, and the copy opens in a
    window on your own computer: *Local · sample 20,000 of 10,567,025 rows*.
    A copy made from a cluster always opens on the local backend.

    ```{figure} img/16-gadget-simulation-13.png
    :alt: 3-D points window of the region copy, Gaussian splats of the halo coloured by rho, catalogue below, status bar Local sample 20,000 of 10,567,025 rows.
    :width: 100%

    The copy of the region, opened locally.
    ```

### The run's own logs, followed while it goes

Besides snapshots, the code writes small text logs at every time step: the
star-formation log (`sfr.txt`) and the global black-hole log
(`blackholes.txt`). They show how the run is going before any halo finder has
run.

15. *Tools ▸ Run Log Plots…*, then *Add…* and pick `sfr.txt` of the run (the
    backend lists its own machine's files, so on a cluster the log stays next
    to the simulation). The *Plot* box offers the usual views for a log it
    knows: *Star formation rate against redshift*, *against cosmic time*,
    *Stellar mass against cosmic time*. Redshift and cosmic time come from the
    scale factor in the first column and the run's cosmology, read from the
    `parameters-usedvalues` file beside the log; the masses are converted from
    code units to M☉.
16. Add `blackholes.txt` (or the same log of another run: a second line of the
    legend appears) and tick several columns to draw them together. Tick
    *Follow, every 10 s* while the run is going: only the lines added since
    are read, and the plot extends. A line the code is still writing is
    waited for, never half-read.
17. A log whose columns the program does not know (a header-less file of a
    code version with another layout) is read as `col1, col2, …`: choose
    *Name columns…* once, say which column is the time, a mass or a rate, and
    the choice is remembered for files of that name. *Save PNG…*, *Save PDF…*
    and *Save CSV…* write the figure and the plotted columns with their units.

    *(Screenshot to be added: the window with the star-formation rate of a run
    against redshift. See `SHOTLIST.md`, `16-gadget-simulation-14.png`.)*

## What you get

- The density–temperature diagram of all the gas of the snapshot in one
  action, in physical units, with mass contours, as a figure and as a FITS or
  CSV table with its provenance.
- Density, temperature and sound speed of the same structure in linked views.
- The radial Mach number around a halo, which shows where the infall turns
  supersonic and the gas is shocked.
- An SPH-smoothed slice and cube with physical units, ready for a figure or for
  every tool of the image and cube windows.
- While the run is still writing: snapshots that are not finished are refused
  with the files missing, and a region of a snapshot comes home as a file of
  its own, with its units.
- The star-formation and black-hole logs of the run plotted column against
  column in physical units, several runs on one plot, followed as they grow.

## Caveats

- The splats of step 7 are a visual smoothing; the slice and cube of steps 9
  and 10 are SPH reconstructions with units. Quote numbers from the latter
  ([Ray-traced particles](../reference/raytraced-particles.md#visual-smoothing-and-sph-reconstruction)).
- n_H assumes a hydrogen mass fraction X_H = 0.76, as the temperature does; a
  run with another composition shifts both. The value is in the figure's note
  and in the FITS header.
- The overdensity needs the run's Ω_b, which a Gadget header does not carry:
  put the run's parameter file beside the snapshot (or set it in the backend's
  configuration).
- The profile centre here is a particle picked by hand. The run's own FoF
  catalogue can be the centre instead: open `group/group_tab_148.0`, select the
  most massive group (row 0) as the SubFind target, and set *Centre* to *Selected SubFind target*;
  the *Smoothed Slice / Cube* block takes it as its centre too
  ([Gadget snapshots](../reference/gadget-snapshots.md#the-legacy-group_tab-catalogue)).

## Next

- [A simulation that is still running](../reference/gadget-snapshots.md#a-simulation-that-is-still-running):
  the timeline of a series, the states of its outputs, and every option of the
  region copy.
- [The particles of a cosmological simulation](14-simulation-particles.md):
  ray-traced light, projected maps and the cosmic web of a particle table.
- [Gadget snapshots](../reference/gadget-snapshots.md): every column, unit and
  conversion.

## References

- Price, D. J. 2007, PASA, 24, 159 (SPH interpolation and the kernels).
- Springel, V. 2005, MNRAS, 364, 1105 (the Gadget code and its snapshot format).
