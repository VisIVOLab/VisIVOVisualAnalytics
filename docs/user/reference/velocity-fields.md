# Velocity fields and cosmic flows

The velocity-field viewer shows reconstructed peculiar-velocity fields
(CosmicFlows and similar): a 3-D grid of velocity vectors in km/s, read from a
FITS file with a length-3 component axis. Open it with *Data ▸ Open Velocity
Field…*, or with *File ▸ Open…* on such a file. A galaxy catalogue can be
overlaid to compare the reconstruction with observed motions.

## A velocity field from particles

A particle simulation has no grid, but its velocities can be put on one. In the
window of a Gadget gas component (or any particle table with `vx`, `vy`, `vz`
columns), *Tools ▸ Velocity Field* shows the *Smoothed Slice / Cube* parameters, in
**Inspector ▸ Parameters**, on their *Velocity field* product. The backend interpolates the three components
with the SPH kernel and the smoothing lengths of the projected maps on a
uniform grid over the box you set (*Set the box from…* offers the rows drawn,
the selected region or the SubFind target; give a cube, since this viewer's box
is a cube), and the result opens here, in the box it spans, with the same
streamlines, arrows, vorticity colouring and basins as a reconstructed field.

- **Weighting**: the default is the mass-weighted mean, f = Σ m v W / Σ m W,
  the usual one for a velocity. *Volume* weights by V = m/ρ instead; the two
  differ where dense and dilute gas overlap along a line of sight in the
  kernel. A velocity is always divided by the kernel sum.
- **Velocity**: *As stored in the snapshot*, or *Relative to the mean velocity
  inside the box*, which subtracts the mass-weighted mean velocity of the
  particles in the box so that a halo's own motion shows and not its drift
  through the box. The subtracted vector is written in the file (`VELREF`) and
  shown in the result.
- **Kernel**, **Kernel scale**, **Periodic box**, **Limit**: as for a smoothed
  cube. The grid shown before the run counts the three components.
- Units: the file is in the snapshot's physical km/s (a Gadget snapshot's
  `sqrt(a)` convention is applied with the factor the reader declares), the
  axes in physical kpc; the viewer's *Box size* is set to the box the grid
  spans, in Mpc. Voxels no kernel reaches are blank, and streamlines stop
  there.

The grid is only as good as the particles that sample it: where the kernels are
narrower than a voxel the result states how many (*unresolved*), and a
resolution finer than the smoothing length adds no detail. Streamlines from a
grid of the particles agree with those of the same field given on a grid
(tested on analytic flows), and of one halo's gas the streamlines at 24 and 48
voxels stay within 3% and 0.6% of the box of those at 96. Dark matter and stars have no smoothing length
in a snapshot read from the files, so for them the entry says why it is not
available; a loaded table of particles (a VBT or an IPAC file) gets the lengths
from the distance to the 32nd neighbour. The *relative to the mean velocity*
option counts the particles inside the box across a periodic face too, as the
smoothing does.

Technical details: [SPH-smoothed slices and
cubes](../../technical/backend-api/particle-smooth.md#particle-velocity-field).

## Flow

- *Streamlines*: traces that follow the flow from *Seeds* starting points.
  Convergent bundles mark attractors, divergent ones voids.
- *Arrows*: vectors sampled on the grid, at most *Max arrows*, sized by
  *Arrow scale* (relative to the grid, not to km/s).
- *Colour by vorticity*: colours the streamlines by the curl |∇×v| instead of
  the speed, to show shear and rotation.
- *Colormap*: the colour map of streamlines and arrows.

## Structure

- *Show basins*: watershed regions of the flow, the volumes that drain into the
  same attractor. *Basin type* chooses *Attraction (superclusters)* or
  *Repulsion (voids)*.
- *Overdensity (−∇·v)*: an isosurface of the converging regions, inferred from
  the velocity divergence.
- *Void (+∇·v)*: an isosurface of the diverging regions (voids, repellers).
- *∇·v level %*: the isosurface level, as a percentage of the peak.

The density shown here is inferred from a reconstruction, so it carries the
reconstruction's smoothing, bias model and selection function. Basin
boundaries depend on smoothing: check a boundary at two resolutions before
assigning a galaxy to a supercluster. Near the edge of the volume the flow is
constrained from one side only.

The *Camera* menu turns the view to *Front*, *Back*, *Left*, *Right*, *Top*
or *Bottom* (Ctrl+1 to Ctrl+6), as in the cube viewer.

## Region of interest

The viewer opens a large grid at reduced resolution.

- *Define ROI*: shows a box you drag to choose a sub-volume.
- *Load full-res ROI*: loads that sub-volume at full resolution; the status
  line gives its size and origin, for example
  `Full-res ROI: 128×128×128 at [64,64,64]`.
- On a grid small enough to load whole, the check reads *Define ROI (n/a, full
  res)*.
- *Box size (Mpc)*: the physical extent of the grid (0 means grid units). It
  turns grid indices into distances, so check it against your data before
  reading any value in Mpc.

## Galaxy overlay

- *Overlay galaxy catalogue…*: places a catalogue in the field's volume. It must
  be Cartesian (X, Y, Z in Mpc) in the field's own frame and origin; a sky
  catalogue is placed with a note that it may not align.
- *Remove overlay*: removes the galaxies, density and legend.
- *Galaxy size*: the point size.
- *Galaxy shape*: *Points*; *Velocity arrows* (the galaxy's measured velocity,
  needs vx, vy, vz); *Residual arrows* (v_galaxy − v_field). Both arrow kinds
  share one physical scale. A good reconstruction leaves small, unstructured
  residuals.
- *Galaxy color*: *Uniform*, any numeric column, *Speed |v|*, *Field agreement*
  (the cosine of the angle between the galaxy's velocity and the field's at its
  position) or *Residual |v|*.
- *Galaxy density*: bins the galaxies into a density field and shows its
  isosurface at *Density level %* of the peak.

Distances come from the catalogue. A redshift of 0 means "not measured" and
falls back to the catalogue's distance column; a row with neither (or a
negative redshift) is not drawn. After an overlay the status line gives the
mean field agreement, residual and bulk flow (km/s) over the galaxies.

## Bulk flow

- *Bulk flow vs radius…*: the mean velocity of the galaxies within a growing
  sphere about the observer, with *Reconstruction (at galaxies)*, the field
  sampled at the same galaxies. The two curves should agree out to the radius
  where the reconstruction is constrained.
- *Field bulk flow vs radius…*: the reconstruction's own bulk flow, without a
  catalogue.

Both plots open as tabs of a Results row under the view; asking again replaces the tab.

*Bulk flow: galaxies have no radial extent.* means the catalogue has no usable
distances.

Details: [Velocity-field viewer design](../../technical/design/velocity-field-viewer.md)
and the [velocity API](../../technical/backend-api/velocity.md).
