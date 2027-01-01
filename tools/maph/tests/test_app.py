from __future__ import annotations

import asyncio
from pathlib import Path

from maph.app import MaphApp


def test_directory_name_shaped_like_a_closing_tag_does_not_crash_subtitle(
    tmp_path: Path,
) -> None:
    """Regression test: `border_subtitle` is parsed as Rich markup by
    Textual. A directory name ending in "[" immediately followed by a
    subdirectory (a legal, if unusual, POSIX name -- '[' and ']' are not
    reserved characters) produces a "[/...]"-shaped substring in the full
    path once os.path joins them with "/". That used to raise
    rich.errors.MarkupError as soon as the app tried to show its subtitle.
    """
    start = tmp_path / "trips[" / "2026]"
    start.mkdir(parents=True)

    async def run() -> None:
        app = MaphApp(start_path=start)
        async with app.run_test() as pilot:
            await pilot.pause()  # must not raise MarkupError here
            shell = app.query_one("#shell")
            assert "trips" in shell.border_subtitle
            assert "2026" in shell.border_subtitle

    asyncio.run(run())
