# Reference

One page per viewer and tool: what each menu entry, button and setting does,
in a line or two. For a task explained step by step, start from the
[use cases](../use-cases/index.md).

## Viewers

- [Spectral cube viewer](cube-viewer.md): the cube window, its panes, the
  3-D view, channels and the *Tools* menu.
- [Image viewer](image-viewer.md): 2-D FITS images, layers, contours,
  measurements and the image *Tools* menu.
- [VBT tables](vbt-viewer.md): point clouds and volumes from the VisIVO
  Server tools.
- [Velocity fields and cosmic flows](velocity-fields.md): streamlines,
  glyphs and basins of 3-D velocity fields.
- [Cubes in a VR headset](vr.md): opening a cube on a Meta Quest 3, the
  controls and the tools in the headset.

## Analysis

- [Moment maps](moment-maps.md)
- [Spectral analysis tools](spectral-tools.md): line lists, Gaussian fits,
  line-width maps, baselines, stacking.
- [Regions, PV diagrams, noise](region-pv-noise.md)
- [Kinematic Lasso](kinematic-lasso.md): select an object in 3-D with a
  double click.
- [Source finding and cross-matching](source-finding.md): SoFiA-2 and
  external catalogues.
- [Polarimetry](polarimetry.md): Stokes cubes and RM synthesis.
- [SED fitting](sed-fitting.md)
- [Cosmology tools](cosmology.md)

## Data and archives

- [Catalogues, HiPS, and SAMP](catalogues-hips.md)
- [Working with TOPCAT, Aladin and DS9](interoperability.md)
- [VLKB archive](vlkb-archive.md)
- [SKAVA Discovery tab](skava-discovery.md)
- [Simulation snapshots (AREPO)](simulations.md)
- [PLUTO simulation output](pluto-output.md)
- [Raw points, raw grids and FLY files](raw-descriptors.md): the VisIVO
  Importer's descriptor formats, read without conversion.
- [HDF5 tables, volumes and images](hdf5-files.md): any HDF5 file, read in
  place, with a dataset picker and hyperslabs.
- [Gadget snapshots](gadget-snapshots.md): particle types of a Gadget
  snapshot, one file or several, with units and derived gas columns.
- [RAMSES outputs](ramses-outputs.md): the particles of an `output_NNNNN`
  folder, one family at a time, with units from its info file.
- [Tipsy and ChaNGa snapshots](tipsy-snapshots.md): gas, dark matter and stars
  of a Tipsy binary file, with ChaNGa's auxiliary arrays as columns.
- [Hecuba stores](hecuba-stores.md): particles streamed by a ChaNGa run into a
  Hecuba store, opened through a small descriptor file.
- [VTK files](vtk-files.md): legacy and XML grids as cubes, polydata as points,
  PLUTO's `.vtk` output as a simulation volume.
- [The importer's XML tables](importer-xml-tables.md): the XML index of binary
  fields, and VOTable BINARY and BINARY2.
- [Other simulation codes (yt)](yt-simulation-meshes.md): Enzo, FLASH, Athena,
  Chombo, AMReX, GAMER and ART meshes as gas cells, when yt is installed.
- [Compare quantities in panes](particle-panes.md): 1, 2 or 4 panes of one
  particle window, pop-out, Session Data.
- [Ray-traced particles](raytraced-particles.md) and
  [ray-traced volumes](raytraced-volumes.md)

## Output and help

- [Figures, movies and linked views](publication-output.md)
- [Scientific Copilot](copilot.md)
- [Troubleshooting](troubleshooting.md)
- [Glossary](glossary.md)

```{toctree}
:hidden:

cube-viewer
image-viewer
vbt-viewer
velocity-fields
vr
moment-maps
spectral-tools
region-pv-noise
kinematic-lasso
source-finding
polarimetry
sed-fitting
cosmology
catalogues-hips
interoperability
vlkb-archive
skava-discovery
simulations
pluto-output
raw-descriptors
hdf5-files
gadget-snapshots
particle-panes
ramses-outputs
tipsy-snapshots
hecuba-stores
vtk-files
importer-xml-tables
yt-simulation-meshes
raytraced-particles
raytraced-volumes
publication-output
copilot
troubleshooting
glossary
```
