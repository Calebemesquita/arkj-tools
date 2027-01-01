"""Builds tiny synthetic JPEG/PNG files with known EXIF/GPS tags so the test
suite doesn't depend on any real photo being present on disk.
"""
from __future__ import annotations

from pathlib import Path

import piexif
import pytest
from PIL import Image


@pytest.fixture
def fixtures_dir(tmp_path: Path) -> Path:
    out = tmp_path / "fixtures"
    out.mkdir()

    # A photo with camera info + GPS in the northern/eastern hemisphere.
    zeroth = {
        piexif.ImageIFD.Make: "TestCam",
        piexif.ImageIFD.Model: "TestModel X",
    }
    exif_ifd = {piexif.ExifIFD.DateTimeOriginal: "2024:06:01 14:32:07"}
    gps_ifd = {
        piexif.GPSIFD.GPSLatitudeRef: "N",
        piexif.GPSIFD.GPSLatitude: [(52, 1), (31, 1), (5, 100)],
        piexif.GPSIFD.GPSLongitudeRef: "E",
        piexif.GPSIFD.GPSLongitude: [(13, 1), (24, 1), (17, 100)],
        piexif.GPSIFD.GPSAltitudeRef: 0,
        piexif.GPSIFD.GPSAltitude: (413, 10),
    }
    exif_bytes = piexif.dump({"0th": zeroth, "Exif": exif_ifd, "GPS": gps_ifd})
    Image.new("RGB", (400, 300), (200, 50, 50)).save(out / "with_gps.jpg", exif=exif_bytes)

    # Camera EXIF present, but no GPS block at all.
    no_gps_exif = piexif.dump({"0th": {piexif.ImageIFD.Make: "NoGPSCam"}})
    Image.new("RGB", (200, 200), (50, 200, 50)).save(out / "no_gps.jpg", exif=no_gps_exif)

    # No EXIF whatsoever.
    Image.new("RGB", (100, 100), (50, 50, 200)).save(out / "no_exif.png")

    # Southern/western hemisphere -> both coordinates should come out negative.
    sw_exif = piexif.dump({
        "0th": {piexif.ImageIFD.Make: "SulCam"},
        "GPS": {
            piexif.GPSIFD.GPSLatitudeRef: "S",
            piexif.GPSIFD.GPSLatitude: [(22, 1), (54, 1), (10, 100)],
            piexif.GPSIFD.GPSLongitudeRef: "W",
            piexif.GPSIFD.GPSLongitude: [(43, 1), (12, 1), (27, 100)],
        },
    })
    Image.new("RGB", (150, 150), (10, 10, 10)).save(out / "south_west.jpg", exif=sw_exif)

    # Not a real image, despite the extension.
    (out / "not_really_a_jpg.jpg").write_bytes(b"this is not an image, just text")

    # Real-world bug repro: some phones (confirmed on a moto g42) write a
    # full GPS IFD with 0/0 rationals when location services were off.
    # Pillow turns 0/0 into NaN instead of raising, so this used to slip
    # past the "did we get GPS tags at all" check and crash later.
    zero_gps_exif = piexif.dump({
        "0th": {piexif.ImageIFD.Make: "motorola", piexif.ImageIFD.Model: "moto g42"},
        "GPS": {
            piexif.GPSIFD.GPSLatitudeRef: "S",
            piexif.GPSIFD.GPSLatitude: [(0, 0), (0, 0), (0, 0)],
            piexif.GPSIFD.GPSLongitudeRef: "E",
            piexif.GPSIFD.GPSLongitude: [(0, 0), (0, 0), (0, 0)],
        },
    })
    Image.new("RGB", (40, 30), (200, 50, 50)).save(out / "zero_gps.jpg", exif=zero_gps_exif)

    # Literal 0,0 ("Null Island") -- numerically valid, but almost always a
    # placeholder too. Should still be reported as found, just flagged.
    null_island_exif = piexif.dump({
        "GPS": {
            piexif.GPSIFD.GPSLatitudeRef: "N",
            piexif.GPSIFD.GPSLatitude: [(0, 1), (0, 1), (0, 1)],
            piexif.GPSIFD.GPSLongitudeRef: "E",
            piexif.GPSIFD.GPSLongitude: [(0, 1), (0, 1), (0, 1)],
        },
    })
    Image.new("RGB", (40, 30), (10, 10, 10)).save(out / "null_island.jpg", exif=null_island_exif)

    # A filename shaped like Rich markup. '/' can't appear inside a single
    # filename (it's the path separator), but a bracketed word like this
    # still used to get silently eaten by Text.from_markup() when rendered
    # unescaped -- "photo[edited].jpg" would show up on screen as just
    # "photo.jpg".
    tricky_name_exif = piexif.dump({"0th": {piexif.ImageIFD.Make: "TestCam"}})
    Image.new("RGB", (40, 30), (80, 80, 80)).save(
        out / "photo[edited].jpg", exif=tricky_name_exif
    )

    return out
