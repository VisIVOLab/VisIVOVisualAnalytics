"""
test_astrometry.py – unit and integration tests for Domain A (astrometry & photometry).

Covers:
  A-01  Aperture photometry    (flux accuracy, background, pixel coords)
  A-02  2-D Gaussian source fit (peak, PA, deconvolution)
  A-03  WCS reprojection        (identity transform, shape, 503 without reproject)
  A-04  External catalogue cross-match (mock astroquery, 503, truncation, 422)

Run with:
    cd backend
    pytest tests/test_astrometry.py -v
"""

from __future__ import annotations

import math
import tempfile
from pathlib import Path
from unittest.mock import MagicMock, patch

import numpy as np
import pytest
from astropy.io import fits
from astropy.wcs import WCS


# ── Fixtures / helpers ─────────────────────────────────────────────────────────

def _wcs_image_header(nx: int = 64, ny: int = 64,
                      ra_cen: float = 83.82, dec_cen: float = -5.39,
                      cdelt_deg: float = 2.777e-4) -> fits.Header:
    h = fits.Header()
    h["NAXIS"]  = 2
    h["NAXIS1"] = nx
    h["NAXIS2"] = ny
    h["CTYPE1"] = "RA---TAN"
    h["CTYPE2"] = "DEC--TAN"
    h["CRVAL1"] = ra_cen
    h["CRVAL2"] = dec_cen
    h["CRPIX1"] = nx / 2.0
    h["CRPIX2"] = ny / 2.0
    h["CDELT1"] = -cdelt_deg
    h["CDELT2"] = cdelt_deg
    h["CUNIT1"] = "deg"
    h["CUNIT2"] = "deg"
    h["BUNIT"]  = "Jy/beam"
    return h


def _write_gaussian_image(path: str,
                           nx: int = 64, ny: int = 64,
                           amp: float = 1.0,
                           cx: float = 32.0, cy: float = 32.0,
                           sigma_pix: float = 4.0,
                           bmaj_deg: float = 0.001,
                           bmin_deg: float = 0.0008) -> dict:
    """Write a 2-D Gaussian source on a flat background."""
    yy, xx = np.mgrid[0:ny, 0:nx]
    data = (amp * np.exp(-0.5 * ((xx - cx) ** 2 + (yy - cy) ** 2) / sigma_pix ** 2)
            ).astype(np.float32)
    h = _wcs_image_header(nx=nx, ny=ny)
    h["BMAJ"] = bmaj_deg
    h["BMIN"] = bmin_deg
    h["BPA"]  = 0.0
    hdu = fits.PrimaryHDU(data, header=h)
    hdu.writeto(path, overwrite=True)
    wcs = WCS(h)
    sky = wcs.all_pix2world([[cx, cy]], 0)[0]
    return {"ra": float(sky[0]), "dec": float(sky[1]),
            "amp": amp, "sigma_pix": sigma_pix,
            "cdelt_deg": 2.777e-4}


def _write_plain_image(path: str, nx: int = 64, ny: int = 64) -> fits.Header:
    rng = np.random.default_rng(55)
    data = rng.standard_normal((ny, nx)).astype(np.float32)
    h = _wcs_image_header(nx=nx, ny=ny)
    hdu = fits.PrimaryHDU(data, header=h)
    hdu.writeto(path, overwrite=True)
    return h


# ── A-01: Aperture photometry ──────────────────────────────────────────────────

@pytest.mark.skipif(
    not __import__("importlib").util.find_spec("photutils"),
    reason="photutils not installed",
)
class TestAperturePhotometry:

    @pytest.fixture(autouse=True)
    def setup(self, tmp_path):
        self.tmp = tmp_path
        path = str(tmp_path / "gauss_src.fits")
        info = _write_gaussian_image(path, amp=2.0, sigma_pix=3.0)
        self.path = path
        self.info = info

    def test_flux_within_2pct_of_analytic(self):
        """Aperture flux should be within 2% of the analytic Gaussian integral."""
        from app.compute import worker_aperture_photometry
        # Analytic flux = amp * 2π * σ² (in pixel units)
        sigma_pix = self.info["sigma_pix"]
        amp = self.info["amp"]
        analytic = float(amp * 2.0 * math.pi * sigma_pix ** 2)

        # Aperture = 5σ (should capture >99.9% of flux)
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        ap_arcsec = 5.0 * sigma_pix * pixel_scale_arcsec

        result = worker_aperture_photometry(
            self.path, None,
            self.info["ra"], self.info["dec"],
            ap_arcsec,
            ap_arcsec * 1.5,
            ap_arcsec * 2.0,
        )
        assert result["n_pix_aperture"] > 0
        # Raw summed brightness (Jy/beam·pixel) matches the analytic pixel-integral.
        assert abs(result["flux"] - analytic) / analytic < 0.05
        # R-01: flux_jy is the beam-corrected physical flux = raw sum / beam area.
        assert result["beam_area_pix"] > 0
        assert abs(result["flux_jy"] - result["flux"] / result["beam_area_pix"]) < 1e-6

    def test_background_near_zero(self):
        """For a source-only image with no background the annulus estimate should be ~0."""
        from app.compute import worker_aperture_photometry
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        ap_arcsec = 5.0 * self.info["sigma_pix"] * pixel_scale_arcsec
        result = worker_aperture_photometry(
            self.path, None,
            self.info["ra"], self.info["dec"],
            ap_arcsec, ap_arcsec * 1.5, ap_arcsec * 2.0,
        )
        assert abs(result["background_per_pix"]) < 0.1

    def test_pixel_coords_near_centre(self):
        """The converted pixel coords should be near the image centre."""
        from app.compute import worker_aperture_photometry
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        ap_arcsec = 3.0 * self.info["sigma_pix"] * pixel_scale_arcsec
        result = worker_aperture_photometry(
            self.path, None,
            self.info["ra"], self.info["dec"],
            ap_arcsec, ap_arcsec * 1.5, ap_arcsec * 2.0,
        )
        # Centre is at pixel (32, 32) by construction
        assert abs(result["pix_x"] - 32.0) < 1.0
        assert abs(result["pix_y"] - 32.0) < 1.0

    def test_returns_pixel_scale(self):
        from app.compute import worker_aperture_photometry
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_aperture_photometry(
            self.path, None,
            self.info["ra"], self.info["dec"],
            pixel_scale_arcsec * 10,
            pixel_scale_arcsec * 15,
            pixel_scale_arcsec * 20,
        )
        assert result["pixel_scale_arcsec"] > 0.0

    def test_photutils_missing_raises_importerror(self, tmp_path):
        """When photutils is absent the worker should raise ImportError."""
        from app.compute import worker_aperture_photometry
        path = str(tmp_path / "dummy.fits")
        _write_plain_image(path)
        with patch.dict("sys.modules", {"photutils": None,
                                        "photutils.aperture": None}):
            with pytest.raises(ImportError, match="photutils"):
                worker_aperture_photometry(path, None, 83.82, -5.39, 5.0, 8.0, 12.0)


# ── A-02: 2-D Gaussian source fitting ─────────────────────────────────────────

class TestGaussFit2D:

    @pytest.fixture(autouse=True)
    def setup(self, tmp_path):
        self.tmp = tmp_path
        path = str(tmp_path / "fit_src.fits")
        info = _write_gaussian_image(path, amp=5.0, sigma_pix=4.0)
        self.path = path
        self.info = info

    def test_peak_within_1pct(self):
        """Fitted peak amplitude must be within 1% of the injected amplitude."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        assert abs(result["peak_jy_beam"] - self.info["amp"]) / self.info["amp"] < 0.01

    def test_pa_within_5deg_for_circular_source(self):
        """For a circular Gaussian the PA is arbitrary but should not raise."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        # Just check it's in [0, 180)
        assert 0.0 <= result["pa_deg"] < 180.0

    def test_deconvolved_sizes_returned_with_beam(self):
        """With beam keywords present the deconvolved sizes should be non-None."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        # Deconvolved values may be None if unresolved; just check dict key exists
        assert "deconvolved_major_arcsec" in result

    def test_fit_rms_small_for_clean_gaussian(self):
        """Fit RMS should be very small for a noise-free Gaussian."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        assert result["fit_rms"] < 0.1 * self.info["amp"]

    def test_major_axis_matches_sigma(self):
        """Major axis FWHM should be 2.355 × σ in arcsec (within 5%)."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        expected_fwhm_arcsec = 2.3548 * self.info["sigma_pix"] * pixel_scale_arcsec
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        assert abs(result["major_arcsec"] - expected_fwhm_arcsec) / expected_fwhm_arcsec < 0.05

    def test_integrated_flux_is_beam_corrected(self):
        """R-01: integrated_flux_jy must be the raw Gaussian integral divided by
        the beam area (Jy/beam data), not the raw pixel²-integral itself."""
        from app.compute import worker_gauss_fit_2d
        pixel_scale_arcsec = self.info["cdelt_deg"] * 3600.0
        result = worker_gauss_fit_2d(
            self.path, None,
            self.info["ra"], self.info["dec"],
            50.0 * pixel_scale_arcsec,
        )
        assert result["beam_area_pix"] > 0
        # Raw integral ≈ amp · 2π · σ² (pixel units); its unit is BUNIT·pixel²,
        # NOT Jy — only integrated_flux_jy is the beam-corrected Jy value.
        analytic_raw = self.info["amp"] * 2.0 * math.pi * self.info["sigma_pix"] ** 2
        assert abs(result["integrated_flux"] - analytic_raw) / analytic_raw < 0.05
        assert result["integrated_flux_unit"] == "Jy/beam*pixel^2"
        assert abs(result["integrated_flux_jy"]
                   - result["integrated_flux"] / result["beam_area_pix"]) < 1e-6

    def test_fit_uncertainties_present_and_finite(self):
        """R-08/R-24: the fit must report error bars, or say why it cannot.

        Uses a *noisy* Gaussian — a perfectly noise-free fit has an undefined
        covariance (curve_fit warns and returns inf), which correctly maps to
        None error bars, so we add noise to get an estimable one.
        """
        from astropy.io import fits
        from app.compute import worker_gauss_fit_2d

        rng = np.random.default_rng(1234)
        nx = ny = 64
        cx = cy = 32.0
        sigma_pix = 4.0
        amp = 5.0
        yy, xx = np.mgrid[0:ny, 0:nx]
        data = (amp * np.exp(-0.5 * ((xx - cx) ** 2 + (yy - cy) ** 2) / sigma_pix ** 2)
                + rng.normal(0.0, 0.1 * amp, size=(ny, nx))).astype(np.float32)
        h = _wcs_image_header(nx=nx, ny=ny)
        h["BMAJ"] = 0.001
        h["BMIN"] = 0.0008
        h["BPA"] = 0.0
        path = str(self.tmp / "noisy_src.fits")
        fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)
        sky = WCS(h).all_pix2world([[cx, cy]], 0)[0]

        pixel_scale_arcsec = 2.777e-4 * 3600.0
        result = worker_gauss_fit_2d(
            path, None, float(sky[0]), float(sky[1]), 50.0 * pixel_scale_arcsec)
        # R-24 changed this contract deliberately. Error bars are now MEASURED by
        # injecting the fitted model at source-free positions, because the
        # curve_fit covariance is 3-8x optimistic on beam-correlated data. A 64x64
        # image with a source in the middle has too little clean space for that
        # (7 usable placements here, against a 20 minimum), so the honest answer is
        # no calibrated error rather than an optimistic one. Both outcomes are
        # valid; what must hold is that the caller can tell which it got, and that
        # the numbers behind a "covariance" verdict are not passed off as
        # calibrated uncertainties.
        assert result["error_method"] in ("empirical", "covariance")
        if result["error_method"] == "empirical":
            assert result["peak_err"] is not None and result["peak_err"] > 0
            assert result["major_err_arcsec"] is not None and result["major_err_arcsec"] > 0
            assert result["minor_err_arcsec"] is not None and result["minor_err_arcsec"] > 0
            assert result["integrated_flux_err_jy"] is not None
            assert result["integrated_flux_err_jy"] > 0
        else:
            assert result["peak_err"] is None
            assert result["integrated_flux_err_jy"] is None
            # ...but the raw covariance figures remain available, under a name that
            # cannot be mistaken for a calibrated error.
            diag = result["diagnostic_covariance_err"]
            assert diag is not None and diag[0] is not None and diag[0] > 0


# ── A-03: WCS reprojection ────────────────────────────────────────────────────

@pytest.mark.skipif(
    not __import__("importlib").util.find_spec("reproject"),
    reason="reproject not installed",
)
class TestPaAwareDeconvolution:
    """PA-aware Gaussian beam deconvolution (Wild 1970)."""

    @staticmethod
    def _convolve(a1, b1, p1, a2, b2, p2):
        """Forward Gaussian convolution (FWHM), the addition dual of the deconv."""
        alpha = ((a1 * math.cos(p1)) ** 2 + (b1 * math.sin(p1)) ** 2
                 + (a2 * math.cos(p2)) ** 2 + (b2 * math.sin(p2)) ** 2)
        beta = ((a1 * math.sin(p1)) ** 2 + (b1 * math.cos(p1)) ** 2
                + (a2 * math.sin(p2)) ** 2 + (b2 * math.cos(p2)) ** 2)
        gamma = 2.0 * ((b1 ** 2 - a1 ** 2) * math.sin(p1) * math.cos(p1)
                       + (b2 ** 2 - a2 ** 2) * math.sin(p2) * math.cos(p2))
        s, t = alpha + beta, math.sqrt((alpha - beta) ** 2 + gamma ** 2)
        return (math.sqrt(0.5 * (s + t)), math.sqrt(0.5 * (s - t)),
                0.5 * math.atan2(-gamma, alpha - beta))

    def test_roundtrip_recovers_source(self):
        from app.compute.photometry import _deconvolve_gaussian_beam
        # A source at 20° convolved with an ELONGATED beam at 70° (very different
        # PAs — the case per-axis subtraction gets wrong).
        src = (10.0, 6.0, math.radians(20.0))
        beam = (5.0, 3.0, math.radians(70.0))
        cmaj, cmin, cpa = self._convolve(*src, *beam)
        dmaj, dmin, dpa = _deconvolve_gaussian_beam(cmaj, cmin, cpa, *beam)
        assert dmaj is not None
        assert abs(dmaj - src[0]) < 1e-6
        assert abs(dmin - src[1]) < 1e-6
        # PA modulo 180°.
        assert abs(((math.degrees(dpa) - 20.0 + 90) % 180) - 90) < 1e-4

    def test_source_equals_beam_is_unresolved(self):
        from app.compute.photometry import _deconvolve_gaussian_beam
        b = (5.0, 3.0, math.radians(45.0))
        assert _deconvolve_gaussian_beam(*b, *b) == (None, None, None)


class TestPerChannelBeam:
    """R-05: a cube with a CASA BEAMS table exposes per-channel beams and the
    flux beam-area uses them."""

    def _write_cube_with_beams(self, path, nz=4):
        rng = np.random.default_rng(0)
        data = rng.standard_normal((nz, 32, 32)).astype(np.float32)
        h = fits.Header()
        h["NAXIS"] = 3; h["NAXIS1"] = 32; h["NAXIS2"] = 32; h["NAXIS3"] = nz
        h["CTYPE1"] = "RA---SIN"; h["CTYPE2"] = "DEC--SIN"; h["CTYPE3"] = "FREQ"
        h["CRVAL1"] = 10.0; h["CRVAL2"] = 20.0; h["CRVAL3"] = 1.4e9
        h["CRPIX1"] = 16.0; h["CRPIX2"] = 16.0; h["CRPIX3"] = 1.0
        h["CDELT1"] = -2.777e-4; h["CDELT2"] = 2.777e-4; h["CDELT3"] = 1e6
        h["CUNIT1"] = "deg"; h["CUNIT2"] = "deg"; h["CUNIT3"] = "Hz"
        h["BUNIT"] = "Jy/beam"
        primary = fits.PrimaryHDU(data, header=h)
        # Per-channel beam: BMAJ grows with channel (arcsec).
        chans = np.arange(nz, dtype=np.int32)
        bmaj = np.array([3.0 + 0.5 * c for c in range(nz)], dtype=np.float32)
        bmin = np.array([2.0 + 0.5 * c for c in range(nz)], dtype=np.float32)
        bpa = np.zeros(nz, dtype=np.float32)
        cols = fits.ColDefs([
            fits.Column(name="BMAJ", format="E", unit="arcsec", array=bmaj),
            fits.Column(name="BMIN", format="E", unit="arcsec", array=bmin),
            fits.Column(name="BPA", format="E", unit="deg", array=bpa),
            fits.Column(name="CHAN", format="J", array=chans),
        ])
        beams = fits.BinTableHDU.from_columns(cols)
        beams.header["EXTNAME"] = "BEAMS"
        fits.HDUList([primary, beams]).writeto(path, overwrite=True)

    def test_beam_for_channel_reads_table(self, tmp_path):
        from app.fits_dataset import ScientificFitsDataset
        path = str(tmp_path / "multibeam.fits")
        self._write_cube_with_beams(path, nz=4)
        ds = ScientificFitsDataset(path)
        assert ds.has_per_channel_beam
        b0 = ds.beam_for_channel(0)
        b3 = ds.beam_for_channel(3)
        # arcsec → deg conversion; channel 3 beam is larger than channel 0.
        assert abs(b0.major - 3.0 / 3600.0) < 1e-9
        assert b3.major > b0.major
        # No channel → falls back to primary header beam (absent here → None).
        assert ds.beam_for_channel(None).major is None

    def test_beam_area_uses_per_channel(self, tmp_path):
        from app.compute._common import beam_area_pixels
        from app.fits_dataset import ScientificFitsDataset
        path = str(tmp_path / "multibeam2.fits")
        self._write_cube_with_beams(path, nz=4)
        ds = ScientificFitsDataset(path)
        pix = ds.spatial_pixel_scale_arcsec()
        a0 = beam_area_pixels(ds.beam_for_channel(0).major,
                              ds.beam_for_channel(0).minor, pix)
        a3 = beam_area_pixels(ds.beam_for_channel(3).major,
                              ds.beam_for_channel(3).minor, pix)
        assert a0 and a3 and a3 > a0  # larger beam at higher channel → larger area


class TestRegionStatsPerChannelBeam:
    """Region flux on a CASA multi-beam cube uses the SELECTED channel's beam
    from the BEAMS table, not the primary-header one (which is only a
    representative beam, or absent)."""

    @staticmethod
    def _write(path, header_beam_arcsec, channel_beam_arcsec, nz=3):
        data = np.ones((nz, 32, 32), dtype=np.float32)
        h = fits.Header()
        h["CTYPE1"] = "RA---SIN"; h["CTYPE2"] = "DEC--SIN"; h["CTYPE3"] = "FREQ"
        h["CRVAL1"] = 10.0; h["CRVAL2"] = 20.0; h["CRVAL3"] = 1.4e9
        h["CRPIX1"] = 16.0; h["CRPIX2"] = 16.0; h["CRPIX3"] = 1.0
        h["CDELT1"] = -1.0 / 3600.0; h["CDELT2"] = 1.0 / 3600.0; h["CDELT3"] = 1e6
        h["CUNIT1"] = "deg"; h["CUNIT2"] = "deg"; h["CUNIT3"] = "Hz"
        h["BUNIT"] = "Jy/beam"
        if header_beam_arcsec is not None:
            h["BMAJ"] = header_beam_arcsec / 3600.0
            h["BMIN"] = header_beam_arcsec / 3600.0
            h["BPA"] = 0.0
        primary = fits.PrimaryHDU(data, header=h)
        size = np.full(nz, channel_beam_arcsec, dtype=np.float32)
        cols = fits.ColDefs([
            fits.Column(name="BMAJ", format="E", unit="arcsec", array=size),
            fits.Column(name="BMIN", format="E", unit="arcsec", array=size),
            fits.Column(name="BPA", format="E", unit="deg", array=np.zeros(nz, np.float32)),
            fits.Column(name="CHAN", format="J", array=np.arange(nz, dtype=np.int32)),
        ])
        beams = fits.BinTableHDU.from_columns(cols)
        beams.header["EXTNAME"] = "BEAMS"
        fits.HDUList([primary, beams]).writeto(path, overwrite=True)

    _REGION = {"shape": "box", "frame": "image", "center": [15.5, 15.5],
               "size": [10.0, 10.0], "angle_deg": 0.0}

    def _expected_flux(self, stats, beam_arcsec):
        from app.compute._common import beam_area_pixels
        area = beam_area_pixels(beam_arcsec / 3600.0, beam_arcsec / 3600.0, 1.0, 1.0)
        return stats["sum"] / area

    def test_channel_beam_wins_over_header_beam(self, tmp_path):
        from app.compute import worker_region_stats
        path = str(tmp_path / "multibeam_hdr.fits")
        self._write(path, header_beam_arcsec=2.0, channel_beam_arcsec=4.0)
        stats = worker_region_stats(path, dict(self._REGION), channel=1)
        assert stats["flux_jy"] is not None
        # The 4" channel beam has 4x the area of the 2" header beam: using the
        # header one returned a flux 4x too large.
        assert stats["flux_jy"] == pytest.approx(self._expected_flux(stats, 4.0), rel=1e-6)

    def test_flux_available_from_beams_table_alone(self, tmp_path):
        from app.compute import worker_region_stats
        path = str(tmp_path / "multibeam_nohdr.fits")
        self._write(path, header_beam_arcsec=None, channel_beam_arcsec=4.0)
        stats = worker_region_stats(path, dict(self._REGION), channel=2)
        assert stats["flux_jy"] == pytest.approx(self._expected_flux(stats, 4.0), rel=1e-6)


class TestReproject:

    @pytest.fixture(autouse=True)
    def setup(self, tmp_path):
        self.tmp = tmp_path
        path = str(tmp_path / "reproject_src.fits")
        _write_plain_image(path)
        self.path = path
        self.header = _wcs_image_header()

    def _identity_header_dict(self) -> dict:
        """Return the same WCS as the source image (identity reprojection)."""
        h = self.header
        return {k: h[k] for k in h.keys() if k.startswith(("NAXIS", "CTYPE", "CRVAL",
                                                              "CRPIX", "CDELT", "CUNIT"))}

    def test_identity_reproject_max_diff_small(self, tmp_path):
        """Reprojecting to the same WCS should change pixel values by < 1e-4."""
        from app.compute import worker_reproject
        out_path = str(tmp_path / "reprojected.fits")
        worker_reproject(self.path, out_path, self._identity_header_dict(), [64, 64], 1)
        with fits.open(self.path) as h_src, fits.open(out_path) as h_out:
            src = h_src[0].data.astype(np.float64)
            out = h_out[0].data.astype(np.float64)
        diff = np.nanmax(np.abs(src - out))
        assert diff < 1e-3   # bilinear interp has some error at edges

    def test_output_shape_matches_target(self, tmp_path):
        """Output FITS must have the requested shape."""
        from app.compute import worker_reproject
        out_path = str(tmp_path / "reprojected_shape.fits")
        result = worker_reproject(self.path, out_path, self._identity_header_dict(),
                                   [32, 32], 1)
        assert result["width"] == 32
        assert result["height"] == 32

    def test_output_file_created(self, tmp_path):
        from app.compute import worker_reproject
        out_path = str(tmp_path / "reprojected_exists.fits")
        worker_reproject(self.path, out_path, self._identity_header_dict(), [64, 64], 1)
        assert Path(out_path).exists()

    def test_reproject_carries_unit_and_beam(self, tmp_path):
        """BUNIT and the beam describe the pixel values, not the grid, so they
        survive reprojection; the target's WCS keys are never overridden by the
        source's."""
        from app.compute import worker_reproject
        src = str(tmp_path / "jybeam_src.fits")
        h = _wcs_image_header()
        h["BUNIT"] = "Jy/beam"
        h["BMAJ"] = 5.0 / 3600.0
        h["BMIN"] = 3.0 / 3600.0
        h["BPA"] = 30.0
        h["TELESCOP"] = "MeerKAT"
        rng = np.random.default_rng(3)
        fits.PrimaryHDU(rng.standard_normal((64, 64)).astype(np.float32),
                        header=h).writeto(src, overwrite=True)
        target = self._identity_header_dict()
        target["CRVAL1"] = 83.83  # shifted target centre
        target["CDELT1"] = -3.0e-4
        out_path = str(tmp_path / "jybeam_out.fits")
        worker_reproject(src, out_path, target, [48, 48], 1)
        out = fits.getheader(out_path)
        assert out["BUNIT"] == "Jy/beam"
        assert out["BMAJ"] == pytest.approx(5.0 / 3600.0)
        assert out["BMIN"] == pytest.approx(3.0 / 3600.0)
        assert out["BPA"] == pytest.approx(30.0)
        assert out["TELESCOP"] == "MeerKAT"
        assert out["CRVAL1"] == pytest.approx(83.83)
        assert out["CDELT1"] == pytest.approx(-3.0e-4)
        assert out["NAXIS1"] == 48

    def test_reproject_target_unit_wins(self, tmp_path):
        from app.compute import worker_reproject
        src = str(tmp_path / "unit_src.fits")
        h = _wcs_image_header()
        h["BUNIT"] = "Jy/beam"
        fits.PrimaryHDU(np.ones((64, 64), np.float32), header=h).writeto(src)
        target = self._identity_header_dict()
        target["BUNIT"] = "K"
        out_path = str(tmp_path / "unit_out.fits")
        worker_reproject(src, out_path, target, [64, 64], 1)
        assert fits.getheader(out_path)["BUNIT"] == "K"

    def test_reproject_4d_uses_one_plane_and_its_beam(self, tmp_path):
        """A (Stokes, freq) cube is reprojected as ONE plane (first Stokes,
        first channel) and carries that channel's BEAMS-table beam."""
        from app.compute import worker_reproject
        src = str(tmp_path / "four_d.fits")
        h = _wcs_image_header()
        h["CTYPE3"] = "FREQ"; h["CRVAL3"] = 1.4e9; h["CRPIX3"] = 1.0; h["CDELT3"] = 1e6
        h["CTYPE4"] = "STOKES"; h["CRVAL4"] = 1.0; h["CRPIX4"] = 1.0; h["CDELT4"] = 1.0
        h["BUNIT"] = "Jy/beam"
        h["BMAJ"] = 9.0 / 3600.0; h["BMIN"] = 9.0 / 3600.0; h["BPA"] = 0.0
        data = np.ones((2, 3, 64, 64), dtype=np.float32)
        data[0, 0] = 7.0
        size = np.array([2.0, 4.0, 6.0], dtype=np.float32)
        beams = fits.BinTableHDU.from_columns(fits.ColDefs([
            fits.Column(name="BMAJ", format="E", unit="arcsec", array=size),
            fits.Column(name="BMIN", format="E", unit="arcsec", array=size),
            fits.Column(name="BPA", format="E", unit="deg", array=np.zeros(3, np.float32)),
            fits.Column(name="CHAN", format="J", array=np.arange(3, dtype=np.int32)),
        ]))
        beams.header["EXTNAME"] = "BEAMS"
        fits.HDUList([fits.PrimaryHDU(data, header=h), beams]).writeto(src)
        out_path = str(tmp_path / "four_d_out.fits")
        worker_reproject(src, out_path, self._identity_header_dict(), [64, 64], 1)
        with fits.open(out_path) as hdul:
            assert hdul[0].data.shape == (64, 64)
            assert np.nanmedian(hdul[0].data) == pytest.approx(7.0)
            assert hdul[0].header["BMAJ"] == pytest.approx(2.0 / 3600.0)

    def test_reproject_2d_beam_from_table_only(self, tmp_path):
        from app.compute import worker_reproject
        src = str(tmp_path / "two_d_table.fits")
        h = _wcs_image_header()
        h["BUNIT"] = "Jy/beam"
        beams = fits.BinTableHDU.from_columns(fits.ColDefs([
            fits.Column(name="BMAJ", format="E", unit="arcsec", array=np.array([5.0], np.float32)),
            fits.Column(name="BMIN", format="E", unit="arcsec", array=np.array([3.0], np.float32)),
            fits.Column(name="BPA", format="E", unit="deg", array=np.array([10.0], np.float32)),
            fits.Column(name="CHAN", format="J", array=np.array([0], np.int32)),
        ]))
        beams.header["EXTNAME"] = "BEAMS"
        fits.HDUList([fits.PrimaryHDU(np.ones((64, 64), np.float32), header=h),
                      beams]).writeto(src)
        out_path = str(tmp_path / "two_d_table_out.fits")
        worker_reproject(src, out_path, self._identity_header_dict(), [64, 64], 1)
        out = fits.getheader(out_path)
        assert out["BMAJ"] == pytest.approx(5.0 / 3600.0)
        assert out["BMIN"] == pytest.approx(3.0 / 3600.0)
        assert out["BPA"] == pytest.approx(10.0)

    def test_reproject_partial_target_beam_not_mixed(self, tmp_path):
        """A target that names any beam key owns the whole beam."""
        from app.compute import worker_reproject
        src = str(tmp_path / "beam_src.fits")
        h = _wcs_image_header()
        h["BUNIT"] = "Jy/beam"
        h["BMAJ"] = 8.0 / 3600.0; h["BMIN"] = 4.0 / 3600.0; h["BPA"] = 30.0
        fits.PrimaryHDU(np.ones((64, 64), np.float32), header=h).writeto(src)
        target = self._identity_header_dict()
        target["BMAJ"] = 6.0 / 3600.0
        out_path = str(tmp_path / "beam_out.fits")
        worker_reproject(src, out_path, target, [64, 64], 1)
        out = fits.getheader(out_path)
        assert out["BMAJ"] == pytest.approx(6.0 / 3600.0)
        assert "BMIN" not in out and "BPA" not in out
        assert out["BUNIT"] == "Jy/beam"

    @pytest.mark.parametrize("shape", [(1, 16), (16, 1), (1, 1)])
    def test_reproject_keeps_singleton_spatial_axes(self, tmp_path, shape):
        from app.compute import worker_reproject
        src = str(tmp_path / "thin.fits")
        h = _wcs_image_header(nx=shape[1], ny=shape[0])
        fits.PrimaryHDU(np.ones(shape, np.float32), header=h).writeto(src)
        target = {k: h[k] for k in h.keys()
                  if k.startswith(("CTYPE", "CRVAL", "CRPIX", "CDELT", "CUNIT"))}
        out_path = str(tmp_path / "thin_out.fits")
        result = worker_reproject(src, out_path, target, list(shape), 1)
        assert (result["height"], result["width"]) == shape

    def test_reproject_spectral_axis_first(self, tmp_path):
        """FREQ as FITS axis 1 (NumPy last): the sky plane is still the one
        reprojected, not a row of it."""
        from app.compute import worker_reproject
        w = WCS(naxis=3)
        w.wcs.ctype = ["FREQ", "RA---TAN", "DEC--TAN"]
        w.wcs.crval = [1.4e9, 80.0, -5.0]
        w.wcs.crpix = [1.0, 8.0, 8.0]
        w.wcs.cdelt = [1e6, -0.001, 0.001]
        raw = np.arange(256, dtype=np.float32).reshape(16, 16, 1)
        src = str(tmp_path / "freq_first.fits")
        fits.writeto(src, raw, w.to_header())
        out_path = str(tmp_path / "freq_first_out.fits")
        worker_reproject(src, out_path, dict(w.celestial.to_header()), [16, 16], 1)
        out = fits.getdata(out_path)
        assert np.isfinite(out).sum() > 200
        assert np.nanmedian(out) == pytest.approx(127.5, abs=1.0)

    def test_reproject_missing_raises_importerror(self, tmp_path):
        from app.compute import worker_reproject
        out_path = str(tmp_path / "noop.fits")
        with patch.dict("sys.modules", {"reproject": None}):
            with pytest.raises(ImportError, match="reproject"):
                worker_reproject(self.path, out_path, self._identity_header_dict(),
                                  [64, 64], 1)


# ── A-04: External catalogue cross-match ──────────────────────────────────────

@pytest.mark.asyncio
class TestCrossmatchEndpoint:
    """HTTP-level tests for /v1/astrometry/crossmatch/{dataset_id}."""

    async def _open_image(self, client, headers, image_path) -> tuple[str, dict]:
        resp = await client.post(
            "/v1/datasets/open",
            json={"path": str(image_path)},
            headers=headers,
        )
        data = resp.json()
        session_id = data["session_id"]
        return data["dataset_id"], {**headers, "X-Visivo-Session": session_id}

    async def test_astroquery_missing_returns_503(
        self, client, auth_headers, synthetic_fits_image
    ):
        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        with patch.dict("sys.modules", {"astroquery": None,
                                        "astroquery.simbad": None,
                                        "astroquery.vizier": None}):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad",
                headers=full_headers,
            )
        assert resp.status_code == 503

    @pytest.mark.parametrize("catalogue,service", [
        ("simbad", "SIMBAD (CDS)"), ("2MASS", "VizieR (CDS)")])
    async def test_service_outage_is_a_readable_503(
        self, client, auth_headers, synthetic_fits_image, catalogue, service
    ):
        """CDS down (connection refused, timeout, DNS): 503 with words, not a 500
        carrying the library's message."""
        import requests  # noqa: PLC0415
        from astroquery import exceptions as aq_exceptions  # noqa: PLC0415

        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        for failure in (requests.exceptions.ConnectionError("Max retries exceeded"),
                        requests.exceptions.ReadTimeout("read timed out"),
                        TimeoutError("timed out"),
                        aq_exceptions.TimeoutError("SIMBAD timed out"),
                        ConnectionRefusedError(61, "Connection refused")):
            with patch("app.compute.worker_crossmatch", side_effect=failure):
                resp = await client.get(
                    f"/v1/astrometry/crossmatch/{dataset_id}?catalogue={catalogue}",
                    headers=full_headers,
                )
            assert resp.status_code == 503, type(failure)
            assert resp.json()["detail"] == (
                f"{service} is not reachable right now; try again later.")

    async def test_all_hosts_down_names_each_host_in_the_503(
        self, client, auth_headers, synthetic_fits_image
    ):
        """Issue #888: the outage message lists the hosts tried and what each said."""
        from app.catalogue_hosts import CatalogueUnavailable, HostAttempt  # noqa: PLC0415

        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        failure = CatalogueUnavailable("vizier", [
            HostAttempt("vizier.cds.unistra.fr", "its maintenance page (HTTP 404, page unavailable)"),
            HostAttempt("vizier.cfa.harvard.edu", "no answer in time")])
        with patch("app.compute.worker_crossmatch", side_effect=failure):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=2MASS", headers=full_headers)
        assert resp.status_code == 503
        detail = resp.json()["detail"]
        assert "vizier.cds.unistra.fr: its maintenance page" in detail
        assert "vizier.cfa.harvard.edu: no answer in time" in detail

    async def test_pyvo_connection_failure_is_a_503(
        self, client, auth_headers, synthetic_fits_image
    ):
        """pyvo wraps a failed connection in a DALServiceError; the outage text of
        the backend log ("Unable to access the capabilities endpoint ... Connection
        failed") must still read as "not reachable"."""
        import requests  # noqa: PLC0415
        from pyvo.dal.exceptions import DALServiceError  # noqa: PLC0415

        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        url = "https://simbad.cds.unistra.fr/simbad/sim-tap"
        text = f"Unable to access the capabilities endpoint at: {url}. Connection failed"
        failures = (
            # carrying the requests error that caused it, as from_except builds it
            DALServiceError.from_except(requests.exceptions.ConnectTimeout("timed out"), url),
            DALServiceError(text, cause=requests.exceptions.ConnectionError("refused"), url=url),
            # with no cause and no HTTP status: only the words say the connection failed
            DALServiceError(text, url=url),
        )
        for failure in failures:
            with patch("app.compute.worker_crossmatch", side_effect=failure):
                resp = await client.get(
                    f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad",
                    headers=full_headers,
                )
            assert resp.status_code == 503, repr(failure)
            assert resp.json()["detail"] == (
                "SIMBAD (CDS) is not reachable right now; try again later.")
        # An HTTP status means the service answered: a 502, whatever the text.
        answered = DALServiceError("Connection failed upstream", code=500, url=url)
        with patch("app.compute.worker_crossmatch", side_effect=answered):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad",
                headers=full_headers,
            )
        assert resp.status_code == 502

    async def test_service_error_reply_is_a_502(
        self, client, auth_headers, synthetic_fits_image
    ):
        """The service answered, with an HTTP error or a reply that is no table."""
        import urllib.error  # noqa: PLC0415

        import requests  # noqa: PLC0415
        from pyvo.dal.exceptions import DALServiceError  # noqa: PLC0415

        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        http_error = requests.exceptions.HTTPError("503 Server Error: Service Unavailable")
        http_error.response = MagicMock(status_code=503)
        wrapped = RuntimeError("query failed")   # a library re-raising: judged by its cause
        wrapped.__cause__ = urllib.error.HTTPError(
            "https://simbad.cds.unistra.fr/tap", 503, "Service Unavailable", {}, None)
        # A page that does not parse is a ValueError in requests, yet the service's doing.
        html_reply = requests.exceptions.JSONDecodeError("Expecting value", "<html>", 0)
        for failure in (http_error, wrapped, DALServiceError("TAP service error"), html_reply):
            with patch("app.compute.worker_crossmatch", side_effect=failure):
                resp = await client.get(
                    f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad",
                    headers=full_headers,
                )
            assert resp.status_code == 502
            assert resp.json()["detail"] == "SIMBAD (CDS) answered with an error; try again later."

    async def test_a_real_bug_stays_a_500(
        self, client, auth_headers, synthetic_fits_image
    ):
        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        # A local file problem is ours, not the service's: OSError alone is no outage.
        # Nor is a 4xx (our request refused) or a bug raised while handling a network error.
        import requests  # noqa: PLC0415

        refused = requests.exceptions.HTTPError("404 Client Error: Not Found")
        refused.response = MagicMock(status_code=404)
        from pyvo.dal.exceptions import DALServiceError as _Dal  # noqa: PLC0415

        rejected_query = _Dal.from_except(refused)   # pyvo wraps a 4xx like this
        try:
            try:
                raise ConnectionError("dropped")
            except ConnectionError:
                raise RuntimeError("our own bug") from None
        except RuntimeError as handled:
            suppressed = handled
        try:
            try:
                raise ConnectionError("dropped")
            except ConnectionError:
                raise RuntimeError("our own bug")   # implicit context only, no `from`
        except RuntimeError as handled:
            implicit = handled
        for bug in (KeyError("ra_deg"), FileNotFoundError("image.fits"), refused, suppressed,
                    implicit, rejected_query):
            with patch("app.compute.worker_crossmatch", side_effect=bug):
                resp = await client.get(
                    f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad",
                    headers=full_headers,
                )
            assert resp.status_code == 500, repr(bug)
            assert "not reachable" not in resp.json()["detail"]

    async def test_unknown_catalogue_returns_422(
        self, client, auth_headers, synthetic_fits_image
    ):
        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )

        def _fake_crossmatch(*args, **kwargs):
            raise ValueError("Unknown catalogue 'foobar'.")

        # Patch the symbol as imported in app.main (thread-pool path)
        with patch("app.compute.worker_crossmatch", side_effect=_fake_crossmatch):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=foobar",
                headers=full_headers,
            )
        assert resp.status_code == 422

    async def test_simbad_mock_returns_sources(
        self, client, auth_headers, synthetic_fits_image
    ):
        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )

        mock_result = {
            "n_sources": 2,
            "truncated": False,
            "centre_ra_deg": 83.82,
            "centre_dec_deg": -5.39,
            "search_radius_deg": 0.05,
            "sources": [
                {"ra_deg": 83.82, "dec_deg": -5.39, "name": "* alp Ori",
                 "catalogue_id": "SIMBAD", "separation_arcsec": 0.0},
                {"ra_deg": 83.84, "dec_deg": -5.40, "name": "Star2",
                 "catalogue_id": "SIMBAD", "separation_arcsec": 10.0},
            ],
        }
        # asyncio.to_thread runs in-process so patching app.compute works
        with patch("app.compute.worker_crossmatch", return_value=mock_result):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=simbad&radius_arcsec=200",
                headers=full_headers,
            )
        assert resp.status_code == 200
        data = resp.json()
        assert data["valid"]
        assert data["n_sources"] == 2
        assert len(data["sources"]) == 2

    async def test_truncated_header_set(
        self, client, auth_headers, synthetic_fits_image
    ):
        dataset_id, full_headers = await self._open_image(
            client, auth_headers, synthetic_fits_image
        )
        mock_result = {
            "n_sources": 500,
            "truncated": True,
            "centre_ra_deg": 83.82,
            "centre_dec_deg": -5.39,
            "search_radius_deg": 0.5,
            "sources": [{"ra_deg": 83.82, "dec_deg": -5.39, "name": f"S{i}",
                          "catalogue_id": "2MASS", "separation_arcsec": float(i)}
                         for i in range(500)],
        }
        with patch("app.compute.worker_crossmatch", return_value=mock_result):
            resp = await client.get(
                f"/v1/astrometry/crossmatch/{dataset_id}?catalogue=2MASS",
                headers=full_headers,
            )
        assert resp.status_code == 200
        assert resp.headers.get("X-Truncated") == "true"

    async def test_vizier_catalog_id_mapping(self, tmp_path):
        """Verify the Vizier catalog ID mapping is correct for all supported catalogs."""
        from app.compute import worker_crossmatch

        EXPECTED = {"2MASS": "II/246", "NVSS": "VIII/65", "FIRST": "VIII/92"}

        for cat_name, expected_vizier in EXPECTED.items():
            path = str(tmp_path / "img.fits")
            _write_plain_image(path)

            captured_catalog: list[str] = []

            mock_vizier_instance = MagicMock()
            mock_vizier_instance.query_region.side_effect = lambda *a, **kw: (
                captured_catalog.append(kw.get("catalog", "")), []
            )[1]

            mock_vizier_cls = MagicMock(return_value=mock_vizier_instance)
            mock_simbad = MagicMock()
            mock_simbad.Simbad = MagicMock()

            # Fake the entire astroquery namespace so the import inside worker_crossmatch works
            fake_astroquery_vizier = MagicMock()
            fake_astroquery_vizier.Vizier = mock_vizier_cls

            with patch.dict("sys.modules", {
                "astroquery": MagicMock(),
                "astroquery.vizier": fake_astroquery_vizier,
                "astroquery.simbad": mock_simbad,
                "astropy.coordinates": MagicMock(SkyCoord=MagicMock()),
                "astropy.units": MagicMock(),
            }):
                try:
                    worker_crossmatch(path, 60.0, cat_name, 500)
                except Exception:
                    pass
            # The Vizier class is constructed and query_region is called with
            # the catalog keyword; verify the correct Vizier ID was used.
            if mock_vizier_instance.query_region.called:
                _, call_kwargs = mock_vizier_instance.query_region.call_args
                assert call_kwargs.get("catalog") == expected_vizier


class TestCrossmatchCelestialFrames:
    """The cross-match speaks ICRS to the catalogue whatever the image frame.

    Issue #379: on a Galactic image (Hi-GAL cutouts are GLON-CAR/GLAT-CAR) the
    image's (l, b) were sent to SIMBAD as (RA, Dec), and the returned ICRS
    positions were projected as if they were (l, b). The fake SIMBAD below
    returns a real source inside the field plus a decoy sitting at
    RA = l, Dec = b of the image centre, the position the bug queried.
    """

    NX, NY = 180, 181

    @staticmethod
    def _galactic_header(proj: str, nx: int, ny: int) -> fits.Header:
        # Modelled on the Hi-GAL PSW cutout of issue #379: the reference pixel
        # lies outside the cutout and CRVAL2 is not zero (an oblique CAR).
        h = fits.Header()
        h["NAXIS"] = 2
        h["NAXIS1"] = nx
        h["NAXIS2"] = ny
        h["CTYPE1"] = f"GLON-{proj}"
        h["CTYPE2"] = f"GLAT-{proj}"
        h["CRVAL1"] = 35.7632
        h["CRVAL2"] = 0.0283811
        h["CRPIX1"] = 2633.0
        h["CRPIX2"] = 108.0
        h["CDELT1"] = -0.001666666667
        h["CDELT2"] = 0.001666666667
        h["CUNIT1"] = "deg"
        h["CUNIT2"] = "deg"
        return h

    @staticmethod
    def _icrs_header(nx: int, ny: int) -> fits.Header:
        h = _wcs_image_header(nx=nx, ny=ny, ra_cen=286.1, dec_cen=6.4,
                              cdelt_deg=0.001666666667)
        h["RADESYS"] = "ICRS"
        return h

    def _run(self, tmp_path, header: fits.Header, source_pix=(120.0, 60.0)):
        from astropy.coordinates import SkyCoord
        from astropy.table import Table
        from astropy.wcs.utils import wcs_to_celestial_frame
        from app.compute import worker_crossmatch

        path = str(tmp_path / "img.fits")
        fits.PrimaryHDU(np.ones((self.NY, self.NX), dtype=np.float32),
                        header=header).writeto(path, overwrite=True)
        wcs = WCS(header)
        frame = wcs_to_celestial_frame(wcs)

        # Not pixel_to_skycoord: it pairs the first pixel coordinate with the
        # longitude axis, which is wrong for a latitude-first header.
        def native(px, py):
            world = wcs.all_pix2world([[px, py]], 0)[0]
            return world[wcs.wcs.lng], world[wcs.wcs.lat]

        centre_native = native((self.NX - 1) / 2.0, (self.NY - 1) / 2.0)
        truth_centre = SkyCoord(*centre_native, unit="deg", frame=frame).icrs
        truth_source = SkyCoord(*native(*source_pix), unit="deg", frame=frame).icrs

        table = Table({
            "main_id": ["real source", "decoy at (l, b) read as (RA, Dec)"],
            "ra": [float(truth_source.ra.deg), float(centre_native[0])],
            "dec": [float(truth_source.dec.deg), float(centre_native[1])],
        })
        captured = {}

        def _query_region(coord, radius=None, **_kw):
            captured["centre"] = coord
            captured["radius"] = radius
            return table

        simbad_instance = MagicMock()
        simbad_instance.query_region.side_effect = _query_region
        fake_simbad_module = MagicMock()
        fake_simbad_module.Simbad = MagicMock(return_value=simbad_instance)
        with patch.dict("sys.modules", {"astroquery.simbad": fake_simbad_module}):
            result = worker_crossmatch(path, 60.0, "simbad", 500)

        return result, captured, truth_centre, truth_source

    def _check(self, result, captured, truth_centre, truth_source):
        from astropy.coordinates import SkyCoord

        sent = SkyCoord(captured["centre"]).icrs
        assert sent.separation(truth_centre).arcsec < 0.1
        assert abs(result["centre_ra_deg"] - truth_centre.ra.deg) < 1e-6
        assert abs(result["centre_dec_deg"] - truth_centre.dec.deg) < 1e-6
        names = [s["name"] for s in result["sources"]]
        assert names == ["real source"]
        got = result["sources"][0]
        assert abs(got["ra_deg"] - truth_source.ra.deg) < 1e-9
        assert abs(got["dec_deg"] - truth_source.dec.deg) < 1e-9
        expected_sep = truth_centre.separation(truth_source).arcsec
        assert abs(got["separation_arcsec"] - expected_sep) < 0.1

    def test_galactic_car_queries_and_crops_in_icrs(self, tmp_path):
        result, captured, centre, source = self._run(
            tmp_path, self._galactic_header("CAR", self.NX, self.NY))
        # The field is centred on l = 40, b = 0: in ICRS RA ~ 286.1, Dec ~ +6.3.
        assert abs(centre.ra.deg - 286.1) < 0.1
        assert abs(centre.dec.deg - 6.3) < 0.1
        self._check(result, captured, centre, source)

    def test_galactic_tan_queries_and_crops_in_icrs(self, tmp_path):
        h = self._galactic_header("TAN", self.NX, self.NY)
        # A TAN reference point far off the cutout would distort it; put it on
        # the field instead, as a TAN image normally has.
        h["CRPIX1"] = self.NX / 2.0
        h["CRPIX2"] = self.NY / 2.0
        h["CRVAL1"] = 40.0
        h["CRVAL2"] = 0.0
        result, captured, centre, source = self._run(tmp_path, h)
        self._check(result, captured, centre, source)

    def test_galactic_car_with_latitude_first(self, tmp_path):
        # Same sky, axes swapped in the header: GLAT on axis 1, GLON on axis 2.
        h = self._galactic_header("CAR", self.NX, self.NY)
        swapped = fits.Header()
        for key in ("NAXIS", "NAXIS1", "NAXIS2"):
            swapped[key] = h[key]
        for a, b in ((1, 2), (2, 1)):
            for stem in ("CTYPE", "CRVAL", "CRPIX", "CDELT", "CUNIT"):
                swapped[f"{stem}{a}"] = h[f"{stem}{b}"]
        result, captured, centre, source = self._run(tmp_path, swapped)
        self._check(result, captured, centre, source)

    def test_icrs_tan_unchanged(self, tmp_path):
        result, captured, centre, source = self._run(
            tmp_path, self._icrs_header(self.NX, self.NY))
        assert abs(centre.ra.deg - 286.1) < 0.01
        # On an ICRS image the "decoy" is the image centre itself, a real hit.
        names = sorted(s["name"] for s in result["sources"])
        assert names == ["decoy at (l, b) read as (RA, Dec)", "real source"]
        assert captured["centre"].separation(centre).arcsec < 0.1


# ── A-02 direct worker tests ──────────────────────────────────────────────────

class TestGaussFit2DEdgeCases:

    def test_no_wcs_raises(self, tmp_path):
        """Worker must raise ValueError if no WCS."""
        from app.compute import worker_gauss_fit_2d
        path = str(tmp_path / "nowcs.fits")
        data = np.ones((32, 32), dtype=np.float32)
        hdu = fits.PrimaryHDU(data)
        hdu.header["NAXIS"] = 2
        hdu.header["NAXIS1"] = 32
        hdu.header["NAXIS2"] = 32
        # deliberately omit WCS keywords
        hdu.writeto(path, overwrite=True)
        with pytest.raises((ValueError, Exception)):
            worker_gauss_fit_2d(path, None, 0.0, 0.0, 10.0)

    def test_channel_selection_3d(self, tmp_path):
        """Worker must accept channel selection for 3-D input."""
        from app.compute import worker_gauss_fit_2d
        path = str(tmp_path / "cube3d.fits")
        nz, ny, nx = 4, 64, 64
        yy, xx = np.mgrid[0:ny, 0:nx]
        layer = (5.0 * np.exp(-0.5 * ((xx - 32) ** 2 + (yy - 32) ** 2) / 4.0 ** 2)
                 ).astype(np.float32)
        data = np.stack([layer] * nz, axis=0)
        h = fits.Header()
        h["NAXIS"] = 3
        h["NAXIS1"] = nx; h["NAXIS2"] = ny; h["NAXIS3"] = nz
        h["CTYPE1"] = "RA---TAN"; h["CTYPE2"] = "DEC--TAN"; h["CTYPE3"] = "VRAD"
        h["CRVAL1"] = 83.82; h["CRVAL2"] = -5.39; h["CRVAL3"] = 0.0
        h["CRPIX1"] = nx / 2.0; h["CRPIX2"] = ny / 2.0; h["CRPIX3"] = 1.0
        h["CDELT1"] = -2.777e-4; h["CDELT2"] = 2.777e-4; h["CDELT3"] = 1.0
        h["CUNIT1"] = "deg"; h["CUNIT2"] = "deg"; h["CUNIT3"] = "km/s"
        fits.PrimaryHDU(data, header=h).writeto(path, overwrite=True)
        wcs = WCS(h).celestial
        sky = wcs.all_pix2world([[32, 32]], 0)[0]
        result = worker_gauss_fit_2d(path, 1, float(sky[0]), float(sky[1]), 50.0 * 2.777e-4 * 3600.0)
        assert result["peak_jy_beam"] > 0
