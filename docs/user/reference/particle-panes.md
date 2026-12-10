# Particle window: compare quantities in panes

The 3-D window of a simulation's particles (a Gadget snapshot, a VBT table,
an IPAC or CSV table treated as particles) compares quantities side by side
in one window, with the same panes the [cube viewer](cube-viewer.md) has.
Every pane shows the **same loaded particles**, coloured by a different
quantity.

## The toolbar

The strip above the panes is the cube window's, and it is there as soon as the
window opens, on one pane:

- **1 / 2 / 4**: the layout. Choosing two or four panes while fewer quantities
  are shown adds panes with the next quantities (the same as *Tools ▸ Compare
  Quantity…*); choosing fewer hides panes, which keep their quantity and come
  back with the layout. The sidebar's comparison card counts the panes the
  layout shows ("LINKED COMPARISON · 2 VIEWS") and names the hidden ones apart
  ("+2 NOT SHOWN"). With two panes, a second click on the "2" turns the
  split from side by side to one above the other, and back. The "2" shows the split
  (two columns or two rows) and its tooltip says what the click does; *View ▸ Stack
  Two Panes* is the same switch.
- **Linked**: the panes follow each other's camera, selection, filters and
  snapshot step. It is dimmed while there is one pane. It is on when every pane
  is linked; a pane's own *Linked* button (below) leaves or joins alone.
- **Compare quantities**: one action that opens three linked panes on density,
  temperature and sound speed of a gas component (the same as *Tools ▸ Compare
  Density, Temperature, Sound Speed*). It is grey when the table lacks one of the
  three columns; the tooltip says which.
- **render**: linked panes also match their rendering (shape, size, render
  budget, ray-traced light). Switch it off to compare rendering alternatives
  while the camera and selection stay linked. It follows **Linked**, as in the
  cube window.

## Add a pane

*Tools ▸ Quantities ▸ Add Another Quantity…*, or choosing two or four panes in the toolbar, adds
a pane. The layout grows from one pane to two and then to four, and the new
pane takes the next quantity that is not shown yet (density, temperature,
entropy, then other physical columns; coordinates and velocity components are
skipped). The new pane opens on the camera and the selection of the pane you
were looking at. Going back to one pane keeps the active pane's view. With four
panes, close one (see below) before adding another.

## What a pane has

- **Header**: a ● that is filled and blue on the *active* pane, the
  quantity with a ▾ menu, and how it is drawn (points, splats or
  *ray-traced*, and *on backend* when it is streamed). Click anywhere in a
  pane to make it active. The left dock shows the controls of the active pane:
  colour map, range and scale, shape, size, render budget and ray-traced
  light.
- **▾ menu**: *Colour by* (the quantity), *Linked to the other panes*,
  *Pop out to a window* or *Dock back into the grid*, and *Close this pane*.
  The first pane belongs to the window; closing it closes the window.
- **Linked / Unlinked** button: a linked pane follows the camera and the
  selection of the others. Unlink it to explore on its own; link it again and
  it takes the others' view.
- **⤢ / ⤡**: fills the workspace with this pane, and restores it. The
  pane-layout toggle also leaves it.
- **⤴ / ⤵** (or a double click on the header): the pane moves to a window of
  its own, for a second screen, and the grid keeps its place with a
  *Pane N · detached* card. Closing that window, or *Bring back*, docks it
  again. A popped-out pane stays linked.

Quantity, colour map, colour range and scale belong to each pane. Camera and
selection are shared while panes are linked; the *render* chip of the toolbar
also shares shape, size, render budget and ray-traced light
(see [Compare physical quantities](gadget-snapshots.md#compare-physical-quantities)).

## Session Data

*Session Data* in the left dock lists, for the particle window:

- the particle type being drawn, with its row count;
- one *quantity* row per pane. Click a row to make that pane active (a pane the
  layout hides comes back with a four-pane layout); the number on the row says
  which pane it is. Two panes on the same quantity are two rows, told apart
  as "rho (pane 1)" and "rho (pane 4)";
- the SubFind catalogue of the same session when its window is open: click the
  row to raise that window.

## The catalogue table

The table under the particle window keeps the order of the data: a row number is
the row's place in it, and the selection, the filters and the SAMP messages name
rows by that number, so the table cannot be sorted by a column. Clicking a
column header says so in the status bar.

## Memory

The particles of a window are loaded once. A pane does not copy them: all the
panes of a window look at the same rows, the same positions and the same
vertex data, and only the arrays that differ per pane (the colour values and
the size vectors) are its own; after a filter the linked panes still share the
filtered rows. With about one million particles loaded, four panes took about
10 % more application memory than one. Each pane still draws in its own view,
which holds its own copy of the points on the graphics card, so the graphics
memory grows with every pane shown or kept. A pane whose view is not on screen
draws nothing, and a ray-traced pane renders only when it is shown. A
streamed pane (*View ▸ Rendering ▸ Remote*) that stays hidden for a couple of
seconds gives its backend session back and asks for a new one, with its camera
and settings, when it is shown again.

Axis mapping is per pane: a pane whose axes differ from the first pane's
computes its own positions; panes with the same axes share them.

## Filters

The filters are the group's. A filter applied in any linked pane gives every
other linked pane of the table the same rows, from one query; a pane that is
still loading takes them as soon as it is free, and a pane that you link again
takes the filters of the others. An unlinked pane keeps its own filters, and a
filter set in it does not reach the others.

The filter controls of the Inspector (*Analysis ▸ Filters*: Add, Remove, Clear All,
Apply) belong to the active pane and change with it. Applying or clearing from an
unlinked pane filters that pane only; from a linked pane it filters every linked
pane.

## Saved layout

The layout, the quantity of each pane (by column name), the slot each pane sat in,
the linked flags and the active pane are remembered for each table. A table always opens
on one quantity; *Tools ▸ Restore Last Comparison* brings the saved comparison back, with
every pane in its slot.
A two-pane layout is shown side by side or one above the other according to the
width of the window it is opened in; the same two panes are shown either way. The first pane in the
saved list is the one of the window itself, wherever it sat in the grid. A layout saved
by an earlier version has no slots and comes back with the panes in the order they were made.
A table opened with fewer than two panes remembers nothing.

## Known limits

- The headset shows the quantity of the first pane; following the pane you
  make active on the desktop is not done yet.
