"""Reference sky positions for tests/test_cube_sky.cpp, from astropy.

The cube window places its pixels on the sky through the file's own projection
(AstroUtils, libwcs, built from the header cards the backend serves; issue
#741). This script records what astropy gives on the same synthetic cube
headers, so the client is checked against an independent implementation:

- pixel -> sky: wcs.celestial.pixel_to_world_values(x, y), 0-based pixels;
- sky -> pixel: wcs.celestial.world_to_pixel_values(lon, lat);
- the linear per-axis model the window used before
  (CRVAL + (i + 1 - CRPIX) * CDELT), and how many pixels it is off.

The headers are made up here (no file is read). Run from the repository root
with the backend's environment and paste the rows into the test:

    backend/.venv/bin/python tests/data/cube_sky_reference.py
"""
import math
import warnings

import numpy as np
from astropy.io import fits
from astropy.wcs import WCS, FITSFixedWarning

# astropy says so when it reads GLS the AIPS way: that reading is the point.
warnings.simplefilter("ignore", FITSFixedWarning)

N = 241  # pixels on each sky axis

# name: CTYPE1, CTYPE2, CRVAL1, CRVAL2, CRPIX1, CRPIX2, CDELT1, CDELT2, equatorial
GRIDS = {
    # 6"/px Sanson-Flamsteed at +45: the case of the issue.
    "sfl": ("RA---SFL", "DEC--SFL", 210.0, 45.0, 121.0, 121.0, -1.6667e-3, 1.6667e-3, True),
    "tan": ("RA---TAN", "DEC--TAN", 83.82, -5.39, 121.0, 121.0, -2.0e-3, 2.0e-3, True),
    "car": ("RA---CAR", "DEC--CAR", 150.0, 0.0, 121.0, 61.0, -2.5e-3, 2.5e-3, True),
    "sin": ("RA---SIN", "DEC--SIN", 201.37, -43.02, 121.0, 121.0, -5.0e-3, 5.0e-3, True),
    # AIPS's global sinusoid at +45: wcslib reads it with the latitude linear in y.
    "gls": ("RA---GLS", "DEC--GLS", 210.0, 45.0, 121.0, 121.0, -1.6667e-3, 1.6667e-3, True),
    # A Galactic-plane cutout: the reference on the plane, off the cutout's centre.
    "glcar": ("GLON-CAR", "GLAT-CAR", 30.0, 0.0, 121.0, 51.0, -2.2222e-3, 2.2222e-3, False),
}

PIXELS = [
    (0.0, 0.0), (240.0, 0.0), (0.0, 240.0), (240.0, 240.0),
    (120.0, 120.0), (120.0, 0.0), (0.0, 120.0), (37.25, 201.5), (-60.0, 300.0),
]
# Positions to place back on the grid, given as pixels astropy turns into sky
# first (rounded to 1e-9 deg, as a typed or catalogue position would be).
SKY_FROM = [(10.5, 230.25), (233.0, 7.75), (120.0, 120.0), (-30.0, 260.0)]


def header(grid):
    c1, c2, v1, v2, p1, p2, d1, d2, eq = grid
    h = fits.Header()
    h["NAXIS"] = 3
    h["NAXIS1"] = N
    h["NAXIS2"] = N
    h["NAXIS3"] = 20
    h["CTYPE1"], h["CTYPE2"], h["CTYPE3"] = c1, c2, "VRAD"
    h["CRVAL1"], h["CRVAL2"], h["CRVAL3"] = v1, v2, 1.0e5
    h["CRPIX1"], h["CRPIX2"], h["CRPIX3"] = p1, p2, 1.0
    h["CDELT1"], h["CDELT2"], h["CDELT3"] = d1, d2, 5.0e3
    h["CUNIT1"], h["CUNIT2"], h["CUNIT3"] = "deg", "deg", "m/s"
    if eq:
        h["RADESYS"] = "FK5"
        h["EQUINOX"] = 2000.0
    return h


def offset_px(lon_a, lat_a, lon_b, lat_b, step):
    dlon = (lon_a - lon_b + 180.0) % 360.0 - 180.0
    return math.hypot(dlon * math.cos(math.radians(lat_b)), lat_a - lat_b) / abs(step)


def main():
    for name, grid in GRIDS.items():
        w = WCS(header(grid)).celestial
        c1, c2, v1, v2, p1, p2, d1, d2, _ = grid
        print(f"// {name}: pixel -> sky")
        worst = 0.0
        for x, y in PIXELS:
            lon, lat = (float(v) for v in w.pixel_to_world_values(x, y))
            lin_lon = v1 + (x + 1.0 - p1) * d1
            lin_lat = v2 + (y + 1.0 - p2) * d2
            err = offset_px(lin_lon, lin_lat, lon, lat, d2)
            worst = max(worst, err) if 0 <= x < N and 0 <= y < N else worst
            print(f'    row("{name}", {x!r}, {y!r}, {lon!r}, {lat!r});  // linear off {err:.2f} px')
        print(f"// {name}: the linear model is off by up to {worst:.2f} px on the grid")
        print(f"// {name}: sky -> pixel")
        for x, y in SKY_FROM:
            lon, lat = (round(float(v), 9) for v in w.pixel_to_world_values(x, y))
            px, py = (float(v) for v in w.world_to_pixel_values(np.array(lon), np.array(lat)))
            print(f'    row("{name}", {lon!r}, {lat!r}, {px!r}, {py!r});')


if __name__ == "__main__":
    main()
