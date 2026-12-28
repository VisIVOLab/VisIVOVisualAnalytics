# Gadget snapshots

A Gadget snapshot opens as a table of particles, one particle type at a time,
in the same 3-D point viewer as a [VBT table](vbt-viewer.md). The backend reads
the particles where they are in the snapshot's files, so nothing is converted
first. Open it with *File ▸ Open…*: *File type* ▸ *Gadget snapshots* lists the
names Gadget writes (`snap_…`, `snapshot_…`). A snapshot with any other name
opens as well, from *All files*, because the backend recognises it from its
header.

## What to open

| Snapshot | Open |
|---|---|
| One file (`snap_010`) | the file |
| Several files (`snapdir_010/snap_010.0` … `.N`) | any one of the files, or the `snapdir_010` folder; all the files are read together |
| HDF5 (`snap_010.hdf5`, `snap_010.0.hdf5` …) | as above |
| SubFind (`groups_010/sub_010.0` …, or the HDF5 `fof_subhalo_tab_010.hdf5` of Gadget-4 and Arepo) | any file in the group catalogue; choose **FoF groups** or **subhalos** |
| Legacy Gadget-2/3 FoF catalogue (`group/group_tab_148.0` … `.143`) | any one of the files, or the `group` folder; all the files are read together and open as **FoF groups** |

Binary format 1 (no block names) and format 2 (named blocks) are both read,
in either byte order. If a file of a multi-file snapshot is missing, or the
particle counts do not add up to the header's totals, the file browser says
which and nothing opens.

## Particle types

When you open a snapshot, a dialog asks which component to open: *gas*,
*dark matter*, *stars*, *black holes* (types 0, 1, 4 and 5; types 2 and 3 are
listed when the run has them). Each opens in its own window, named
*snapshot · type* (for example *snap_010.0 · gas*), and is listed in
*Session Data* and *Recent* under that name.

### FoF groups and SubFind subhalos

A SubFind group catalogue opens as objects rather than particles. FoF groups
start as spherical markers sized by `rvir` and coloured by `mvir`; subhalos use
their half-mass radius and mass when those blocks are present. Use **Size by**
and **Colour by** to select R500/R2500 or another mass definition instead.
SubFind defines these radii against the **mean background density** of the
universe, not the critical density many other catalogues use: `rvir` is
relative to the mean background density, `r500` and `r2500` enclose 500 and
2500 times it. The Size list, Source Info and the status line say so next to
each radius.

Select a marker or table row to inspect its physical properties. Double-click
the marker (in the Local, Remote or ray-traced view) or its table row to
centre the camera on it and frame 1.25 times its radius. The radius the
markers are sized by is used when it is one of them; otherwise `rvir`, then
R500/R2500 (half-mass radius or Rmax for a subhalo). The camera keeps the
direction it looks from. A line naming the target and the radius used
appears in the window's status bar for a few seconds and stays in the
Inspector's selection line (also when the view was already framed). A row highlighted from another tool
over SAMP is only recentred, at the same distance, and never reframed.

The Inspector states that the dataset is a SubFind catalogue and distinguishes
FoF groups from subhalos. Stored code units and their kpc/M☉/km s⁻¹ conversions
are shown alongside the other Gadget metadata.

#### The legacy `group_tab` catalogue

The FoF catalogue that Gadget-2 and Gadget-3 write, one `group_tab_NNN.N` file
per task of the run, opens like the HDF5 one: its groups are the **FoF groups**
table, with the same columns (`x y z` from the group's centre of mass,
`vx vy vz`, `group_mass`, `group_length`, `grouplentype_0…5`,
`groupmasstype_0…5`, and `groupsfr`, `groupbhmass`, `groupbhmdot` when the run
wrote them) and the same units. Select a group in it as the centre of a
profile, a crop or a smoothed slice exactly as for an HDF5 catalogue. Open any
file, or the `group` folder; opening the snapshot's folder, or one file of the
snapshot, names the catalogue beside it in the description of the *Open
simulation snapshot* question, and you open it as its own file.

- The file holds no cosmology. Time, redshift, box size and h come from the
  snapshot of the same output beside it (`snap_148.0` in the same folder or one
  folder up, or a `snapdir_148`), and the file browser names it. Without one
  they are unknown and the units are the Gadget defaults.
- The catalogue is written in the box `[0, BoxSize)`. Many zoom-in snapshots
  are kept centred on the origin (coordinates from `-BoxSize/2`). VisIVO sees
  this from the snapshot's particles and moves the group positions by
  `-BoxSize/2` so that they sit on the particles; the file browser, the
  description of the open and a *Positions* row in the catalogue window's
  Properties say so (hover for the reason). If the guess is wrong, state the frame:
  `catalogue_frame=box` (as written) or `catalogue_frame=centred` in
  `VISIVO_GADGET_UNITS`. A snapshot in compressed HDF5 is not sampled (that
  would decompress it); state the frame for it.
- A group's velocity is shown as the snapshot's own internal velocity
  (× √a for peculiar), which is the same thing at z = 0.
- The `group_offset` column indexes the run's separate `group_ids` list, not
  the snapshot, so an object's own particles cannot be cropped from this
  catalogue: crop a sphere round the group instead.
- The subhalo file (`subhalo_tab_NNN.N`) is not read: its layout depends on the
  SubFind options of the run.

## Columns

Each block of the snapshot becomes one or more columns for that particle
type:

| Block | Columns |
|---|---|
| `POS`, `VEL` | `x`, `y`, `z`; `vx`, `vy`, `vz` |
| `ID`, `MASS` | `id`, `mass` (from the header's mass table when the block has none for the type, as is usual for dark matter) |
| gas: `U`, `RHO`, `HSML`, `NE`, `NH`, `SFR` | `u`, `rho`, `hsml`, `ne`, `nh`, `sfr` |
| `AGE`, `Z`, `BHMA`, `BHMD` | `age`, `metallicity`, `bh_mass`, `bh_mdot` |
| any other block | its name in lower case (`name_0`, `name_1` … for several values per particle) |

Gas also has computed columns:

- `temperature` in K, from `U` and `NE`. Without an `NE` block the gas is
  taken as fully ionised (X = 0.76), and the snapshot's information says so.
  A run that does not evolve `NE` leaves 1.0 in every particle, which counts
  only the electron of hydrogen: a hot gas then comes out 8 % hotter and its
  entropy 19 % higher than a fully ionised gas. When the sampled `NE` is 1.0
  everywhere, Save Maps says so in the status line and in each temperature
  or entropy map's FITS header (`NEHINT`); the Object maps panes on screen and
  other products (slices, profiles) do not warn yet, and `ionisation=full` in
  `VISIVO_GADGET_UNITS` takes a fully ionised gas whatever `NE` holds.
- `entropy` K = kT / n_e^(2/3) in keV cm².
- `sound_speed` c_s = sqrt(γ (γ − 1) u) in km/s, with γ = 5/3. It is
  physical: u is a physical specific energy, so neither the scale factor nor
  h enters. It needs only `U` (and `Density` when the block holds the entropic
  function), and it can be used wherever a column can: colour by, filters,
  histograms, profiles, phase diagrams, maps, ray tracing and VR layers.

- `n_h` n_H = X_H ρ / m_p in cm⁻³, physical, with X_H = 0.76 and
  ρ_phys = ρ · UnitMass / UnitLength³ · h² / a³. It needs the `Density`
  block only.
- `overdensity` ρ / ⟨ρ_b⟩, with ⟨ρ_b⟩ = Ω_b ρ_crit(z=0) (1+z)³ in physical
  units and ρ_crit = 3 H₀² / (8πG), H₀ = 100 h km/s/Mpc. The header holds Ω₀
  but not Ω_b, so the column exists only when the run states `OmegaBaryon` (its
  `parameters-usedvalues` file, or the HDF5 `Parameters` or `Header`
  attributes) or the administrator sets `omega_baryon=` in
  `VISIVO_GADGET_UNITS`, and the run is comoving. Otherwise it is left out.

The h, a, X_H and Ω_b that were applied are written in each column's
description and in the provenance of a phase diagram that uses it.

### Phase diagram of all the gas

The density–temperature diagram of every gas particle of a snapshot, weighted
by mass, both axes logarithmic, is one action. It reads the whole gas
population from the snapshot's files, whether or not its rows are loaded in the
3-D view, locally and on a Remote backend (only the result travels). Start it
from either place:

- In the Data Hub, the **ρ–T** button on a recent gas entry (*snapshot · gas*).
  Nothing is opened in a 3-D window. The backend keeps the gas registered only
  while the diagram window is open, and releases it when the window closes.
- In the gas window, switch on *Tools ▸ Phase Diagram (all gas)*. The density
  choice (n_H, the overdensity, or the stored density against the stored
  temperature), the axes, bins, weight and the contour and export options are in
  **Inspector ▸ Parameters**; the diagram is computed at once and opens in its
  own window with the *Save* buttons. For any other component, a SubFind
  catalogue, or gas without an internal energy (no temperature), a message says
  why instead and the tool stays off.

The dialog opens on the *Phase diagram* tab and computes at once. *Density*
chooses n_H (hydrogen number density, cm⁻³ physical) or the overdensity
ρ / ⟨ρ_b⟩; the overdensity is greyed, with the reason, when the snapshot does
not state Ω_b. A third choice, *ρ in code units against the stored
temperature, particle count*, is the diagram of the simulation group's own
post-processing tool: x the Density block as it is stored (log10, code units),
y the run's own temperature block (`TEMP`, in K, not derived from the internal
energy), one count per particle, 500 × 500 bins over the range of the data. It
is greyed when the snapshot has no `TEMP` block. On a zoom-in production snapshot
this choice puts every particle in the same one of the 250,000 bins as numpy's
`hist2d` of the logarithms does, with the simulation group's definition (their
script takes the logarithm of the float32 blocks in float32, which moves a few
particles in 10⁵ to a neighbouring bin; this does not reproduce that rounding).
The temperature derived from the internal energy and the electron abundance
differs from the stored one (a different mean molecular weight, and star-forming
gas more), which is why the stored block is the one to compare with their
figures. The figure shows:

- a colour bar in M☉ per bin (log10), the axes with their units, and a note
  with the h, a, X_H and Ω_b the conversions used;
- the contours that enclose 50, 90 and 99 % of the mass, each the smallest set
  of bins holding that fraction, drawn on the bin edges with the weight of its
  faintest bin named. *Contours of the mass fraction* shows or hides them
  without computing again.

Runs write nothing to the backend's Workspace Exports by default, so repeated
runs leave no files behind. *Save FITS…* asks the backend for the FITS when you
save (it computes the same diagram again, with a progress bar and Cancel, and
the file is also kept in the Workspace Exports); a second *Save FITS…* of the
same diagram copies that file. *Save CSV…* writes the table of the diagram on
show. With *Also write FITS and CSV* (the histogram, in the backend's Workspace
Exports) ticked, a run writes both files in the same pass and the two buttons
copy them to a file of your choice, from a remote backend too. The FITS holds the mass per bin in M☉, a WCS per axis (log10 of
the variable on a logarithmic axis), the exact bin edges, the counts, the
contour levels and the snapshot provenance; the CSV has one row per non-empty
bin, with the edges and provenance in `#` lines. *Save PNG…* and *Save PDF…*
(vector) save the figure with its contours and notes.

The same diagram can be set up by hand in *Tools ▸ Selection Diagnostics*, with
**Diagnostic** set to *Phase diagram*: choose `n_h` (or `overdensity`) and `temperature` as the axes
and `mass` as the weight; that one follows the selection of the window.

In a profile or a phase diagram of a gas component the extra quantity
`mach_radial` = v_r / c_s is available next to `radial_velocity`: the radial
velocity about the chosen centre (peculiar, in km/s, no Hubble flow) over the
particle's own sound speed. It is dimensionless and negative for inflow. The
profile's *Quantities* list and the phase diagram's axes offer it as
*Radial Mach number v_r / c_s*, only when the table has `sound_speed`; like
`radial_velocity` it is measured from the centre chosen in the Radial profile
tab. `sound_speed` is shown with its unit, km/s, wherever column units are.

## Units

The other columns are in the run's code units. By default these are Gadget's:
lengths in comoving kpc/h, masses in 10¹⁰ M☉/h, and velocities in km/s
including Gadget's internal factor √a. If the run's `parameters-usedvalues`
file is next to the snapshot or one folder up, its `UnitLength_in_cm`,
`UnitMass_in_g`, `UnitVelocity_in_cm_per_s`, `ComovingIntegrationOn` and
`OmegaBaryon` values are used instead (a run in Mpc/h, for example). An administrator can
set them on the backend with `VISIVO_GADGET_UNITS`
(see [Configuration](../../technical/configuration.md)).

In a SubFind catalogue, subhalo velocities are taken as peculiar km/s and Vmax as physical km/s, as Gadget-4 and Arepo write them; an HDF5 catalogue's group velocity is converted with 1/a. The convention of the P-Gadget3 SubFind writer (binary `sub_…` files) is not public and is unconfirmed: `svel=snapshot` or `svel=canonical` (and `srad=` for the subhalo radii) in `VISIVO_GADGET_UNITS` state another one.
For a Gadget-4 catalogue with its snapshot beside it, ask the copilot to check the velocity convention: it compares the stored velocity of the most massive subhalos with that of their particles and names the convention.
A folder holding both a snapshot and its group catalogue opens the snapshot; the file browser names the catalogue, which you open as its own file. Gadget-4 lightcone catalogues (`lc_fof_…`) keep their velocities as written (already peculiar), and their positions, centred on the observer, never wrap round the box.

Without a parameter file, the header decides whether the run is
cosmological. A run with a matter density and a redshift that matches its
scale factor is comoving. Any other run, an isolated galaxy for example, is
not: its lengths and velocities are not scaled by a.

A block whose particle types cannot be told from its size (for example,
equal numbers of gas and dark-matter particles in a single file) is left out
rather than guessed. So is a block whose `INFO` entry does not match its size
or names a type the reader does not know. The snapshot's information and the
file browser list it and say why; the other blocks open as usual.

The copilot reports the snapshot's redshift, scale factor, box size and
cosmology, the units of each column, and the factor that converts each one
to physical units: kpc (× a/h), M☉ (/h), and peculiar km/s (× √a for particles; × 1 for SubFind subhalos).

A large particle table starts as Gaussian splats 0.75 mean particle spacings
wide (the spacing of the volume the particles occupy, not of the whole box: in a
zoom-in, where most of the box is empty, the splats are not larger than the
particles they show), with an opacity that falls as the cloud gets deeper, so the same field
looks equally bright from 100,000 or 30 million particles at one intensity:
in the Local and *Remote* views and in a headset with a float target. A
headset without one still brightens large tables. For quantitative
comparisons use a [projected map](raytraced-particles.md). Lower
**Splat size** if dense regions saturate. The whole slider changes the size,
in the Local and Remote views alike: splats from 0.25 to 12 on the scale of
the 0.75 above (3 at the slider's default), points from 1 to 16 pixels.
Switching the shape to *Point* restores the default size, as long as you have
not moved the slider.

## Rendering and analysis

A particle type works wherever a VBT point table does: filters and colour by
any column (the colour bar names the column with the unit the table states,
for example `temperature (K)` or `sound_speed (km/s)`), the *Camera* presets, the remote 3-D view on the backend,
[ray-traced particles](raytraced-particles.md) and the [VR headset](vr.md),
whose *Previous* and *Next* buttons step through the numbered outputs. The
3-D regions and *Selection Diagnostics* (histogram, radial profile and
phase diagram) described in
[Catalogues and HiPS](catalogues-hips.md#3-d-regions-and-selection-diagnostics)
evaluate every particle of the type, not only the loaded sample. A profile
can be centred on a SubFind group or subhalo selected in the SubFind
catalogue's window; the *Point (x, y, z)* fields then show that object's
position and cannot be edited.

In a cosmological snapshot the box is periodic: a box or sphere selection near
one face also takes the particles just across the opposite face. A run that
does not say whether it is periodic is taken as periodic when it is comoving,
which is wrong for a zoom or isolated run in comoving coordinates; the
administrator can set `periodic=0` in `VISIVO_GADGET_UNITS`
([Configuration](../../technical/configuration.md)). When the run does not
say, the guess is checked against the particles: a header `BoxSize` that the
positions outgrow (they spread over more than one and a half boxes on an axis,
as in a zoom whose header comes from its parent run, or whose box is in another
unit than the positions) is not taken as a period, and nothing wraps.

### Profiles and star formation of one object

Select a group or subhalo in a SubFind catalogue window and choose
*Tools ▸ Profiles of This Object* or *Tools ▸ Star Formation of This Object*,
which you switch on. Both work on the open gas of the same snapshot with the
object as the centre, compute at once, and open the result in a window of its
own. Their parameters (the geometry, radii and quantities of the profile; the
aperture, bin width and time axis of the star formation) are in **Inspector ▸
Parameters** of the SubFind window. Switching the same tool on again for the
same object, while its result is still on show, brings that window back
(computed only if it has no result yet) instead of opening a second one.
*Profiles of This Object* and *Star Formation of This Object* are two tools with
a window each, so using both for one object gives two windows. The two tools
are the *Radial profile* and *Star formation* diagnostics of *Selection
Diagnostics*, which you can also reach from the gas window with the object
chosen as *Selected SubFind target*. If no
gas of that snapshot is open, a message says so: open it with *File ▸ Open…*
(component *gas*). The gas is the one opened from the snapshot of the same
output as the catalogue, in its folder or the one above it (`snapdir_NNN`
included); when the files do not tell, the headers (time, box, cosmology) do,
for a single gas window. If several gas windows could be the one, a message
asks you to close the others instead of picking one. The calls behind them are described in the
[backend API](../../technical/backend-api/datasets.md).

**Radius in.** The *Radial profile* diagnostic has a *Radius in* choice: the table's own
unit (comoving kpc/h), physical kpc (through the snapshot's a and h), or units
of the object's R_200 or R_500. The range you type, the plot axis and the
CSV are in that unit; the CSV keeps the table's radii as well, in the first
columns, and adds the new ones at the end (`r_mid_kpc`, `r_mid_r200`…).
With the radius in physical kpc the densities are physical too: the plot shows
ρ in M☉/kpc³ (Σ in M☉/kpc², λ in M☉/kpc), the factor being 1e10 h² / a³ for
the volume density of a comoving run in Hubble units, from the snapshot's own
a and h. The axis names the unit, and the CSV keeps the table's density columns
and adds `density_physical` (`surface_density_physical`,
`linear_density_physical`) at the end, with a `# density_physical_unit` line.
With any other radius unit the densities stay in the table's unit, named on the
axis. R_200 and R_500 are read from the selected row of an HDF5 SubFind catalogue
(`Group_R_Crit200`, `Group_R_Crit500`). They are greyed, with the reason beside
the choice, for any other centre and for the legacy `group_tab`, which has
neither. *Profiles of This Object* opens the spherical profile out to R_200
(0.01 to 1) when the catalogue has it, in kpc otherwise, with the temperature,
entropy and radial velocity of the gas next to its density. The projected
surface density is the *Cylindrical annuli* geometry with the axis you choose.

**Star formation.** The *Star formation* tab takes a centre (the selected
SubFind target, or a point), an aperture radius in physical kpc, R_200, R_500
or the table's unit, and a bin width in Myr. *Compute* reads the gas and the
stars of the same snapshot within the aperture and shows:

- the instantaneous rate, the sum of the gas `sfr` in M☉/yr as the snapshot
  states it, with the number of gas particles and of star-forming ones;
- the history: the mass formed per bin of lookback time (or of cosmic time,
  from the *Time axis* choice, without computing again), as a rate in M☉/yr,
  with the instantaneous rate marked at its end.

The figure and the summary state what the numbers are: the aperture and the
centre, the redshift, the mass summed (the stars' initial mass when the
snapshot stores it, which is the mass formed and needs no correction for mass
loss; otherwise the current mass, said to underestimate it), the bin width and
the snapshot's own Omega_0, Omega_Lambda and h used for the times. Stars
without a valid formation time or mass are counted and said. A run needs a
comoving snapshot, which is what stores formation scale factors. If the other
particle type is not open in a window, the backend opens it for the run and the
dialog closes it with itself. It is grey, with the reason, for a table that is
not the gas or the stars of a Gadget snapshot, or without the `sfr` or `age`
block.

*Save PNG…* and *Save PDF…* write the figure; *Save CSV…* writes the table
(lookback and cosmic time of each bin, mass formed, rate, number of stars,
cumulative mass), with the provenance on the first lines. *Save FITS…* asks the
backend once for the table as a FITS file with the centre, aperture, cosmology
and definitions in its header, kept in its Workspace Exports, and copies it to
the file you choose; a second save copies the same file. *Run again on newest
snapshot* is not offered here: an object of one output is not carried to
another.

### Properties of every object: stellar mass and black-hole mass

*Tools ▸ Object Properties…* in the window of a SubFind or FoF catalogue
computes, for every group or subhalo at once, the stellar mass, the gas mass,
the instantaneous star formation rate, the mass of the black hole and the
particle counts, from the catalogue and the gas, stars and black holes of the
same snapshot (the whole types, not a loaded sample). These are the columns of
the stellar mass – black-hole mass relation, the first check of a calibration
of the black-hole feedback. Like *Profiles of This Object*, it needs the gas
of the snapshot open in a window; the stars and the black holes are taken from
a window of the session when one is open, else the backend opens them for the
run and the dialog closes them with itself. It works the same on a Remote
backend, where only the table travels.

The dialog has the definitions at the top (below), **Compute** and **Cancel**
(the run is a backend task with a progress line; a group catalogue of 29,000
objects takes about 25 s), and three tabs:

- **Plot**: a scatter plot of any two columns, logarithmic by default, opening
  on the preset *M★ – M_BH* (the button brings it back). Dragging and the
  wheel move and zoom; *Reset view* fits the axes again. Clicking a point
  selects the object in the table and in the catalogue window, which frames it
  as a double-click does (the object has to be among the rows that window has
  loaded). Objects with no value on an axis, or not positive on a logarithmic
  one, are counted in the line under the plot, not drawn as zero.
- **Table**: one row per object, units in the headers, sortable by a click on a
  header (this is a result table: its order is not the catalogue's) and
  filterable by a range on any column; the filter also applies to the plot.
  Selecting a row selects the object in the catalogue window; a double-click
  on the row frames it there, centred as a double-click in the window's own
  table does (a click on a point of the plot does both). An object selected in
  the window is marked in the table and the plot. Return in a limit field of
  the filter applies the filter; it does not run Compute again.
- **Definitions**: what each column is, the centre, the aperture, the cosmology
  and the provenance, as the backend wrote them, and its warnings.

*Observed relations.* With M★ on x and a black-hole mass on y, the plot can
carry two published relations of black-hole mass with the mass of the bulge,
each as a line with its intrinsic scatter as a band, and says what share of the
plotted objects lies within the scatter:

| Relation | Fit | Scatter |
|---|---|---|
| Kormendy & Ho 2013 (ARA&A 51, 511, Eq. 10), classical bulges and ellipticals | M_BH / 10⁹ M☉ = 0.49 (M_bulge / 10¹¹ M☉)^1.16 | 0.29 dex |
| McConnell & Ma 2013 (ApJ 764, 184, Table 2), dynamical bulge masses | log M_BH = 8.46 + 1.05 log (M_bulge / 10¹¹ M☉) | 0.34 dex |

These are relations with the *bulge* mass of observed galaxies, not with the
total stellar mass. The stellar mass of an object here is everything inside its
aperture, which for a disc galaxy is more than its bulge, so such an object is
expected to lie to the right of the relation; the plot says so beside the
choice. The fits are drawn as published, with no conversion of the IMF or the
Hubble constant.

*Saving.* *Save PNG…* and *Save PDF…* write the plot with its definitions
written on it. *Save CSV…* and *Save FITS…* write the table as the backend
writes it (the definitions, cosmology and units in the header lines or cards);
the first save asks the backend for the same run again with the files, which
takes as long as the run, and a second save copies the files at once.

The route behind it is `POST /v1/catalogue/object_properties`, or
`/v1/tasks/object_properties` with progress and cancellation
([backend API](../../technical/backend-api/datasets.md)). Every choice is a
request option and is written into the answer and into the files. The dialog
starts from these defaults: the particles within 30 kpc of the centre, the most
massive black hole, centrals only for a subhalo catalogue, and for a legacy FoF
catalogue whose stars carry a potential the potential minimum of the stars as
the centre (the centre of mass the legacy catalogue states is hundreds of kpc
from the galaxy of a cluster; the tooltip of the centre choice says so).

- **Which particles belong to an object.** *catalogue*: the catalogue's own
  per-type masses, black-hole mass and SFR (instant, no pass over the
  snapshot). *members*: the particles of the object's own runs of rows
  (`OffsetType`, `LenType` of a Gadget-4 HDF5 catalogue), which needs the
  snapshot sorted by group as Gadget-4 writes it; the backend checks it against
  the catalogue's stellar mass and refuses with the reason if it is not. A
  legacy `group_tab` indexes its own list of IDs, which the snapshot does not
  carry, so it cannot do this. *aperture*: the particles within a radius of the
  centre, either physical kpc or a multiple of the object's stellar half-mass
  radius (measured from the stars within a search radius, 100 kpc unless you
  say). All objects are done together, so tens of thousands of groups
  take under half a minute.
- **The centre.** The catalogue's own (SubFind's potential minimum; the centre
  of mass for a legacy FoF catalogue, which for a cluster can lie hundreds of
  kpc from the galaxy), the star with the lowest potential within the object's
  R_200c (needs the snapshot's potential block), or the density peak of the
  stars by shrinking spheres.
- **Which black hole.** The most massive one within the object (ties: the
  closest to the centre), the closest to the centre, the one with the lowest
  potential, or the sum. The subgrid black-hole mass is used when the snapshot
  stores it, else the particle mass, and the answer says which.
- **Which objects.** Centrals only or satellites too (subhalo catalogues), the
  N most massive, a minimum stellar mass and a minimum number of stars.
- **The simulation group's definitions.** *Group's definition* sets all of the
  above at once, as the simulation group's scripts do (the choices above are then
  greyed). It needs SubFind's subhalo files of a Gadget-3 run (`sub_NNN`, whose
  `PID` block lists the particle IDs of each subhalo) and the snapshot's black
  holes; the stellar masses come from the catalogue's `SMST` block (index 4, the
  stars), declared in M☉ with the snapshot's own h removed. The h is the
  header's `HubbleParam`, never a value written into a script. There are three:
  - *Nearest black hole within 2 half-mass radii* (their post-processing tool,
    `Association = 0`): each subhalo takes the black hole nearest to its centre
    (any black hole of the snapshot) and keeps it when that distance is below 2 ×
    `RHMS`; M★ = `SMST[4]`, M_BH = `BHMA`. A black hole can belong to several
    subhalos.
  - *Each black hole's nearest subhalo* (`Association = 1`, one row per black
    hole): each black hole takes the subhalo nearest to it and is kept when closer
    than 2 × that subhalo's `RHMS`. A subhalo with several black holes appears
    several times. By visual comparison only, this is the association that
    looks like the simulation group's reference figure (it keeps the black holes
    far from their subhalo's centre); the other association gives the same cloud
    without them.
  - *Centrals* (their stand-alone analysis): only the subhalos of groups with no
    low-resolution particles (`NCON = 0`) and a total mass above the *Minimum
    group mass*; the black hole is the most massive (`BHMA`) within `RHMS` of the
    subhalo's centre; a central's M★ is the sum of the stars of its own ID list
    (`PID` from `SOFF`, `SLEN` rows) that lie within 36 comoving kpc/h of its
    centre, a satellite's the catalogue's `SMST[4]`.

  The table adds *BH distance (table units)* (comoving kpc/h, the unit of their
  colour scale) and *M★ from ID list* (1 for a central whose M★ was summed from
  the snapshot). Not reproduced, by agreement with the group, because they are
  accidents of their scripts: the loop over a group's satellites that stops at
  the first satellite without a black hole (here such a satellite is kept, so the
  satellites after it are not left out), the zero filters applied separately to the
  stellar and black-hole masses, which can pair a mass with another object's,
  the group skipped when no black hole lies within 36 ckpc/h of its centre, and
  the end of a central's ID list taken from the next subhalo's offset (a central
  alone in its group would take in the group's unbound particles; here `SLEN` is
  used, and the two gave the same M★ for every central checked), and the periodic
  wrap of the distances (their scripts subtract positions directly; the two
  agree away from the faces of the box, as for a zoom-in at its centre).
  SubFind's centre is
  used for both (their shrinking sphere shrinks by 1.5 per step to 100
  particles, SubFind's potential minimum is not that); a comparison that
  involves another centre says so.

Masses are in M☉ and rates in M☉/yr, physical (h removed); the answer carries
the cosmology. FITS and CSV copies go to the Workspace Exports with the
definitions in the header.

### Black-hole histories from the run's logs

A Gadget-3 run with black holes writes a `blackhole_details` folder: one text
file per MPI task, with a line for every black hole at every time step (its
ID, position, mass, accretion rate, the Eddington rate and the gas around it).
A black hole moves between tasks, so its history is spread over all the files.
VisIVO reads them together, on the machine that holds them, and plots the
history of any black hole by its ID: mass, accretion rate and Eddington ratio
against redshift, cosmic time or scale factor.

There are two ways in.

- **From a log file or folder.** *File ▸ Open* on the `blackhole_details`
  folder (it is listed as one item, like a CASA image) or on a file of it opens
  the *Black-hole history* window. A task file of a run with several of them
  stands for its folder, so the task files are read together, whichever you
  pick: opened from a file, the window says so ("Opened from
  `blackhole_details_0.txt`: the index is that of its folder, so all 256 task
  files … are read together"). A lone file, or one that is not a task file
  (a table beside it, say), is read as itself. The *Choose…* button in the
  window follows the same rule as *File ▸ Open*.
- **From the black holes of a snapshot.** Open the snapshot's type 5 table,
  select a black hole in the 3-D view (or in the table) and choose *Tools ▸
  Black holes ▸ Black-Hole History…*. The window looks for the
  `blackhole_details` folder beside the snapshot or the folder that holds it;
  when it is not there it asks for a file of it, and remembers the answer for
  that run. In the window of a SubFind catalogue, *Object Properties…* has a
  **Black-Hole History…** button: it draws the black hole the object's rule
  picked (the `bh_id` column).

The first read of a large run can take minutes; it shows its progress and can
be cancelled. It leaves an index on the backend's machine, so every later
request (another black hole, another window, the next day) starts from that
index and only reads what the run has written since; on a synthetic run of
17,000 black holes the list takes 0.4 s instead of 37.8 s (the time on a full
run is still to be measured on the cluster). On a cluster the index can be built
beforehand, from a login node, so that the first open finds it ready:
`python -m app.bh_details <blackhole_details folder> --workspace <the launcher's workspace>`
(from the `backend/` folder of the VisIVO source or image; the launcher's
`VISIVO_WORKSPACE` does the same when it is set). The backend of that workspace
finds the index with no further setting. A last line that is not complete yet is
left for the next read, never half-read. Press **Read logs** again to follow a
run in progress; the window says when the run has written more.

The list has every black hole of the logs (the most massive first) with its
steps, redshift span, final mass and fate: *seeded* (the seeding line of the log
matches its first step in time and position) and *absorbed by*. Select several
black holes to draw them together (up to twelve). The three plots share their
x axis; zoom with the wheel and drag to move.

**Units.** Give the window a snapshot of the run (it does when it is opened
from one) and the masses are in M☉ with h removed, and the cosmic time is that
of the snapshot's own Ω₀, Ω_Λ and h. Without one the masses stay in M☉/h and only
the redshift and the scale factor are offered. The logs are in code units
(10¹⁰ M☉/h); accretion rates are in M☉/yr either way (h cancels). The
**Eddington ratio** is the log's accretion rate over its own `MdotEdd`, so it
does not depend on any unit.

**Mergers.** The step lines do not say who swallowed whom. A black hole whose
ID stops before the logs end is called *absorbed* when another black hole, within
50 length units (comoving kpc/h) of where it was last logged, jumps in mass at
that step by what it weighed (within 20 per cent); the jump is the mass that
is above the previous step's updated mass, which accretion does not explain.
These mergers are marked by dashed vertical lines and listed under the plots as
*inferred from a mass jump*, with the distance. A completed `SWALLOW` line, when
the run writes one, is a record and is drawn solid; the lines that say a merger
was *refused* (`would like to swallow … but …`) are counted and are not mergers.
A merger whose absorber changes task at that step, or that happens in the
last steps of the logs, can be missed.

**Save PNG** writes the three plots; **Save CSV** writes the plotted columns,
with the units, the binning and the mergers as comment lines. A history longer
than 4000 steps is shown binned (the last mass of each bin, the mean accretion
rate weighted by the step), and the window says so.

### Run logs: star formation and black holes

A run also writes plain-text logs at every time step. *Tools ▸ Run Log Plots…*
plots one column against another, follows the file while the run goes, and
works on a Remote backend (the log stays on the cluster; the backend reads it
and the desktop plots).

- **Opening.** *Add…* in the window, or *File ▸ Open* on a file named like the
  logs of the code (`sfr.txt`, `blackholes.txt`, also `sfr_1.txt`). Any other
  whitespace-separated file, with an optional `#` header, opens from *Add…*; a
  file of numbers is never taken for a log by its content alone, so tables keep
  opening as catalogues. Several logs, of one run or of several, go on the
  same plot; the legend names the log when there are several, the column when
  there are several.
- **Columns.** Names come, in this order, from the ones you gave, the header of
  the file, the code's documented layout for the logs it knows, else
  `col1, col2, …`. `sfr.txt` has five columns: time, the stellar mass formed in
  the step, the star formation rate of the gas (M☉/yr), the rate of the step
  (M☉/yr) and the total stellar mass. `blackholes.txt` has six: time, the
  number of black holes, their total mass, the accretion rate, the dynamical
  mass and the Eddington rate. These are the layouts the codes' sources
  document; a file with another number of columns is read as `col1, …` with a
  note, and *Name columns…* gives it names and kinds (time, mass, mass rate in
  code units, mass rate already in M☉/yr, count, value) once, remembered for
  files of that name.
- **Units.** The first column of a cosmological run is a scale factor, and
  *redshift* and *cosmic time (Gyr)* are added as columns. They use the run's
  cosmology from its parameter file (`parameters-usedvalues`, beside the log or
  one folder up; or choose another), or the Ω_m, Ω_Λ and h you type. Masses and
  mass rates are converted from code units to M☉ and M☉/yr (the `h` of the
  parameter file applies). *Units: as the code writes them* leaves the numbers
  alone. *Time is* decides between a scale factor and a code time from the
  parameter file's `ComovingIntegrationOn`; without a file a log whose times
  are all at most 1 is taken as a scale factor, and the window says so. A scale factor above 1 (a run continued past the present) gives a negative
  redshift; it is drawn as it is, since it is the right value for that time.
- **Plot.** Line, points or both; linear or logarithmic axes; the x axis may
  be any column (redshift is drawn running backwards, so time goes left to
  right); several y columns share the axes. Dragging or zooming turns
  *Autoscale* off. The legend is a column beside the axes, never over the
  curves, in the exports too.
- **Follow.** *Follow, every N s* reads only the bytes added since the last
  look. A line the code is still writing (no newline yet) is waited for; a log
  that was replaced by a new run (shorter, or another start) is read again from
  the beginning. A very long log is thinned to at most 100,000 lines per read
  (every k-th and the last), and the status says so.
- **Export.** *Save PNG…* and *Save PDF…* write the figure as shown; *Save
  CSV…* writes the plotted columns of every log with their units in comment
  lines.

Removing a log from the list frees what was read for it; the backend keeps
nothing between reads.

### Smoothed slices and grids

A single particle's temperature or density says little on its own; a figure
needs the field the particles sample. The backend interpolates any gas
quantity with the SPH kernel (the same cubic spline, Wendland C4 or Wendland C6 and the same
smoothing lengths as the projected maps) on a plane, axis-aligned or the
camera's, or on a uniform grid over a box. The product is a FITS image or
cube in kpc, in the quantity's physical unit, that opens like any other image
or cube. The quantity is either interpolated directly (a density) or averaged
with the volume or mass weights, and the header says which, with the kernel
and the number of particles used. Particles just outside the box that reach
into it count, and so do those across a periodic face. Technical details:
[SPH-smoothed slices and cubes](../../technical/backend-api/particle-smooth.md).

In the window of a gas component, *Tools ▸ Smoothed Slice / Cube* makes it. It is
a tool you switch on, like *Selection Diagnostics*: its parameters are in
**Inspector ▸ Parameters**, one row per number (the centre, the window and the
box corners are x, y and z rows), and the image or cube opens in its own window
when the run ends. Switching the tool off, or closing the particle window, gives
up a run still under way; switched on again, the form starts from the scene's
defaults. There is one block per tool, so one smoothing run at a time (the old
dialog could be opened several times); *Enter* in a number makes the product. The
block follows the window while it stays on: columns added or remapped, and the
unit, are taken at the next grid check.

- **Quantity**: any numeric column, derived ones (`temperature`, `entropy`)
  included.
- **Slice** takes a plane perpendicular to x, y or z through the centre you
  give, or the camera's plane: its focal point, facing the view as it is now
  with the view's up direction (*Read the camera again* takes it again after
  you turn the view). The window is a width and a height in the table's
  units, with square pixels. *Set the centre from…* offers the centre of the
  rows drawn, of a selected region, the selected particle, the camera's
  focal point or the SubFind group or subhalo selected in a catalogue window of
  the session.
- **Cube** takes a box (*Set the box from…* offers the rows drawn, the
  selected region, or the box as it is now moved to be centred on the selected
  SubFind target) and the voxels along its longest side (*Longest side*), the
  others keeping the voxels near-cubic.
- **Kernel**, **Kernel scale**, **Weighting** (volume, the SPH interpolant, or
  mass, the mass-weighted mean), the Shepard normalisation (always on for the
  mass weighting) and the **Periodic box** (the snapshot's own by default,
  none, or a length).

Before anything runs the block shows the grid the backend would make: the
size, the passes over the particles and the peak memory for a cube, or why it
refuses (a grid above the limit, a plane without extent). *Make slice* or
*Make cube* runs it as a backend task with a progress strip and *Cancel*; a
click right after typing in a field waits for the grid check and then runs, and
a grid that is refused says so on the status line. A failure is shown with the
backend's own message. The slice opens in the image window and the cube in the cube window, so every image or cube tool
applies. The backend, local or on a cluster, holds the file; only the image or
the grid is read from it. The product opens on the backend the particle window
works with, even if you switch the backend in Settings while the run goes on.
While you edit the plane, the centre or the window, an answer from an earlier
*Read the camera again* is ignored, so it never overwrites what you typed.

Every length box (centre, window, box corners, period) is in the table's own
unit, which a line under *Where* states (for a comoving snapshot, `ckpc/h`); a
box's tooltip gives the full unit. The image's axes are written in
physical kpc. If no particle's kernel reaches the plane or the box (a centre
outside the data with the periodic box off), the run ends with a message
saying what to move and no blank image opens. A window that spans dozens of
periods of a box you typed (or that the run states) is refused with the number
of periods and what to change: set the periodic box to *None*, or to the real
length. A run that fails ends its progress strip and says why in a message
in front. *Cancel* stops the backend within about a second.

The same block grids the particles' velocity for the velocity viewer
(*Tools ▸ Velocity Field*): see [Velocity fields](velocity-fields.md).

A box or sphere selected in the window keeps only the particles inside it, also
for the smoothing: take a margin around the area you want, since the kernels of
the particles just outside would reach in. The component must be gas with a
smoothing length (`hsml`); for dark matter, stars and a SubFind catalogue the
entry answers with the reason in a message and goes back off (it is not greyed,
because macOS menus show no tooltip on a greyed entry). A plain table of particles
(a VBT or an IPAC file) is offered without one, the backend estimating the
lengths from the distance to the 32nd neighbour as the projected maps do.

### Move through simulation time

When the backend finds other numbered outputs beside the open one
(`snap_000`, `snap_001` … or `snapdir_000/snap_000.0` …), a **Snapshot
Timeline** section appears in the left dock with the output number,
its position in the series, the time and the redshift. **Previous**, **Next**,
the slider and **Play** move through the series with the same particle type.
Outputs without that type (an early output with no stars yet), or that cannot
be read, are skipped, and the card says how many. A catalogue opened from
several files at once has no timeline.

Each linked quantity window moves with the step and keeps its quantity (by
column name), colour map, stretch, representation, size (by column name), render
budget, the splats' width, the ray-traced light, the axes, box and shells
switches, camera and position. The new window takes the old one's place without
a visible swap: the same frame, screen, zoomed state, keyboard focus and how far
the left dock is scrolled. The colour range is recomputed for the new output. A
missing quantity, or an output that fails to open, is reported in the status
bar. The selection is cleared at every step: a row in one output is not
claimed to be the same particle in the next.

### A simulation that is still running

When the backend runs next to a simulation, the snapshots it writes can be
looked at while the run goes on. A snapshot whose files are not all there yet,
or that is still being written, is reported as **being written** and is not
opened. The backend never shows a half-written snapshot with fewer particles
than it will have. A snapshot that stays incomplete for a quarter of an hour
is reported as **broken**. A snapshot has to be quiet for 30 seconds before it
counts as finished (`VISIVO_SNAPSHOT_SETTLE_S` on the backend).

**New snapshots appear in the timeline.** While the Snapshot Timeline card is
on screen, the window asks the backend every 60 seconds whether the run has
written a new output and whether the newest ones are whole. The interval is
set on the card (*Look for new outputs every*, 0 for never), and **Look now**
asks at once. Nothing is asked while the window is minimised or hidden,
or while the application is in the background. When something is not whole, the
card lists the newest outputs with their state: an output being written reads
"being written (files 12/16)" with what is missing, and is greyed (the same
text is its tooltip), a broken one says so. Next, Previous, Play and the
slider step over them. When a newer output is complete the card offers
**Go to newest (snap_012)**; the timeline never moves on by itself.

**Opening a snapshot being written.** Opening one from *File ▸ Open…*, Recent
or a timeline step says "The snapshot is still being written (12 of 16 files
written …) — try again when the run has finished writing it." It is a notice,
not an error, and an output that a step found being written is not skipped
from then on.

**Run a diagnostic again on the newest snapshot.** *Selection Diagnostics*
and *Phase Diagram (all gas)* have **Run again on newest snapshot** in their
parameters. It
takes the last computation of the diagnostic you are on (histogram, profile, phase
diagram or totals) and runs it again, unchanged (same fields, weights,
binning, range and centre mode, same filters) on the newest complete snapshot
of the same series. The snapshot is opened on the backend, the dialog works
on it from then on, and its first lines say which snapshot it is and which it
was. Results of the previous snapshot are cleared so the two are not mixed. A
SubFind object as the centre is not carried over, because its row belongs to
the catalogue of the first snapshot: choose the shrinking sphere or a point,
and note that a point stays the same coordinates, not the same object. If the
dialog is already on the newest complete snapshot it says so and runs
nothing. The rerun is not yet recorded as a replayable recipe.

**Copy a region to this computer.** A region of a snapshot that is too large
for the laptop can be cut out on the backend and brought home. In the
particle window of a Gadget snapshot, *Tools ▸ Copy Region to This
Computer…* offers:

- *what*: the box and sphere regions applied in the window, or the SubFind
  group or subhalo selected in a window of the same session (not both at
  once; a scalar filter is not carried over, since it would have to exist for
  every particle type);
- *particle types* and *properties* to keep, listed from the plan with all of
  them ticked (positions and ids are always kept);
- *Largest copy*, 2 GiB by default.

The dialog first shows the plan: how many particles of each type, and the
size against the limit, before anything is written. **Copy to this
computer…** asks for a folder, runs the crop as a cancellable task on the
backend and downloads the Gadget HDF5 file it wrote, with the header, units
and particle ids of the original. A file of the same name in the folder is
never replaced (the copy is numbered). The file the backend wrote in its
Workspace Exports is removed once the download is complete. With *Open the copy
when it is here* ticked, the file opens in a window of this computer's own
backend, also when the window you copied from works on a cluster or the
backend address saved in Settings names another host. The entry
is there on a local backend as well, where it simply writes a smaller file.
It is greyed nowhere: where it does not apply, a click says why. A snapshot
still being written is refused until the run has finished writing it.

The backend routes are in the
[technical notes](../../technical/backend-api/exports.md).

### Compare physical quantities

*Tools ▸ Quantities ▸ Add Another Quantity…* adds a pane to the window: another view of the
**same loaded particles**, coloured by a different quantity (for example `rho`
beside `temperature`), in a 1, 2 or 4 pane layout with pop-out
([Compare quantities in panes](particle-panes.md)). The *COMPARISON* section at the top of the left dock
names the view's quantity (the tool that adds another is in *Tools* and in
*Inspector ▸ Analysis*, with the rest of the window's tools); the toolbar above the
panes (1 / 2 / 4, **Linked**, **render**) is there from the start. In *Visual
Encoding*, **Colour by** chooses the quantity, **Colormap** only the palette,
and **Range and scale…** the view's range and stretch.

*Tools ▸ Compare Density, Temperature, Sound Speed* (or **Compare quantities**
in the toolbar above the panes) does it in one step for a gas component: three
linked panes showing `rho`, `temperature` and `sound_speed`, on the camera,
selection and filters of the pane you were looking at. Panes that are already
open are reused (the first three, in slot order) before new ones are added. It
is grey, with the missing column named in its tooltip, when the table has no
`sound_speed` (it needs `U`) or no density or temperature column.

### Maps of one object: density, temperature, entropy

*Tools ▸ Object Maps: Density, Temperature, Entropy* (or **Object maps** in the
toolbar above the panes) opens the same three linked panes as projected maps of
the gas: the surface density, and the mass-weighted temperature and entropy.
Panes already open are reused. It needs `rho`, `temperature` and `entropy`
(the entropy needs `U`, and `NE` when the file has it; otherwise the fully
ionised value is used, as the column states).

- **The object.** Select a SubFind group or subhalo of the same snapshot (in
  its catalogue window) before running it, and the maps are centred on it.
  Without one, they are centred on what the view showed and as wide as it
  showed.
- **How wide.** A SubFind object is framed by its own radius (R200, R500 or the
  half-mass radius, with a margin), as a double-click frames it. A legacy FoF
  group (`group_tab`) lists no radius, and the group as a whole is tens of Mpc
  across, so the maps cover a physical box instead: **1000 kpc** across by
  default, the *box* field next to **Object maps** in the toolbar (physical
  kpc, read the next time you run it). Its centre is not the group's centre of
  mass, which a lopsided or merging cluster has far from its core: it is the
  deepest gas potential within 2000 kpc of it (a few seconds on tens of
  millions of particles; if the table has no `potential` column the
  catalogue's centre is used and the status line says so). The status line, the
  figure and the FITS headers state the box and how the centre was found.
- **One region.** The three panes share the camera, the depth (a cube as deep
  as the map is wide; change it in the ray-traced card's *Slab*, and *Match
  rendering* keeps the three equal) and the image
  size. The views look along the direction the view had, without
  perspective. The particles are sized by their smoothing length (`hsml`) and
  weighted by their mass, so each pane is an SPH reconstruction.
- **What each map is.** A density is a sum (mass per area); a temperature or
  an entropy is the mean along each line of sight, weighted by the mass.
  Averaging, not summing, is what a quantity of this kind needs. Colour map
  and range stay each pane's own.
- **Colour bars.** The temperature and entropy panes show their physical range
  in K and keV cm²; the density pane shows its column in relative units. The
  saved maps are in physical units.
- **Save Maps…** (the ray-traced card's *Output* section) renders the maps of
  the group's panes on the camera and depth shown and saves one FITS per map
  and a figure of the row. Size is the shorter side of the *Size* chosen,
  square. The maps always use **every particle of the component**, read by the
  backend from the snapshot's files, whatever sample the window draws; the
  figure's footer and the FITS headers (`NPART`, `NTABLE`) give the count. The
  particles are sized by `hsml` when the table has it, so the maps are an SPH
  reconstruction. The FITS files have a linear kpc grid, `BUNIT`, the redshift,
  h, a, the depth, the box (`BOXKPC`), the framing, the weight, the kernel and
  the smoothing source; the figure has a
  colour bar in physical units for each map, `z` in the title and a scale bar
  in kpc. The files are named after the figure you choose:
  `object_maps.png`, `object_maps_map_1_surface_density.fits`,
  `object_maps_map_2_temperature.fits`, and so on.

An SPH map depends on the kernel, the smoothing-length definition and the
weight. The **Kernel** choice in a ray-traced pane's *Projected map* group
(cubic spline M4, Wendland C4 or Wendland C6) applies when the particles are
sized by `hsml`, and is shown only then. The saved view, the Object maps and
Save Maps use the kernel chosen, and the panes of a comparison share it. A map from another code that uses a different kernel, an
emission-weighted temperature or an entropy computed from the projected
temperature and density will differ for that reason; the FITS header states
what was used.

- **Linked** (on by default; the toolbar button for every pane, the button in a
  pane's header for that pane): the panes share camera, selection, filters,
  shape, size, render budget and ray-traced light. Quantity, colour map, range
  and stretch stay per view. Turn it off to make one view `UNLINKED`.
- **render** (the toolbar chip, on by default): turn it off to keep camera and
  selection linked but let shape, size, budget and light differ.
- A filter or *Load more* in one view keeps the group's camera; *Reset
  Camera* frames the new rows in every view.
- A view drawn on the backend (*View ▸ Rendering ▸ Remote*) follows the
  group's camera but does not lead it; switch it to *Local* to lead.

### Several components in one picture

A cluster zoom-in shows its structure when each component has colours of its
own: the gas hot, the dark matter blue-grey, the stars white, the black holes
as markers. Tick **Several components** under the *Shape* of a particle type
(it is there when the snapshot has more than one type and is open on the
backend). The window takes the camera it had, and the **COMPONENTS** card opens
in the left column.

- **The list** has one layer per component, the front one on top, drawn from
  the back of the list to the front. The tick shows or hides a layer. ▲ and ▼
  move it, which matters for an absorbing layer: it dims what is *behind* it
  in the list. *Add component…* lists the snapshot's types (with their particle counts
  when the backend gives them; those already in the picture are greyed) and
  *All components*; *Remove* takes one out. Each
  layer is also a row under the dataset in Session Data (select it to edit it;
  Delete removes it).
- **Look** applies a common look from the backend to the selected layer (*Gas density (hot)*,
  *Gas, coloured by temperature*, *Cool gas absorbing what lies behind*, *Dark
  matter*, *Stars*, *Black holes*). A new layer starts from the look for its
  type. Everything else can be changed after it: **Colour map**, **Scale**
  (logarithmic, linear, asinh), **Intensity**, **Colour by** (a column whose
  mass-weighted mean along each ray gives the hue: the gas's temperature, say),
  **Composite** (*Adds light*, or *Absorbs what is behind it* with an
  **Opacity**) and, for black holes, the **Smallest** and **Largest** marker
  radius (the size follows the logarithm of the mass, and never exceeds 3 % of
  the picture's height) and the **Marker opacity**. Black holes take the layer's
  colour map by mass, and **Intensity** below 1 fades them.
- **Brightness is fixed on the first picture** and kept as you turn the view, so
  it does not flicker. *Re-measure brightness* measures it again from what is on
  screen. Changing a layer's scale or *Colour by* measures it again by itself.
- **Save look** keeps the layer's look for its particle type: a new picture of
  any snapshot starts from it. The list, the looks and the brightness are kept
  for the snapshot and come back when you tick **Several components** on it
  again.
- **Quality**: while the view moves, each component draws a sample of its
  particles (each standing for the ones left out; at most 1.2 million shared
  between the visible components, 20 000 to 600 000 each), so the view stays
  interactive. At rest, *every particle* is drawn, which takes a few seconds
  for tens of millions; *Sample always* skips that, and *Draw every particle*
  does it once. The note under the card says which the last frame was.
- **Save still…** (under the card's picture settings, also File > Save View As)
  renders the picture on the backend with every particle and asks where to save
  the PNG. **Output**, at the bottom of the card, does the same step by step
  (*Render Still*, *Save Image…*, *Save Light…* as FITS) and makes an orbit
  movie (MP4).

The first picture of a snapshot reads every component's particles on the
backend, which took about two minutes for the 130 million particles of a
cluster zoom-in (44.8 million gas, 58.8 million dark matter, 28 million stars);
the next pictures draw from what it kept, in a fraction of a second as a
sample and about two seconds as the whole. The backend keeps four components
ready: more than four layers in the picture prepare some again at every move,
and the card says so. Changing a layer's *Colour by* prepares its particles
again.

Components are drawn by the backend, on whatever it runs on, so this works
with a local or a remote backend and the *Local*, *Remote* and *Auto* rendering
modes make no difference to it. The column filters of the particle type the
window opened do not apply to the other components; a layer's own filter comes
with a look such as *Cool gas absorbing what lies behind*. The picture is not
yet in the VR headset, which draws one component at a time.

Details: [technical notes](../../technical/design/gadget-snapshots.md).
