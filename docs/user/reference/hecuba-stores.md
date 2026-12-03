# Hecuba stores

A ChaNGa run can stream its snapshots into a Hecuba store (Apache Cassandra or
ScyllaDB, through the Hecuba data store of the Barcelona Supercomputing Center).
VisIVO reads the particles from the store, as the VisIVO Importer does, and opens
them like a Tipsy snapshot: gas, dark matter and stars, one table of points at a
time.

A store is not a file, so it opens through a small **descriptor** file with the
suffix `.hecuba`. Write it once, next to your other data:

```json
{"alias": "changa_stream.snap"}
```

The alias is the one the run gave the `StorageDict`. A descriptor may also be the
alias alone on one line (lines starting with `#` are comments). Open it with
*File ▸ Open…*; the file type *Hecuba store descriptors* lists it.

## What the backend needs

- The **Hecuba Python client**, installed in the environment that runs the
  backend. It is optional: without it the descriptor opens with a message that
  says so, and nothing else changes. On a cluster, install it where the backend
  runs.
- The contact points of the store in the backend's environment, as Hecuba reads
  them (`CONTACT_NAMES`, `NODE_PORT`).

## What is read

The dict holds one `StorageNumpy`, a table of float64 with one row per particle
and 14 columns: `mass x y z vx vy vz rho temp eps metals phi type tform`. The
`type` column (0 gas, 1 dark matter, 2 star) splits the rows into families:

| Family | Name in the dialog | Columns |
|---|---|---|
| gas | gas | `mass x y z vx vy vz rho temp eps metals phi` |
| dark | dark matter | `mass x y z vx vy vz eps phi` |
| star | stars | `mass x y z vx vy vz eps metals phi tform` |

Rows of another type are left out. The store states no units: values show as
stored. Everything the 3-D points window does with a Tipsy family works on a
family here: sampling, filters, ray-traced light, projected maps, panes, the
copilot and the headset.

The array is fetched when the descriptor is opened and kept whole in the memory of
the backend until the last family of it closes. Closing and opening again fetches
it again, so a run that has streamed further is read as it is now. Data of the
store are not watched: reopen to refresh.

The client connects to the store when it is imported and when it is asked, so
both have a deadline: 30 seconds, or `VISIVO_HECUBA_TIMEOUT` (seconds) in the
backend's environment. A store that does not answer, or fails, is reported once
and the same answer is given for the next 30 seconds
(`VISIVO_HECUBA_RETRY_SECONDS`), so browsing a folder does not wait again for
every classification. Two windows opening one descriptor at once share one fetch.
