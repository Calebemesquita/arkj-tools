"""EXIF metadata + GPS extraction for maph.

Everything here is deliberately defensive: photos in the wild have missing
tags, malformed rationals, and formats Pillow can't open at all. None of
that should ever raise out of `extract()` -- the caller (the TUI) always
gets a `PhotoMetadata` back, with `.error` or `.gps_status` describing what
happened instead of an exception.
"""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from pathlib import Path
from typing import Optional

from PIL import ExifTags, Image, UnidentifiedImageError

# Try to register HEIC/HEIF support (common for iPhone photos). Optional:
# maph still works for jpg/png/tiff/webp without it.
try:
    import pillow_heif

    pillow_heif.register_heif_opener()
    HEIC_SUPPORTED = True
except ImportError:  # pragma: no cover - exercised only when extra missing
    HEIC_SUPPORTED = False

GPS_IFD_TAG = 0x8825  # "GPSInfo" pointer tag inside the base EXIF IFD
EXIF_IFD_TAG = 0x8769  # "Exif" pointer tag, holds DateTimeOriginal etc.

IMAGE_SUFFIXES = {
    ".jpg", ".jpeg", ".tif", ".tiff", ".png", ".webp", ".bmp", ".heic", ".heif",
}

ORIENTATIONS = {
    1: "normal", 2: "flipped horizontally", 3: "rotated 180",
    4: "flipped vertically", 5: "rotated 90 CCW + flipped",
    6: "rotated 90 CW", 7: "rotated 90 CW + flipped", 8: "rotated 90 CCW",
}


@dataclass
class Coordinates:
    lat: float
    lon: float
    altitude: Optional[float] = None

    @property
    def maps_url(self) -> str:
        return f"https://maps.google.com/?q={self.lat:.6f},{self.lon:.6f}"

    def as_dms(self) -> str:
        return f"{_dd_to_dms(self.lat, 'lat')}  {_dd_to_dms(self.lon, 'lon')}"


@dataclass
class PhotoMetadata:
    path: Path
    width: Optional[int] = None
    height: Optional[int] = None
    make: Optional[str] = None
    model: Optional[str] = None
    datetime: Optional[str] = None
    software: Optional[str] = None
    orientation: Optional[str] = None
    tag_count: int = 0
    coordinates: Optional[Coordinates] = None
    # "found" | "missing" | "no_exif" | "error"
    gps_status: str = "missing"
    error: Optional[str] = None
    warnings: list[str] = field(default_factory=list)

    @property
    def has_location(self) -> bool:
        """True if this photo yielded usable (finite) GPS coordinates."""
        return self.gps_status == "found" and self.coordinates is not None


def _to_float(value) -> float:
    """Pillow rationals (and plain numbers) all support float()."""
    return float(value)


def _dms_to_decimal(dms, ref) -> float:
    parts = list(dms) + [0, 0, 0]
    degrees, minutes, seconds = (_to_float(p) for p in parts[:3])
    decimal = degrees + minutes / 60.0 + seconds / 3600.0
    ref = ref.decode() if isinstance(ref, (bytes, bytearray)) else ref
    if isinstance(ref, str) and ref.upper() in ("S", "W"):
        decimal = -decimal
    return decimal


def _dd_to_dms(value: float, axis: str) -> str:
    if not math.isfinite(value):
        return "n/a"
    if axis == "lat":
        hemi = "N" if value >= 0 else "S"
    else:
        hemi = "E" if value >= 0 else "W"
    value = abs(value)
    degrees = int(value)
    minutes_full = (value - degrees) * 60
    minutes = int(minutes_full)
    seconds = (minutes_full - minutes) * 60
    return f"{degrees}°{minutes}'{seconds:.2f}\"{hemi}"


def is_image(path: Path) -> bool:
    return path.suffix.lower() in IMAGE_SUFFIXES


def extract(path: Path) -> PhotoMetadata:
    """Read EXIF (and GPS, if present) from an image file.

    Never raises: any failure is captured on the returned PhotoMetadata so
    the caller can display it and move on to the next file.
    """
    meta = PhotoMetadata(path=path)

    if not path.exists():
        meta.gps_status = "error"
        meta.error = "file not found"
        return meta

    try:
        with Image.open(path) as img:
            meta.width, meta.height = img.size

            exif = img.getexif()
            if not exif:
                meta.gps_status = "no_exif"
                return meta

            meta.tag_count = len(exif)
            tags = {ExifTags.TAGS.get(k, k): v for k, v in exif.items()}

            meta.make = _clean(tags.get("Make"))
            meta.model = _clean(tags.get("Model"))
            meta.software = _clean(tags.get("Software"))

            exif_sub = {}
            try:
                exif_sub = {ExifTags.TAGS.get(k, k): v for k, v in exif.get_ifd(EXIF_IFD_TAG).items()}
            except Exception:
                pass  # sub-IFD missing/malformed -- fall back to 0th-IFD DateTime below

            meta.datetime = (
                _clean(exif_sub.get("DateTimeOriginal"))
                or _clean(tags.get("DateTime"))
                or _clean(exif_sub.get("DateTimeDigitized"))
            )
            orientation_val = tags.get("Orientation")
            if orientation_val is not None:
                meta.orientation = ORIENTATIONS.get(orientation_val, str(orientation_val))

            try:
                gps_ifd = exif.get_ifd(GPS_IFD_TAG)
            except Exception as exc:  # malformed GPS IFD pointer, etc.
                meta.gps_status = "missing"
                meta.warnings.append(f"could not read GPS block: {exc}")
                return meta

            if not gps_ifd:
                meta.gps_status = "missing"
                return meta

            gps = {ExifTags.GPSTAGS.get(k, k): v for k, v in gps_ifd.items()}

            lat, lat_ref = gps.get("GPSLatitude"), gps.get("GPSLatitudeRef")
            lon, lon_ref = gps.get("GPSLongitude"), gps.get("GPSLongitudeRef")

            if not (lat and lon and lat_ref and lon_ref):
                meta.gps_status = "missing"
                return meta

            latitude = _dms_to_decimal(lat, lat_ref)
            longitude = _dms_to_decimal(lon, lon_ref)

            if not (math.isfinite(latitude) and math.isfinite(longitude)):
                # Some phones (e.g. moto g42) still write a full GPS IFD with
                # 0/0 rationals when location was off. Pillow turns 0/0 into
                # NaN rather than raising, and (nan, nan, nan) is a non-empty
                # tuple -- so it sails past the truthiness check above. Treat
                # it the same as "no GPS tags at all" instead of pretending
                # we found a location.
                meta.gps_status = "missing"
                meta.warnings.append(
                    "camera wrote a GPS block, but its coordinates aren't "
                    "valid numbers (likely a placeholder written when no "
                    "GPS fix was acquired)"
                )
                return meta

            altitude = None
            alt_raw = gps.get("GPSAltitude")
            if alt_raw is not None:
                try:
                    altitude = _to_float(alt_raw)
                    if not math.isfinite(altitude):
                        altitude = None
                    elif gps.get("GPSAltitudeRef") == 1:
                        altitude = -altitude
                except (TypeError, ValueError, ZeroDivisionError):
                    altitude = None

            meta.coordinates = Coordinates(lat=latitude, lon=longitude, altitude=altitude)
            meta.gps_status = "found"

            if latitude == 0.0 and longitude == 0.0:
                meta.warnings.append(
                    "coordinates are exactly 0°,0° -- often a placeholder "
                    "some cameras write instead of omitting GPS entirely"
                )

    except UnidentifiedImageError:
        meta.gps_status = "error"
        suffix = path.suffix.lower()
        if suffix in (".heic", ".heif") and not HEIC_SUPPORTED:
            meta.error = "HEIC/HEIF file — install the 'heic' extra (pip install maph[heic]) to read it"
        else:
            meta.error = "not a recognized image format"
    except (OSError, ValueError, TypeError, KeyError, ZeroDivisionError) as exc:
        meta.gps_status = "error"
        meta.error = f"could not read metadata ({exc})"

    return meta


def _clean(value) -> Optional[str]:
    if value is None:
        return None
    if isinstance(value, bytes):
        value = value.decode(errors="replace")
    value = str(value).strip().strip("\x00")
    return value or None
