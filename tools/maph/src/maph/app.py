"""The maph TUI: a file tree on the left, an EXIF/GPS readout on the right."""

from __future__ import annotations

import shutil
import subprocess
from pathlib import Path
from typing import Iterable, Optional

from rich.markup import escape
from rich.text import Text
from textual import on
from textual.app import App, ComposeResult, SuspendNotSupported
from textual.binding import Binding
from textual.containers import Horizontal, Vertical
from textual.reactive import reactive
from textual.screen import ModalScreen
from textual.widgets import DirectoryTree, Footer, Input, Static

from .exif import IMAGE_SUFFIXES, PhotoMetadata, extract

LABEL_WIDTH = 8

TTYMAP_BIN = "ttymap"
TTYMAP_ZOOM = 15  # neighbourhood-level zoom when jumping to a photo's spot


def _row(label: str, value: str, style: str = "") -> str:
    open_tag, close_tag = (f"[{style}]", f"[/{style}]") if style else ("", "")
    # `value` comes from the photo (filename, dates, GPS strings, error
    # text, ...) and must never be interpreted as markup itself -- a
    # filename like "trip[/2026].jpg" would otherwise raise a MarkupError
    # (or silently swallow part of the name) once it hits Text.from_markup.
    return f"[dim]{label:>{LABEL_WIDTH}}:[/dim] {open_tag}{escape(str(value))}{close_tag}"


class ImageDirectoryTree(DirectoryTree):
    """A DirectoryTree that only shows directories and known image files."""

    BINDINGS = [
        Binding("j", "cursor_down", show=False),
        Binding("k", "cursor_up", show=False),
        Binding("h", "cursor_parent", show=False),
        Binding("l", "select_cursor", show=False),
    ]

    search_query: reactive[str] = reactive("", init=False)

    def filter_paths(self, paths: Iterable[Path]) -> Iterable[Path]:
        query = self.search_query.lower()
        result = []
        for path in paths:
            if path.name.startswith("."):
                continue
            if path.is_dir():
                result.append(path)
            elif path.suffix.lower() in IMAGE_SUFFIXES:
                if not query or query in path.name.lower():
                    result.append(path)
        return result

    def watch_search_query(self, _old: str, _new: str) -> None:
        self.reload()


class InfoPanel(Static):
    """Right-hand readout: metadata + coordinates for the selected photo."""

    metadata: reactive[Optional[PhotoMetadata]] = reactive(None)

    def watch_metadata(self, meta: Optional[PhotoMetadata]) -> None:
        self.update(Text.from_markup(self.describe(meta)))

    def describe(self, meta: Optional[PhotoMetadata]) -> str:
        if meta is None:
            return (
                "\n[dim]select a photo on the left and press enter[/dim]\n"
                "[dim](only image files are shown)[/dim]"
            )

        lines = [_row("file", meta.path.name, "bold")]

        if meta.gps_status == "error":
            lines.append("")
            lines.append(_row("error", meta.error or "unknown error", "bold red"))
            return "\n".join(lines)

        if meta.width and meta.height:
            lines.append(_row("size", f"{meta.width} x {meta.height}"))
        camera = " ".join(p for p in (meta.make, meta.model) if p)
        if camera:
            lines.append(_row("camera", camera))
        if meta.datetime:
            lines.append(_row("taken", meta.datetime))
        if meta.orientation:
            lines.append(_row("orient", meta.orientation))

        lines.append("")

        if meta.gps_status == "found" and meta.coordinates:
            c = meta.coordinates
            lines.append(_row("lat", f"{c.lat:.6f}", "bold yellow"))
            lines.append(_row("lon", f"{c.lon:.6f}", "bold yellow"))
            if c.altitude is not None:
                lines.append(_row("alt", f"{c.altitude:.1f} m"))
            lines.append(_row("dms", c.as_dms()))
            lines.append("")
            lines.append(_row("maps", c.maps_url, "underline"))
        elif meta.gps_status == "no_exif":
            lines.append("[bold red]não tem.[/bold red]")
            lines.append("[dim]this file carries no EXIF block at all[/dim]")
        else:  # "missing": has EXIF, just no GPS tags in it
            lines.append("[bold red]não tem.[/bold red]")
            lines.append("[dim]no GPS coordinates in this photo's metadata[/dim]")

        if meta.warnings:
            lines.append("")
            for w in meta.warnings:
                lines.append(f"[dim yellow]! {escape(w)}[/dim yellow]")

        return "\n".join(lines)


class SearchBar(Input):
    """Filename filter for the tree, shown/hidden with `/`."""

    DEFAULT_CSS = """
    SearchBar {
        display: none;
        border: none;
        height: 1;
        background: $panel;
        color: yellow;
    }
    SearchBar.-visible {
        display: block;
    }
    """


class HelpScreen(ModalScreen[None]):
    """A small overlay listing what maph can do."""

    BINDINGS = [Binding("escape", "dismiss", "Close"), Binding("question_mark", "dismiss", "Close")]

    DEFAULT_CSS = """
    HelpScreen {
        align: center middle;
    }
    #help-box {
        width: 58;
        height: auto;
        border: heavy yellow;
        background: black;
        padding: 1 2;
    }
    """

    def compose(self) -> ComposeResult:
        box = Static(
            "[bold yellow]maph[/bold yellow] [dim]— photo GPS/EXIF inspector[/dim]\n\n"
            "[bold]enter[/bold]   inspect highlighted photo\n"
            "[bold]↑↓ / j k[/bold] move cursor\n"
            "[bold]h l[/bold]     collapse / expand a folder\n"
            "[bold]/[/bold]       filter files by name\n"
            "[bold]g[/bold]       open coordinates in ttymap\n"
            "[bold]c[/bold]       copy coordinates to clipboard\n"
            "[bold]r[/bold]       re-read the current file\n"
            "[bold]?[/bold]       toggle this help\n"
            "[bold]q[/bold]       quit\n\n"
            "[dim]if a photo has no GPS data, maph just says\n"
            "\"não tem\" and stays right here — pick another one.[/dim]",
            id="help-box",
        )
        box.border_title = "help"
        yield box

    def on_click(self) -> None:
        self.dismiss()


class MaphApp(App):
    """maph — terminal EXIF/GPS inspector for photos."""

    TITLE = "maph"
    CSS_PATH = "styles.tcss"

    BINDINGS = [
        Binding("q", "quit", "Quit"),
        Binding("slash", "toggle_search", "Search", key_display="/"),
        Binding("g", "open_ttymap", "Open in ttymap"),
        Binding("c", "copy_coords", "Copy coords"),
        Binding("r", "rescan", "Rescan"),
        Binding("question_mark", "toggle_help", "Help", key_display="?"),
    ]

    def __init__(self, start_path: Optional[Path] = None, initial_file: Optional[Path] = None) -> None:
        super().__init__()
        self.start_path = (start_path or Path.cwd()).resolve()
        self.initial_file = initial_file
        self.current_meta: Optional[PhotoMetadata] = None

    def compose(self) -> ComposeResult:
        with Vertical(id="shell") as shell:
            shell.border_title = "maph"
            with Horizontal(id="main"):
                yield ImageDirectoryTree(str(self.start_path), id="tree")
                yield InfoPanel(id="info")
            yield SearchBar(placeholder="filter by filename…", id="search")
        yield Footer()

    def on_mount(self) -> None:
        self.query_one("#tree", ImageDirectoryTree).focus()
        self._refresh_subtitle()
        if self.initial_file is not None:
            self.inspect(self.initial_file)

    def _refresh_subtitle(self) -> None:
        n = sum(1 for p in self.start_path.glob("*") if p.suffix.lower() in IMAGE_SUFFIXES)
        shell = self.query_one("#shell")
        shell.border_subtitle = f"{n} photo(s) in {escape(str(self.start_path))}"

    # -- selecting a file -------------------------------------------------

    @on(DirectoryTree.FileSelected)
    def _file_selected(self, event: DirectoryTree.FileSelected) -> None:
        self.inspect(event.path)

    def inspect(self, path: Path) -> None:
        try:
            meta = extract(path)
        except Exception as exc:  # last-resort safety net; extract() shouldn't raise
            meta = PhotoMetadata(path=path, gps_status="error", error=f"unexpected error: {exc}")
        self.current_meta = meta
        self.query_one("#info", InfoPanel).metadata = meta

    # -- actions ------------------------------------------------------------

    def action_rescan(self) -> None:
        if self.current_meta is not None:
            self.inspect(self.current_meta.path)
            self.notify("re-read from disk")
        else:
            self.notify("no file selected yet", severity="warning")

    def action_copy_coords(self) -> None:
        if not (self.current_meta and self.current_meta.coordinates):
            self.notify("no coordinates to copy", severity="warning")
            return
        c = self.current_meta.coordinates
        text = f"{c.lat:.6f}, {c.lon:.6f}"
        try:
            import pyperclip

            pyperclip.copy(text)
            self.notify(f"copied {text}")
        except Exception:
            self.notify("clipboard unavailable in this terminal", severity="warning")

    def action_open_ttymap(self) -> None:
        if not (self.current_meta and self.current_meta.coordinates):
            self.notify("no coordinates to open", severity="warning")
            return

        if shutil.which(TTYMAP_BIN) is None:
            self.notify(
                f"'{TTYMAP_BIN}' not found on PATH — install it to use this",
                severity="error",
            )
            return

        c = self.current_meta.coordinates
        cmd = [
            TTYMAP_BIN,
            "--lat", f"{c.lat:.6f}",
            "--lon", f"{c.lon:.6f}",
            "--zoom", str(TTYMAP_ZOOM),
        ]
        try:
            # Hand the terminal over to ttymap entirely (like suspending to
            # run $EDITOR) instead of running it alongside maph -- two
            # full-screen terminal apps fighting over the same tty at once
            # would just garble both. Control returns to maph the moment
            # the user quits ttymap.
            with self.suspend():
                subprocess.run(cmd)
        except SuspendNotSupported:
            self.notify(
                "this terminal can't suspend maph to launch ttymap — run "
                f"manually: {' '.join(cmd)}",
                severity="error",
            )
        except OSError as exc:
            self.notify(f"could not launch ttymap: {exc}", severity="error")

    def action_toggle_help(self) -> None:
        self.push_screen(HelpScreen())

    def action_toggle_search(self) -> None:
        bar = self.query_one("#search", SearchBar)
        if bar.has_class("-visible"):
            self._hide_search()
        else:
            bar.add_class("-visible")
            bar.focus()

    def _hide_search(self) -> None:
        bar = self.query_one("#search", SearchBar)
        bar.remove_class("-visible")
        self.query_one("#tree", ImageDirectoryTree).focus()

    @on(Input.Changed, "#search")
    def _search_changed(self, event: Input.Changed) -> None:
        self.query_one("#tree", ImageDirectoryTree).search_query = event.value

    @on(Input.Submitted, "#search")
    def _search_submitted(self, event: Input.Submitted) -> None:
        self._hide_search()

    def on_key(self, event) -> None:
        if event.key == "escape" and self.query_one("#search", SearchBar).has_class("-visible"):
            self.query_one("#search", SearchBar).value = ""
            self.query_one("#tree", ImageDirectoryTree).search_query = ""
            self._hide_search()
