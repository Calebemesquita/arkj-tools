"""Non-interactive directory scanning for `maph --all`.

Deliberately just the data layer (walk a directory, extract metadata for
every image found) -- no printing, no argument parsing, no Rich. That lives
in `__main__.py`, the same way `app.py` (TUI presentation) is kept separate
from `exif.py` (pure extraction).
"""

from __future__ import annotations

from pathlib import Path
from typing import Iterator, List

from .exif import PhotoMetadata, extract, is_image


def iter_photos(root: Path, recursive: bool = True) -> Iterator[Path]:
    """Yield every image file under `root`, sorted for stable output.

    `root` itself is assumed to be a directory; callers that already have a
    single file in hand should call `extract()` on it directly instead.
    """
    walker = root.rglob("*") if recursive else root.glob("*")
    yield from sorted(p for p in walker if p.is_file() and is_image(p))


def scan(root: Path, recursive: bool = True) -> List[PhotoMetadata]:
    """Extract metadata for every image file under `root`."""
    return [extract(path) for path in iter_photos(root, recursive=recursive)]
