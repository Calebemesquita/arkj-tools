from __future__ import annotations

from pathlib import Path

import pytest

from maph.exif import extract


def test_finds_gps_and_converts_to_decimal(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "with_gps.jpg")
    assert meta.gps_status == "found"
    assert meta.coordinates is not None
    assert meta.coordinates.lat == pytest.approx(52.516681, abs=1e-4)
    assert meta.coordinates.lon == pytest.approx(13.400047, abs=1e-4)
    assert meta.coordinates.altitude == pytest.approx(41.3, abs=0.1)
    assert meta.make == "TestCam"
    assert meta.model == "TestModel X"
    assert meta.datetime == "2024:06:01 14:32:07"
    assert meta.width == 400 and meta.height == 300


def test_south_west_coordinates_are_negative(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "south_west.jpg")
    assert meta.gps_status == "found"
    assert meta.coordinates.lat == pytest.approx(-22.900028, abs=1e-4)
    assert meta.coordinates.lon == pytest.approx(-43.200075, abs=1e-4)


def test_exif_without_gps_is_reported_as_missing(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "no_gps.jpg")
    assert meta.gps_status == "missing"
    assert meta.coordinates is None
    assert meta.make == "NoGPSCam"


def test_file_with_no_exif_block_at_all(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "no_exif.png")
    assert meta.gps_status == "no_exif"
    assert meta.coordinates is None


def test_corrupted_file_reports_error_without_raising(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "not_really_a_jpg.jpg")
    assert meta.gps_status == "error"
    assert meta.error is not None


def test_missing_file_reports_error_without_raising(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "does_not_exist.jpg")
    assert meta.gps_status == "error"
    assert meta.error == "file not found"


def test_maps_url_and_dms_formatting(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "with_gps.jpg")
    assert meta.coordinates.maps_url.startswith("https://maps.google.com/?q=52.51")
    dms = meta.coordinates.as_dms()
    assert "N" in dms and "E" in dms


def test_zero_over_zero_gps_is_reported_as_missing_not_a_crash(fixtures_dir: Path) -> None:
    """Regression test: a GPS IFD full of 0/0 rationals (moto g42 with
    location off) must not be reported as `found` with NaN coordinates --
    that used to raise ValueError deep in as_dms()/_dd_to_dms()."""
    meta = extract(fixtures_dir / "zero_gps.jpg")
    assert meta.gps_status == "missing"
    assert meta.coordinates is None
    assert meta.has_location is False
    assert any("placeholder" in w for w in meta.warnings)
    # describe() must not raise on this either.
    from maph.app import InfoPanel

    InfoPanel().describe(meta)


def test_null_island_is_found_but_flagged(fixtures_dir: Path) -> None:
    meta = extract(fixtures_dir / "null_island.jpg")
    assert meta.gps_status == "found"
    assert meta.coordinates.lat == 0.0
    assert meta.coordinates.lon == 0.0
    assert meta.has_location is True
    assert any("0°,0°" in w for w in meta.warnings)


def test_bracketed_filename_does_not_break_rendering(fixtures_dir: Path) -> None:
    """Regression test: a filename containing a bracketed word (e.g.
    "photo[edited].jpg") used to be silently mangled by Text.from_markup()
    -- the "[edited]" part would vanish from the on-screen filename because
    "edited" isn't a valid style name but still parses as an (unclosed)
    style tag. The raw value must be escaped before it hits markup."""
    from rich.text import Text

    from maph.app import InfoPanel

    meta = extract(fixtures_dir / "photo[edited].jpg")
    markup = InfoPanel().describe(meta)
    rendered = Text.from_markup(markup)  # must not raise, and must keep the name intact
    assert "photo[edited].jpg" in rendered.plain
