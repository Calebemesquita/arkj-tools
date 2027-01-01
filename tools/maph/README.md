# maph

`maph` is a terminal-native EXIF/GPS inspector for photos. Browse a
directory from your terminal, pick an image, and `maph` reads its embedded
EXIF metadata to surface the GPS coordinates baked into the file. If a
photo carries no location data, `maph` just says **não tem** and keeps
running — nothing crashes, you just pick another file.

```
┌ maph ─────────────────────────────────────────────────────────────────┐
│ 📁 vacation/           file:      IMG_2044.jpg                        │
│   📄 IMG_2044.jpg      size:      4032 x 3024                         │
│   📄 IMG_2045.jpg      camera:    Apple iPhone 14 Pro                 │
│   📄 IMG_2046.png      taken:     2024:06:01 14:32:07                 │
│ 📁 screenshots/                                                       │
│                             lat:  52.516681                           │
│                             lon:  13.400047                           │
│                             alt:  41.3 m                              │
│                             dms:  52°31'0.05"N  13°24'0.17"E          │
│                                                                        │
│                            maps:  https://maps.google.com/?q=…        │
└ 3 photo(s) in ~/vacation ──────────────────────────────────────────────┘
  q Quit   / Search   g Open in ttymap   c Copy coords   r Rescan   ? Help
```

## Install

```bash
pip install .            # from this project's folder
# or, for HEIC (iPhone) support and clipboard copy:
pip install ".[all]"
```

This installs a `maph` command on your `PATH` (via `pip`'s console-script
entry point). A virtualenv or `pipx install .` both work fine too.

### Upgrading an existing `pipx` install

```bash
cd maph                  # this project's folder
pipx install --force .   # rebuilds the venv from the current source
```

`--force` is enough — no need to `pipx uninstall` first.

## Use

```bash
maph                 # browse the current directory
maph ~/Pictures       # browse a specific directory
maph photo.jpg        # jump straight to a file's metadata
maph ~/Pictures --all  # non-interactive: scan and print, no TUI (see below)
maph --help
```

Once it's open, everything happens inside the TUI — selecting a file never
exits the program, whether or not coordinates are found.

| Key       | Action                                   |
|-----------|-------------------------------------------|
| `↑ ↓` / `j k` | Move the cursor in the file tree      |
| `h` / `l` | Collapse / expand a folder                |
| `enter`   | Inspect the highlighted photo             |
| `/`       | Filter the tree by filename               |
| `g`       | Open the coordinates in `ttymap`¹         |
| `c`       | Copy `lat, lon` to the clipboard          |
| `r`       | Re-read the current file from disk        |
| `?`       | Toggle the help overlay                   |
| `q`       | Quit                                      |

¹ `ttymap` is a separate program (not installed by this project) — make
sure it's on your `PATH`. Pressing `g` hands the whole terminal over to it
(the same way suspending to `$EDITOR` would), centered on the photo's
coordinates; quit `ttymap` normally with its own quit key and you're back
in `maph` exactly where you left off. If `ttymap` isn't found, `maph` tells
you instead of crashing.

## Scripting: `--all`

Skip the TUI and scan a whole folder from the shell instead:

```bash
maph ~/Pictures --all              # recursively scan, print a table
maph ~/Pictures --all --located    # only list photos that DO have GPS
maph ~/Pictures --all --no-recursive
maph ~/Pictures --all --json | jq '.[] | select(.gps_status=="found")'
```

```
                          maph — /home/arkj/Pictures
┏━━━┳━━━━━━━━━━━━━━━━━━━━━┳━━━━━━━━━━━┳━━━━━━━━━━━┳━━━━━━━━━━━━━━━━━━━━━━━━━━┓
┃   ┃ file                ┃       lat ┃       lon ┃ notes                    ┃
┡━━━╇━━━━━━━━━━━━━━━━━━━━━╇━━━━━━━━━━━╇━━━━━━━━━━━╇━━━━━━━━━━━━━━━━━━━━━━━━━━┩
│ ✓ │ IMG_2044.jpg        │ 52.516681 │ 13.400047 │                          │
│ ✗ │ IMG_2045.jpg        │           │           │ não tem                  │
│ ✗ │ screenshots/1.png   │           │           │ no EXIF block            │
└───┴─────────────────────┴───────────┴───────────┴──────────────────────────┘
2/3 photo(s) with location data
```

Flags:

| Flag                 | Effect                                                |
|----------------------|---------------------------------------------------------|
| `-a`, `--all`        | Scan `PATH` and print, instead of opening the TUI       |
| `-L`, `--located`    | Only list photos where a GPS fix was actually found     |
| `--no-recursive`     | Don't descend into subdirectories (default: recursive)  |
| `--json`             | Print a JSON array instead of a table (pipe to `jq`)     |

Exit code follows `grep`'s convention, so it's easy to use in scripts:
`0` = at least one photo had GPS, `1` = the scan ran fine but found none,
`2` = usage error (e.g. `PATH` doesn't exist).

## What it reads

- Dimensions, camera make/model, capture date, orientation
- GPS latitude/longitude (converted from EXIF's degree/minute/second
  rationals to plain decimal degrees) and altitude, when present
- A Google Maps link for the coordinates (handy for sharing) — press `g`
  to jump straight to the same spot in `ttymap` instead

Supported formats: JPEG, TIFF, PNG, WebP, BMP, and HEIC/HEIF (the last one
needs the optional `heic` extra, since it depends on `pillow-heif`).

## Why "não tem" specifically

Plenty of photos — screenshots, scanned documents, images with location
services turned off, anything already stripped of metadata — simply have
no GPS tag to find. That's not an error, it's just the honest answer, so
`maph` says so plainly instead of pretending or crashing, and stays right
there so you can check the next file immediately.

## Limits / possible next steps

- GPS stored only in XMP (rather than standard EXIF) isn't read yet.
- A GPS block full of placeholder zeros (0/0 rationals, or literal 0°,0°)
  is detected and flagged — but a phone that writes a *plausible-looking*
  wrong fix (rare, but possible) would still be reported as-is; `maph`
  can't second-guess a coordinate that merely looks valid.
- `--all --json` covers scripting for now; a `--map` flag that opens every
  found coordinate as pins on one `ttymap` globe would be a nice follow-up
  once `ttymap`'s plugin API supports multiple markers in one session.

## Changelog

**0.2.0**
- Fixed a crash (`ValueError: cannot convert float NaN to integer`) on
  photos whose camera wrote a GPS block full of 0/0 placeholder rationals
  (confirmed on a moto g42) instead of omitting GPS entirely — these are
  now correctly reported as "não tem" with an explanatory warning.
- Fixed a second crash / silent-corruption bug where filenames or folder
  names containing `[brackets]` could break or mangle the display.
- `g` now opens the coordinates in `ttymap` instead of a web browser.
- Added `--all` for non-interactive scanning, plus `--located`, `--json`,
  and `--no-recursive`.
