# Polyline regions and the profile along a path

A polyline is a path of two or more vertices (a jet, a filament, a ridge, a PV
cut); the profile along it is the value of the image, or of the channel of a cube,
against the distance walked along the path. Both viewers, the image window and
the cube window, share one model, one tool and one backend call (issue #494).

## One shape, no new mechanism

A polyline is the region model's existing `Line`, with any number of vertices
(`src/gui/RegionModel.h`). Nothing was added to the model, the list, the
Session Data tree, the region properties editor or the overlays:

| Need | Already there |
|---|---|
| Listed, selected, hidden, renamed, undone, saved | `RegionList`, `RegionSessionController` |
| Drag a vertex, move the path | `HandleKind::Vertex` and the overlay's handles |
| Add or remove a vertex | `withVertexInserted`, `withVertexRemoved`, in the region's right-click menu (now in both viewers; `nearestVertex` tells which vertex a click means) |
| Type the vertices, in pixels or a sky frame | `RegionPropertiesBlock` |
| ds9 `segment`, CRTF | `backend/app/regions.py` |
| The PV tool's path | `Path from region` in the cube, `Extract PV in Linked Cube` from an image |

What the issue added to the model is the name: a line of three vertices or more is
listed as `Polyline n`, a line of two as `Line n` (`RegionList::nextName`).

## Drawing

*Tools ▸ Regions ▸ Polyline Region* in the cube viewer, and the *Profile* tool of the image
viewer (*Tools ▸ Measure ▸ Profile*, drawing a polyline when its *Draw* setting says so; a
`Path` entry in the region shape strip arms the same shape) is the polygon's gesture with no closing side: click each vertex,
double-click or right-click to finish (`RegionMode::Polyline` in both
`vtkWindowImage` and `vtkWindowCube`). It reuses the polygon's vertex list, its
double-click handling and its draft actor, left open and unfilled; the finished
draft goes through `regionFromDisplayed("polyline", ...)`, which puts the vertices
in source pixels exactly as the polygon's are, so a path drawn on a decimated
level keeps its place. The two-point line drag of the image viewer is the other *Draw* choice of the same *Profile*
tool.

## The tool

`PathProfileTool` (`src/gui/PathProfileTool.{h,cpp}`) is the one implementation
for both viewers, in two parts:

* `PathProfileSettings`: the controls, claimed through the viewer's
  tool-settings stack so they show in Inspector ▸ Parameters: the path, the
  channel (cube), the sampling width in pixels (with the arcsec it is, once a
  profile has told the pixel scale), *Measure* and *PV along path*.
* `PathProfileTool::measure(Request)`: asks `POST /v1/regions/profile/{id}`,
  plots the answer in a `ProfileWidget` (its footer saves PNG and CSV) and calls
  back so the window keeps a product in Session Data. How a pixel is named on the
  sky and how a product is registered are the Request's callbacks, the only
  difference between the viewers.

*Analyse* on a line or polyline (right-click menu, Session Data, the Regions
tools) runs the same function at the width set in the panel, so there is one way
to profile a path.

The cube profiles the channel on screen (the page says which). A moment map in
the slice backdrop is not profiled: the backend reads the cube.

## Backend

The profile is `app/line_profile.py` as it was (#503): it already samples a
polyline along its whole length, one pixel apart, averages `width` parallel
cuts across each leg, and reads the file in small windows, so it runs on a local
or a remote backend alike and holds nothing afterwards. Two tests pin the
done-when of the issue: a path through collinear vertices gives the very samples,
offsets and values of the line between its ends
(`test_a_straight_polyline_gives_the_profile_of_the_line`), and a bent path on a
synthetic plane gives the values the plane has along each leg
(`test_a_bent_path_follows_its_vertices`).

CRTF now has the path as one `polyline[[x, y], ...]` (a two-vertex line stays a
`line`), read and written; ds9 keeps `segment`.

## Memory

A profile opens no dataset and caches nothing on the backend: the request reads a
few windows of the file and the answer is a few arrays. On the client the arrays
live in the plot window (`WA_DeleteOnClose`) and the product's rows. The tool
keeps one plot per path (asking again replaces it) and closes the plot of a path
that leaves the list (`closePlotsExcept`, called from every region list change)
and has the window remove every Session Data row kept from that path (a cube keeps
one per measurement) through its own `removeSessionProducts`, which frees the
registry entries. Undo of the deletion brings the path back, not its plot or rows:
measure it again. Removing a row closes the plot that shows its numbers
(`forgetProduct`, called from the viewers' session removal).

Editing a path while its plot is open (a vertex dragged, added or removed, the
Properties block) reads the profile again (`remeasureMoved`, from the same region
list change, skipped while a drag is running so a drag costs one read). The tool
remembers the last request of each path for that; the re-read replaces the rows kept
before, so a drag does not pile rows up, and stays silent when the file cannot
answer (the older plot stays). The bookkeeping is `PathPlotBook` (header-only,
tested by `VisIVOPathPlotBook`).
