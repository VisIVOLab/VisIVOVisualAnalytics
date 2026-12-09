# From the desktop to the VR headset

You will send a cube from the desktop to a Meta Quest 3 by showing the
headset a QR code, work on it in VR with the hand menu and the tool palette,
and then send a simulation volume to the same headset.

## You need

- A Meta Quest 3 with its controllers, on a network with internet access,
  with the *VisIVO VR* app installed (once, with the USB cable: see
  [The VisIVO VR app](../reference/vr.md#the-visivo-vr-app)). Without the
  app, the Quest Browser pairs by code too, with one *Enter VR* press.
- The HCG 44 cube `hgc44.fits` from the demo data, and for the second part
  the PLUTO density `rho.0000.flt` from
  [Large cubes and simulations](05-large-cubes-and-simulations.md).
- VisIVO Visual Analytics on the desktop. It comes set up for the pairing
  service hosted by INAF; *Settings ▸ Backends ▸ Headset Pairing* shows it,
  with *Restore Pairing Defaults* if it was changed.

## Steps

### Pair the headset

1. Open `hgc44.fits` on the desktop. Choose *Tools ▸ Views ▸ Open in VR
   Headset…*. The *Open in VR Headset* dialog shows a large pairing code, the
   time it has left (five minutes) and a QR code.

   ```{figure} img/08-vr-from-the-desktop-1.png
   :alt: The Open in VR Headset dialog with a pairing code, its countdown and the QR code.
   :width: 70%

   The pairing code and its QR code.
   ```

2. On the Quest, open *VisIVO VR* from the App Library. It shows a camera
   view of your room. Look at the QR code on the computer's screen from
   about 30 to 50 cm (the first time, allow the app to use the headset's
   cameras). If the camera cannot be used, type the code in the app and
   press *Connect*.

3. The dialog follows the pairing: *The code was entered: the headset is
   connecting…*, then *Headset connected.* with a *Disconnect* button. If the
   code expires, *New Code* asks for another.

4. You are in VR in front of the cube, with no other step. Further cubes
   from the desktop go into the same session. *Exit VR* in the hand menu
   takes you back to the app's scanner.

   In the Quest Browser instead of the app: open
   `https://vr.visivolab.oact.inaf.it/`, type the code, press *Connect*, and
   press *Enter VR* when the cube has loaded.

### Work in VR

5. Hold the cube with a grip: it follows your hand. With both grips you move,
   turn and scale it between your hands. Y resets the view, B undoes the last
   change of the look.

6. Press X on the left controller to open the hand menu. It stands in front of
   you until you press X again. Its tabs are *Display*, *Range*, *Select*,
   *Measure* and *More*; point the right controller's ray at a control and
   pull the trigger. *Display* sets the colour map, the threshold (also in
   multiples of the noise) and the opacity. *More ▸ Guide* explains the
   controls.

   <!-- Screenshot pending (see SHOTLIST.md): img/08-vr-from-the-desktop-2.png -->

7. Press A on the right controller to open the tool palette. Its icons are
   grouped by task: *Explore*; *Kinematic Lasso*, *Spectrum probe* and *Box
   region*; *Velocity range* and *Spatial crop*; *Moment* and *PV slice*.
   Point at an icon to read what it does, pull the trigger to pick it. Look
   at your wrists for help on the controls and for the selection's numbers.

   <!-- Screenshot pending (see SHOTLIST.md): img/08-vr-from-the-desktop-3.png -->

8. Pick *Kinematic Lasso* and pull the trigger on a galaxy. The selection
   is drawn in the cube, and its window gives the HI measurements: the
   integrated flux with its error, the systemic velocity, W20 and W50.

9. Pick *Spatial crop*. The crop box has a dot on each face: pull the trigger
   on a dot and drag to move that face, or drag the inside to move the whole
   crop. When the crop stays still, the page reads the cropped part again at
   a finer level and draws it in place. The label over the box says so, for
   example *the crop binned 2× (level 1)*.

10. What you make in the headset (spectra, moment maps, PV slices,
    selections) reaches the desktop: *Tools ▸ Views ▸ Headset Activity* lists
    it.

### A simulation volume

11. On the desktop, open `rho.0000.flt`. With the headset still connected,
    choose *Tools ▸ Views ▸ Show on Headset*: the cube goes to the page
    already open, with no new code. If the backend has not built the cube's
    brick pyramid yet, the page shows *Preparing the cube…* with a percentage,
    then the cube.

12. The page treats it as a simulation. The density spans seven decades, so it
    arrives on a log scale; the box has the grid's proportions and its axes
    are X, Y and Z. The default threshold is the one the desktop starts from (a quarter of the way from the median to the maximum, along the log scale). Spectral
    tools (lasso, spectrum, moments, PV) are greyed, with the reason.

    <!-- Screenshot pending (see SHOTLIST.md): img/08-vr-from-the-desktop-4.png -->

13. For a file with several fields (a PLUTO output with several variables on
    disk, a VBT volume), the last row of the *Display* tab is *Variable*, one
    chip per field. Each field keeps its own look, and the crop stays. Here
    only the density is on disk, so the row is not shown.

    With two or three fields, *Rendering ▸ Overlay ▸* on the *Display* tab
    draws them in one view. *Fields* adds or removes a field, *Edit* picks
    the one the rows below set (colour map, *Log*, threshold, colour max,
    opacity), *Sum* adds their light and *MIP* shows the brightest, and
    *On* shows the overlay. Each field has its own colour bar, and the
    readout gives every field's value at the point.

    The clipping plane, isosurfaces and the exploded view are described in
    [Large cubes and simulations](05-large-cubes-and-simulations.md).

### A particle snapshot in several components

14. Open a simulation snapshot in the particle window and tick *Several
    components* under *SOURCE REPRESENTATION* (gas, dark matter, stars, black
    holes, each with its own look). *Show on Headset* sends the whole set: the headset draws the
    components together, black holes as rings sized by mass, and the wrist
    menu's *Display ▸ Components ▸* shows, hides and reorders them. See
    [Cubes in a VR headset](../reference/vr.md).

### Without internet: the USB cable

15. Open *Advanced (USB cable)* in the same dialog. With the Quest in
    developer mode and connected by USB, *Open on Headset* installs and starts
    the VisIVO VR app, which goes straight into VR.

## What you get

The headset and the desktop share one backend session. The headset draws a
reduced copy of the cube (256³ at most by default) and refines the crop from
the brick pyramid; the lasso and the spectrum probe work on the full cube.
The selection's numbers follow SoFiA-2's definitions. Each product made in
VR is saved in the desktop's Workspace Exports with the steps that made it.

## Next

- [Cubes in a VR headset](../reference/vr.md) and
  [Quickstart and pairing](../reference/vr.md).
- [Controls and the hand menu](../reference/vr.md).
- [Analysis in the headset](../reference/vr.md) and
  [Point tables, catalogues and velocity fields](../reference/vr.md).
- [The headset from the desktop](../reference/vr.md) and
  [Troubleshooting](../../technical/vr/troubleshooting.md).
