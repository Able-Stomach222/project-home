<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 the project HOME authors -->
# Theme pipeline (tools/theme)

One registry, four steps.

| File | What it is |
|---|---|
| `elements.json` | The registry: every piece a theme can replace, its size, corner size, file name, plus the limits and the sheet layout. Edit this to add a piece. |
| `u2layout.py` | Where each piece sits on the template sheet. Used by both the template and the slicer. |
| `u2tpl.py OUTDIR` | Makes `ui2_template.psd` (layers PAPER, ART, GUIDE, MARKS), the flat guide PNG, the marks-only PNG and `ELEMENTS.md`. |
| `u2paper.py` | Photo or scan of a printed, hand-drawn sheet to the same sheet `u2pack.py` reads: straightens the page by the four black squares, evens out the light, turns paper into transparency, closes outlines. |
| `u2pack.py SHEET --id X` | Slices the artist's sheet into the theme folder and zip, writes `theme.json`, runs the validator. |
| `u2t_check.c` | The player's own theme checks (`ui2_themes.c`), compiled for a PC. `u2pack.py` builds it on first use. |
| `designer.src.html`, `build_designer.py` | The web designer, built from the registry into `designer.html`. |
| `check_registry.py` | Fails if the registry, the player source, the limits, the designer and `ELEMENTS.md` disagree. Run before a release. |

## The four steps

1. **Publish.** `python3 u2tpl.py out/` and send the artist `ui2_template.psd` (or the PNGs) and `ELEMENTS.md`.
2. **Artist works.** Draws on the ART layer or any layer above PAPER. Sends the PSD, or a PNG exported with PAPER and GUIDE hidden and MARKS visible (Procreate: export PSD or PNG). Colours go in the eight squares at the top; empty squares make an adaptive theme.
3. **Slice.** `python3 u2pack.py sheet.psd --id MyTheme --name "My Theme" --author them --out build/`. It refuses a flattened sheet (paper still in), a cropped, stretched or rotated sheet, and anything the validator refuses, and says why. Empty pieces keep the stock look. It also accepts any scale: a half-size export works.
4. **Test and package.** Copy `build/MyTheme` to `Themes/` on a Disc, try it, then ship `build/MyTheme.zip`.

### Draw on paper

`u2tpl.py` also writes `ui2_template_print_A4.pdf` and `_Letter.pdf`. Print at 100% (no fit-to-page), draw with pen, pencil or marker, photograph the whole page flat in even light with all four black squares in view (a scanner is better), then `python3 u2pack.py photo.jpg --id X`. JPEGs are treated as paper automatically.

- The guides are printed in a pale blue that counts as blank paper. Don't use that pale blue as ink.
- Paper white is transparent. Draw a button as an outline and its inside is made solid for you; to leave a part see-through, leave a gap in the outline.
- Art shapes (masks): fill the shape in solid, any dark colour; the filled area is what shows.
- Backgrounds and the preview keep the paper's colours as drawn. Very pale pastels read as blank paper on sprites and panels; use a stronger colour or an outline.
- Colour squares: fill with marker. Phone cameras shift colours a little; check the colours in the Themes preview and redo a square if it matters.

Panels are drawn at their real size; the slicer keeps the corners and squeezes the stretchable middle so the file stays small.
Needs: Python 3, Pillow, numpy, scipy, psd-tools (for PSD), gcc.


## The builder (local web app)
`python builder.py` (or `start_builder.bat` / `start_builder.sh`) opens http://localhost:8765: download the template, upload your painted sheet (and the optional Screens sheet), build, see which slots you filled and which stayed stock, preview the cutout in colours you pick, and download the theme .zip. It calls `u2pack.py` (the one packer) and the player's own validator when `gcc` is present. Needs `pip install pillow numpy scipy`. Runs on 127.0.0.1 only; files go to `builder_work/`.

## Overdraw (drawing past a piece's box)
The green dashed line on the template is the piece's own box; art outside it (up to 2.5x for sprites) is kept by the slicer and shown by the player (firmware 917fa78c and later). Earlier builds clipped overdraw at the box: LVGL 9.2.2's OVERFLOW_VISIBLE only widens a box's clip by its ext draw size, so `skin_ovf()` now reports one. Inside a scrolling list the list's own edge still clips.

## Sheet layout (v4)
The template is organised in labelled groups (Backgrounds and art, Menu, Now Playing, Library, Album and artist pages, Queue, USB DAC, Popups and messages, Lock screen, Small dots) in two columns, 3400 px wide, each packed tight so no band is mostly empty (U2_COLS and U2_W env vars try other shapes). Groups and their order come from `group` and list order in `elements.json`; `pack_layout.py` places them and writes `pos` and `sheet.groups`. A sheet drawn on the old (square, unsorted) template no longer matches and is refused: copy its art onto the new template.

## 2x sheets

Artists can paint at twice the detail. `make_2x.py` derives `elements_2x.json` from `elements.json` (sheet scale 4, small pieces 8x, 7600 px wide) and re-packs it;
`u2layout.registry_for_size()` picks the variant from the sheet's pixel size, so `u2pack.py` and the web builder take a 1x or a 2x sheet without being told.
Pieces are shrunk to device size on import exactly as for 1x (2x only adds source detail; the Disc's limits are unchanged). Make 2x templates with
`U2_REG=elements_2x.json python3 u2tpl.py DIR` (the 2x layers are PNGs, not a PSD: a layered PSD that size needs over 2 GB of RAM to write).
Run `make_2x.py` after any change to `elements.json`; `check_registry.py` fails if it is stale.
