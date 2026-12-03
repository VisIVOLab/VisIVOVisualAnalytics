# The importer's XML tables

The VisIVO Importer read an XML file that does not hold data: it is a VOTable
whose rows describe fields of binary files. It opens directly, with *File ▸
Open…* (set *File type* to *Catalogues*), and the binary files are read where
they lie.

## The layout

The first table of the first resource is used. It declares these columns, found
by exact name in any order:

| Column | Meaning |
|---|---|
| `Species` | the table a field belongs to (`gas`, `dark`, ...) |
| `Arraysize` | elements per field, one to three integers (`1000`, or `64 64 64`) |
| `Field` | the column's name |
| `Precision` | bytes of one element |
| `Type` | `float`, `double`, `int`, `long int` or `long long int` |
| `Stride` | bytes between the end of one element and the start of the next |
| `Offset` | bytes from the start of the file to the first element |
| `Format` | the file's format (not used) |
| `href` | the file: a path relative to the XML's folder, or absolute |
| `Endianism` | `big` or `little` |
| `Rank` | components of the field |

A field of rank 3, such as a position, is read as three columns, `<Field>__1`,
`<Field>__2` and `<Field>__3`. Its components are interleaved: component `k` of
element `j` is at `Offset + k × Precision + j × (Precision + Stride)`, so a
position stored as `x y z x y z ...` has `Stride` `2 × Precision`.

```xml
<VOTABLE><RESOURCE><TABLE>
  <FIELD name="Species"/> <FIELD name="Arraysize"/> <FIELD name="Field"/>
  <FIELD name="Precision"/> <FIELD name="Type"/> <FIELD name="Stride"/>
  <FIELD name="Offset"/> <FIELD name="Format"/> <FIELD name="href"/>
  <FIELD name="Endianism"/> <FIELD name="Rank"/>
  <DATA><TABLEDATA>
    <TR><TD>gas</TD><TD>1000</TD><TD>pos</TD><TD>4</TD><TD>float</TD><TD>8</TD>
        <TD>0</TD><TD>binary</TD><TD>gas.bin</TD><TD>little</TD><TD>3</TD></TR>
    <TR><TD>gas</TD><TD>1000</TD><TD>mass</TD><TD>4</TD><TD>float</TD><TD>0</TD>
        <TD>12000</TD><TD>binary</TD><TD>gas.bin</TD><TD>little</TD><TD>1</TD></TR>
  </TABLEDATA></DATA>
</TABLE></RESOURCE></VOTABLE>
```

## What opens

Each species is a table of points, read as the 3-D catalogue viewer reads any
table: its columns are strided views of the data files. The open dialog lists the
species with their row counts. A species whose `Arraysize` has several integers
above 1 is a mesh; it opens as the table of its mesh points, x fastest, and
its geometry is stated in the table's description.

The same rules as the importer apply, with these stated differences:

- a row whose `Precision` is not the size of its `Type` here (4 for `float` and
  `int`, 8 for `double`, `long int` and `long long int`), whose `Type` is `long
  double`, or whose `Arraysize` has more than three integers, is skipped;
- a remote `href` (`http://`, `ftp://`, `sftp://`) is not fetched and its row is
  skipped;
- every skipped row is listed, with the reason, in the file's description;
- a data file too short for the layout is refused with the byte count it needs;
- all the fields of a species must have the same `Arraysize`.

An ordinary VOTable is not mistaken for one: the table must declare all eleven
columns.

## VOTable BINARY and BINARY2

Ordinary VOTables whose data is written as `BINARY` or `BINARY2` streams open as
catalogues like `TABLEDATA` ones: [Catalogues and HiPS](catalogues-hips.md).
