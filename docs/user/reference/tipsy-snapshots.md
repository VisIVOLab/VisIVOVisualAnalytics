# Tipsy and ChaNGa snapshots

A Tipsy binary snapshot, as ChaNGa, Gasoline and PKDGRAV write it, opens where
it lies, with *File ▸ Open…*. The backend tells a Tipsy file by its header, not by
its name (ChaNGa names are like `cosmo25.000128`), so use *File type ▸ All
files* when the name is not `.tipsy` or `.std`.

The snapshot holds up to three families, one table of points each, opened one
at a time like the particle types of a Gadget snapshot or the families of a
RAMSES output:

| Family | Name in the dialog | Columns |
|---|---|---|
| gas | gas | `mass x y z vx vy vz rho temp hsmooth metals phi` |
| dark | dark matter | `mass x y z vx vy vz eps phi` |
| star | stars | `mass x y z vx vy vz metals tform eps phi` |

The open dialog lists the families that have particles, with their counts.
Everything the 3-D points window does with a Gadget type works on a family:
sampling, filters, ray-traced light, projected maps, panes, the series stepper,
the copilot and the headset.

## What is read

- Both byte orders: big-endian (Tipsy's standard XDR) and the host's.
- The header with the padding word (32 bytes) and without (28 bytes).
- Positions, and velocities, as `float` or as `double`. The parameter file is not
  read; the size of the file says which layout it is.
- Nothing is read when the snapshot opens. A column is a strided view of the
  file, so a 100-million-particle file opens at once and each plot reads only
  the rows it draws.

A file is taken for Tipsy only when the counts in its header add up and its
size is exactly what the header and the records need. A file cut short is
therefore not a Tipsy file. One ambiguity cannot be resolved from the file: a
padded file missing its last four bytes has the size of an unpadded one.

## ChaNGa auxiliary arrays

Files beside the snapshot named `<snapshot>.<array>` (`.iord`, `.igasorder`,
`.HI`, `.massform`, ...) hold one value per particle of the whole file, gas then
dark then star. Each one that matches the snapshot is a column of the families
it covers:

- binary: a count (4 bytes, the snapshot's byte order), then that many 4-byte
  values (8-byte when the file's size says so). `iord`, `igasorder` and the other
  particle orders are integers, every other array is real;
- ASCII: the count on the first line, then one value per line. It is parsed
  when you first use the column and kept until you close the dataset.

A file that is neither (a `.param`, a `.log`, a `.starlog`, an array of another
snapshot or of another size) is left out. Three-component arrays are not read.

## Units

A Tipsy file states no unit, no box and no cosmology. Values show as the
numbers in the file (code units), and nothing is periodic. Type a factor and
a unit for a column in the Inspector if you know them. `hsmooth` is shown as
stored: its kernel convention depends on the code that wrote the file, so it
is not used as a smoothing length. The renderers estimate theirs from the
neighbours.

## Series

The snapshots of a run step as the particle types of a Gadget run do when the
file names carry a number in their first part (`snap_000100.std`). A name like
`cosmo.000128` has none there and is a series of one.
