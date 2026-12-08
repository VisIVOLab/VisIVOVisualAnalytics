<div align="center">

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/_static/visivo_logo_white.svg">
  <img src="docs/_static/visivo_logo_light.svg" alt="VisIVO" width="260">
</picture>

# VisIVO Visual Analytics

**Interactive analysis of astronomical data cubes, images, catalogues and
simulations — on your desktop, with the heavy computation wherever the data
lives.**

[**Documentation**](https://visivo.readthedocs.io/) ·
[User guide](https://visivo.readthedocs.io/en/latest/user/reference/getting-started.html) ·
[Backend API](https://visivo.readthedocs.io/en/latest/technical/backend-api.html) ·
[Building from source](BUILDING.md)

[![DOI](https://zenodo.org/badge/1428760358.svg)](https://doi.org/10.5281/zenodo.23669666)

</div>

---

VisIVO Visual Analytics is a desktop application for exploring FITS spectral
cubes, 2-D maps, 3-D catalogues and numerical simulations (particle snapshots,
halo catalogues and gridded volumes). FITS files open as they are, gzipped
(`.fits.gz`), tile-compressed (`.fz`) and scaled-integer ones included, and so
do CASA images and MIRIAD datasets. It pairs a native Qt/VTK client with a
Python compute service, so the same interface works whether your data sits on
the laptop in front of you or on an HPC cluster on another continent — the
client renders, the service computes next to the data, and only the result
travels.

It is developed by [**VisIVOLab**](https://visivolab.oact.inaf.it) at INAF –
Osservatorio Astrofisico di Catania and is part of the wider VisIVO family,
alongside the [VisIVO Server](https://visivo.readthedocs.io/en/latest/technical/server/visivo_server.html)
command-line toolkit, with which it shares data formats.

## What it does

**Spectral cubes** — slice navigation, cutting plane, probe spectra, isosurface
and GPU volume rendering (composite, MIP, MinIP), camera ROI, animation export.
Cubes larger than memory open from a brick pyramid: a preview first, then the
detail where the camera looks. A line cube opens through a default mask that keeps
its connected emission and leaves the noise out. Isosurfaces at several levels;
stills of any 3-D view as PNG, PDF or SVG; velocities, frequencies and
brightness in the units you pick.

**Maps and products** — moment maps of orders 0–10 with channel ranges and RMS
masking; line-width (FWHM) and equivalent-width maps; polynomial or median
baseline subtraction; spectral stacking across cubes; position–velocity
diagrams; MAD-based noise estimation; line fits with several Gaussian or
Lorentzian components. Each tool takes its parameters in the Inspector.

**Regions and measurement** — box, circle, polygon, annulus and polyline
regions with statistics, profiles along a path and Gaussian fits; a
geodesic 3-D "kinematic lasso" for selecting coherent structures in a cube;
region import/export in CRTF and ds9 formats.

**Polarimetry** — Stokes Q/U/V companions, polarised intensity and angle, and
rotation-measure synthesis over the frequency axis.

**Molecular lines** — LTE optical depth, excitation temperature, column
densities, N(H₂) and mass from ¹³CO and C¹⁸O cubes, per region and as maps.

**Simulations** — Gadget snapshots (formats 1, 2 and HDF5) and SubFind/FoF halo
catalogues, RAMSES outputs, Tipsy/ChaNGa snapshots, PLUTO output, VTK files,
HDF5 files, VBT particle tables and other codes through yt, read out of core
with their units and periodic boxes; AREPO meshes and PLUTO polar, cylindrical, spherical
and stretched grids resampled to Cartesian cubes. Several fields of one run
share a view, slices go along any axis, and values and coordinates can be shown
in physical units. Particles are drawn as points, splats or ray-traced images,
and projected maps integrate the SPH kernel along the line of sight. Several
quantities or snapshots sit side by side on a linked camera and a timeline.
Named 3-D selections feed exact diagnostics over every selected particle:
histograms, radial, cylindrical and axial profiles, phase diagrams, and
physical totals (mass, momentum, kinetic and thermal energy). Gadget runs add
phase diagrams of all the gas, SPH-smoothed slices and cubes, per-object
masses, profiles and maps, black-hole histories and plots of the run's logs,
also while the run is still writing. Velocity fields
have streamlines, glyphs and basins of attraction; a cosmology calculator and
power spectra complete the set.

**Images and surveys** — WCS-aware multi-layer 2-D images with additive and RGB
blending, blink, step, swipe and side-by-side panels, linked in sky coordinates to cubes, and publication figures (PNG,
PDF, SVG, EPS) with a live preview; all-sky HiPS, 3-D catalogue scatter, the ALMA
Science Archive, VLKB archive cutouts with compact-source and filament overlays, SED fitting, and
SAMP with TOPCAT, Aladin and DS9: images and catalogues are sent and received,
and selected rows are linked both ways.

**VR headset** — a cube, a simulation snapshot (several particle components
together), a catalogue or a velocity
field explored in a Meta Quest, opened from the desktop by a pairing code or
over the USB cable with the VisIVO VR app; selections, moments, PV slices and
HI measurements are computed on the full cube by the backend, and what is
made in the headset opens on the desktop.

**Scientific Copilot** — ask questions in natural language; every number is
produced by a real backend tool rather than generated text, with provenance and
a reproducibility script. Works with a hosted model or one you run yourself.

**Large data and HPC** — the same features against a backend on a cluster
node: data is read where it is, products are computed there, and cubes and
particle sets too large to ship are rendered on the node's GPU and streamed
to the desktop.

The [user guide](https://visivo.readthedocs.io/en/latest/) documents each of
these, including the scientific interpretation of the products, not only the
buttons that make them.

## Getting it

### Packaged builds

[`.github/workflows/release.yml`](.github/workflows/release.yml) builds
ready-to-run packages for all four targets and attaches them to the GitHub
release for any version tag (`1.0`, `v1.0.0`, …):

| Platform | Package |
|---|---|
| macOS (Apple Silicon / Intel) | `VisIVOVisualAnalytics-macos-{arm64,x86_64}.dmg` |
| Linux x86-64 | `VisIVOVisualAnalytics-linux-x86_64.tar.gz` (extract, then run `./VisIVOVisualAnalytics`) |
| Windows x86-64 | `VisIVOVisualAnalytics-windows-x86_64.zip` |

Each package ships its **own Python runtime with the backend's dependencies
already installed**, so a release runs on a machine that has no Python at all.
These builds are unsigned and intended for internal testers: on macOS, open
them the first time with right-click → Open.

### From source

Get the source with
`git clone https://github.com/VisIVOLab/VisIVOVisualAnalytics.git`, then see
[BUILDING.md](BUILDING.md), which has step-by-step recipes for macOS, Linux
and Windows (MSVC 2022). In short, you need Qt 6.10+, VTK 9.5+ built with Qt
support, cfitsio, a C++17 compiler, and Python 3.11+ for the backend.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_PREFIX_PATH="/path/to/Qt;/path/to/VTK"
cmake --build build --parallel
```

## Running it

Start the application. On first launch it finds or creates a Python
environment, starts the backend itself, and walks you through the token step
before the main window opens — there is nothing to configure for local use.

To run the backend yourself instead:

```bash
cd backend
python3 -m venv .venv && source .venv/bin/activate
pip install -r requirements.txt
uvicorn app.main:app --host 127.0.0.1 --port 8000
```

then start the client with `--no-backend-autostart`.

### Against a remote backend

Run the service on the machine that holds the data, then point the client at it
in **Settings ▸ Backends**: the server URL and the access token the backend
printed at startup. The client never needs the files themselves.

For clusters, the repository ships an Apptainer definition and a SLURM
launcher that allocates a node, starts the service, waits for it to answer, and
prints the SSH tunnel command:

```bash
apptainer build visivo-backend.sif apptainer/backend.def
bash scripts/launch_backend_slurm.sh --sif visivo-backend.sif \
     --bind /data --partition gpu --time 04:00:00
```

The [multi-user backend guide](https://visivo.readthedocs.io/en/latest/technical/multi-user-backend.html)
describes what a shared backend does and does not isolate — read it before
exposing one to colleagues.

## How it fits together

```
┌──────────────────────────┐        HTTP + WebSocket/WebRTC
│  Desktop client (C++)    │  ◄──────────────────────────────►
│  Qt 6 · VTK 9            │        token + session headers
│  interaction, rendering  │
└──────────────────────────┘
                                   ┌───────────────────────────┐
                                   │  Compute service (Python) │
                                   │  FastAPI · astropy · numpy│
                                   │  next to the data         │
                                   └───────────────────────────┘
```

The client owns interaction and rendering. The service owns the data: it
memory-maps FITS so only the requested pixels are read, and runs CPU-bound work
in a process pool so the event loop stays responsive. Cubes too large to ship
are rendered server-side and streamed as video.

Every request carries a **token** and a **session id**: sessions keep each
client's datasets, tasks and results separate, and expire when idle.

The [architecture note](https://visivo.readthedocs.io/en/latest/technical/architecture-note.html)
is the long version.

## Development

```bash
# C++ tests — no VTK or Qt Widgets needed
cmake -S tests -B build-tests && cmake --build build-tests
./build-tests/VisIVOTests

# Backend tests — synthetic FITS fixtures, no real data
cd backend && pip install -r requirements-dev.txt && pytest -q
```

Documentation sources live in [`docs/`](docs/) and are mirrored to
[`VisIVOLab/VisIVO-doc`](https://github.com/VisIVOLab/VisIVO-doc), the repository
Read the Docs builds <https://visivo.readthedocs.io> from; see
[`.github/workflows/sync-docs.yml`](.github/workflows/sync-docs.yml) (or
`scripts/sync-docs.sh` for a manual sync).

Release notes and the development history are in [CHANGELOG.md](CHANGELOG.md).

## Citing

If VisIVO Visual Analytics contributes to work you publish, please cite the
software and this repository. A paper describing the architecture and the
kinematic-lasso selection method, *VisIVO Visual Analytics: a hybrid
desktop-service platform for SKA-era data cubes*, has been submitted to
Astronomy and Computing; this section will carry the reference once it is
published.

## Licence

Apache License 2.0 — see [LICENSE](LICENSE).

VisIVO Visual Analytics is developed by [VisIVOLab](https://visivolab.oact.inaf.it)
at INAF – Osservatorio Astrofisico di Catania.
