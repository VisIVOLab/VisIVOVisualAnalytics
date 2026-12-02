"""How the CASA fixtures in this folder were made (issue #495). Not run by the
tests: python-casacore has Linux wheels only, so it was run once in a Linux
container (``pip install python-casacore astropy``, ``python make_casa_fixtures.py
<output folder>``) and the results committed, minus casacore's lock files.

* ``cube4d.fits`` -> ``cube4d.image``: a 12 x 10 x 1 x 5 cube (RA, Dec, Stokes I,
  frequency), one beam, one tile.
* ``big.image``: 37 x 29 x 1 x 7, tiles of 8 x 8 x 1 x 3 (so the edge tiles are
  padded), a rotated sky (PC matrix), a pixel mask, one beam per channel.
  ``big_casacore.fits`` is what casacore's own FITS export writes for it, the
  reference the converted file is held to (masked pixels NaN, a BEAMS table).
"""
import shutil
import sys
from pathlib import Path

import numpy as np
from astropy.io import fits
from casacore.images import image
from casacore.tables import table

out = Path(sys.argv[1])


def cube4d() -> None:
    nx, ny, nf = 12, 10, 5
    data = np.random.default_rng(7).normal(0, 0.01, (nf, 1, ny, nx)).astype("f4")
    data[2, 0, 4:7, 5:8] += 1.0
    h = fits.Header()
    h["NAXIS"] = 4
    for i, n in enumerate((nx, ny, 1, nf), 1):
        h[f"NAXIS{i}"] = n
    h.update({"CTYPE1": "RA---SIN", "CRVAL1": 150.1, "CDELT1": -2.0 / 3600, "CRPIX1": 6.0,
              "CUNIT1": "deg", "CTYPE2": "DEC--SIN", "CRVAL2": 2.2, "CDELT2": 2.0 / 3600,
              "CRPIX2": 5.0, "CUNIT2": "deg", "CTYPE3": "STOKES", "CRVAL3": 1.0, "CDELT3": 1.0,
              "CRPIX3": 1.0, "CTYPE4": "FREQ", "CRVAL4": 230.538e9, "CDELT4": 1.5e6,
              "CRPIX4": 1.0, "CUNIT4": "Hz", "BUNIT": "Jy/beam", "BMAJ": 1.5 / 3600,
              "BMIN": 1.0 / 3600, "BPA": 35.0, "RESTFRQ": 230.538e9, "SPECSYS": "LSRK",
              "RADESYS": "FK5", "EQUINOX": 2000.0, "OBJECT": "TESTSRC", "TELESCOP": "ALMA",
              "DATE-OBS": "2019-05-04T01:02:03.000"})
    fits.PrimaryHDU(data, h).writeto(out / "cube4d.fits", overwrite=True)
    shutil.rmtree(out / "cube4d.image", ignore_errors=True)
    image(str(out / "cube4d.fits")).saveas(str(out / "cube4d.image"))


def big() -> None:
    nx, ny, nf = 37, 29, 7
    data = np.arange(nf * ny * nx, dtype="f4").reshape(nf, 1, ny, nx) * 0.001
    th = np.radians(20.0)
    h = fits.Header()
    h["NAXIS"] = 4
    for i, n in enumerate((nx, ny, 1, nf), 1):
        h[f"NAXIS{i}"] = n
    h.update({"CTYPE1": "RA---SIN", "CRVAL1": 83.8, "CDELT1": -1.5 / 3600, "CRPIX1": 19.0,
              "CUNIT1": "deg", "CTYPE2": "DEC--SIN", "CRVAL2": -5.4, "CDELT2": 1.5 / 3600,
              "CRPIX2": 15.0, "CUNIT2": "deg", "PC1_1": np.cos(th), "PC1_2": -np.sin(th),
              "PC2_1": np.sin(th), "PC2_2": np.cos(th), "CTYPE3": "STOKES", "CRVAL3": 1.0,
              "CDELT3": 1.0, "CRPIX3": 1.0, "CTYPE4": "FREQ", "CRVAL4": 345.796e9,
              "CDELT4": -244140.625, "CRPIX4": 1.0, "CUNIT4": "Hz", "BUNIT": "Jy/beam",
              "RESTFRQ": 345.796e9, "SPECSYS": "BARYCENT", "RADESYS": "ICRS", "OBJECT": "BIG",
              "TELESCOP": "ALMA", "DATE-OBS": "2021-03-02T10:11:12.000"})
    chans = np.arange(nf)
    beams = fits.BinTableHDU.from_columns(fits.ColDefs([
        fits.Column(name="BMAJ", format="E", unit="arcsec", array=(1.0 + 0.1 * chans).astype("f4")),
        fits.Column(name="BMIN", format="E", unit="arcsec", array=(0.5 + 0.05 * chans).astype("f4")),
        fits.Column(name="BPA", format="E", unit="deg", array=(10.0 + chans).astype("f4")),
        fits.Column(name="CHAN", format="J", array=chans.astype("i4")),
        fits.Column(name="POL", format="J", array=np.zeros(nf, dtype="i4"))]), name="BEAMS")
    beams.header["NCHAN"], beams.header["NPOL"] = nf, 1
    fits.HDUList([fits.PrimaryHDU(data, h), beams]).writeto(out / "big.fits", overwrite=True)
    target = str(out / "big.image")
    shutil.rmtree(target, ignore_errors=True)
    image(str(out / "big.fits")).saveas(target, newtileshape=[3, 1, 8, 8])
    im = image(target)
    # python-casacore: True is a masked (bad) pixel
    im.putmask(np.random.default_rng(11).random((nf, 1, ny, nx)) > 0.15)
    del im
    # this casacore build drops the BEAMS table on import; write the per-plane
    # beams in the image's own keyword, the layout casacore reads back
    t = table(target, readonly=False, ack=False)
    info = t.getkeyword("imageinfo")
    info["perplanebeams"] = {"nChannels": nf, "nStokes": 1, **{
        f"*{c}": {"major": {"value": 1.0 + 0.1 * c, "unit": "arcsec"},
                  "minor": {"value": 0.5 + 0.05 * c, "unit": "arcsec"},
                  "positionangle": {"value": 10.0 + c, "unit": "deg"}} for c in range(nf)}}
    t.putkeyword("imageinfo", info)
    t.close()
    image(target).tofits(str(out / "big_casacore.fits"), overwrite=True, velocity=False)


cube4d()
big()
