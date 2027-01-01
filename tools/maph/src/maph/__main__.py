"""Command-line entry point.

Two modes:
  maph [PATH]           interactive TUI (default)
  maph [PATH] --all      non-interactive: scan PATH and print which photos
                          carry GPS coordinates, then exit
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import List, Optional

from rich.console import Console
from rich.markup import escape
from rich.table import Table

from . import __version__
from .app import MaphApp
from .exif import PhotoMetadata, extract
from .scan import scan


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        prog="maph",
        description=(
            "maph is a terminal-native EXIF/GPS inspector for photos.\n"
            "Browse a directory from your terminal, pick an image, and maph reads its\n"
            "embedded EXIF metadata to surface the GPS coordinates baked into the file.\n"
            "If a photo carries no location data, maph says so and keeps running."
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "path",
        nargs="?",
        default=None,
        metavar="PATH",
        help="image file or directory to open [default: current directory]",
    )
    parser.add_argument(
        "-a", "--all",
        action="store_true",
        help="don't open the TUI -- scan PATH and print which photos have GPS data",
    )
    parser.add_argument(
        "-L", "--located",
        action="store_true",
        help="with --all, list only photos where GPS coordinates were actually found",
    )
    parser.add_argument(
        "--no-recursive",
        dest="recursive",
        action="store_false",
        default=True,
        help="with --all, don't descend into subdirectories (default: recursive)",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        help="with --all, print results as a JSON array instead of a table",
    )
    parser.add_argument(
        "-V", "--version",
        action="version",
        version=f"maph {__version__}",
    )
    return parser


def main(argv: Optional[List[str]] = None) -> None:
    parser = build_parser()
    args = parser.parse_args(argv)

    start_dir = Path.cwd()
    initial_file: Optional[Path] = None

    if args.path:
        target = Path(args.path).expanduser().resolve()
        if not target.exists():
            parser.error(f"path not found: {target}")
        if target.is_dir():
            start_dir = target
        else:
            start_dir = target.parent
            initial_file = target

    if args.all:
        sys.exit(run_scan(args, start_dir, initial_file))

    app = MaphApp(start_path=start_dir, initial_file=initial_file)
    app.run()


def run_scan(args: argparse.Namespace, start_dir: Path, initial_file: Optional[Path]) -> int:
    """Handle `--all`: scan, print, and return a process exit code.

    Exit codes follow grep's convention so `maph DIR --all` is pleasant to
    script: 0 = at least one photo with GPS was found, 1 = the scan ran
    cleanly but nothing had coordinates. (Usage errors, e.g. a bad PATH,
    already exit with 2 via parser.error() above.)
    """
    if initial_file is not None:
        # A single file was given -- report on just that one, no walking.
        results: List[PhotoMetadata] = [extract(initial_file)]
        display_root = initial_file.parent
    else:
        results = scan(start_dir, recursive=args.recursive)
        display_root = start_dir

    found = sum(1 for m in results if m.has_location)
    shown = [m for m in results if m.has_location] if args.located else results

    if args.json:
        print(json.dumps([_to_jsonable(m) for m in shown], indent=2))
    else:
        _print_report(shown, display_root, found=found, total=len(results))

    return 0 if found else 1


def _to_jsonable(meta: PhotoMetadata) -> dict:
    c = meta.coordinates
    return {
        "path": str(meta.path),
        "gps_status": meta.gps_status,
        "lat": c.lat if c else None,
        "lon": c.lon if c else None,
        "altitude": c.altitude if c else None,
        "make": meta.make,
        "model": meta.model,
        "datetime": meta.datetime,
        "width": meta.width,
        "height": meta.height,
        "orientation": meta.orientation,
        "error": meta.error,
        "warnings": meta.warnings,
    }


def _print_report(results: List[PhotoMetadata], root: Path, found: int, total: int) -> None:
    console = Console()
    table = Table(title=f"maph — {escape(str(root))}", title_justify="left")
    table.add_column("", width=1, no_wrap=True)
    table.add_column("file", overflow="fold")
    table.add_column("lat", justify="right", no_wrap=True)
    table.add_column("lon", justify="right", no_wrap=True)
    table.add_column("notes", style="dim")

    for meta in results:
        try:
            label = str(meta.path.relative_to(root))
        except ValueError:
            label = str(meta.path)
        label = escape(label)

        if meta.has_location:
            c = meta.coordinates
            notes = escape("; ".join(meta.warnings)) if meta.warnings else ""
            table.add_row("[green]✓[/]", label, f"{c.lat:.6f}", f"{c.lon:.6f}", notes)
        elif meta.gps_status == "error":
            table.add_row("[red]![/]", label, "", "", escape(meta.error or "error"))
        elif meta.gps_status == "no_exif":
            table.add_row("[red]✗[/]", label, "", "", "no EXIF block")
        else:
            table.add_row("[red]✗[/]", label, "", "", "não tem")

    console.print(table)
    console.print(f"{found}/{total} photo(s) with location data")


if __name__ == "__main__":
    main()
