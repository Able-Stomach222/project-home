<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 the project HOME authors -->
# Theme elements (generated from elements.json; do not edit)

Format version 3. Draw each piece at 2x its size on the template sheet (a few small pieces are bigger on the sheet: their label says so; the builder shrinks them).

| Piece | Group | Device size | File | Status | Notes |
|---|---|---|---|---|---|
| Background picture (`bg`) | Backgrounds and art | 180x180 | `bg.u2i` | live | Fills the whole screen behind everything (replaces the cover glow). Drawn at 180x180, shown at 2x. |
| Preview picture (`preview`) | Backgrounds and art | 192x192 | `preview.jpg` | live | The picture shown on the Themes page. Any art you like, square. |
| Song art shape (`mask_song`) | Backgrounds and art | 64x64 | `mask_song.u2i` | live | White shows the picture, black (or transparent) cuts it away. Replaces the rounded corners. |
| Album art shape (`mask_album`) | Backgrounds and art | 64x64 | `mask_album.u2i` | live | White shows the picture, black (or transparent) cuts it away. Replaces the rounded corners. |
| Artist art shape (`mask_artist`) | Backgrounds and art | 64x64 | `mask_artist.u2i` | live | White shows the picture, black (or transparent) cuts it away. Replaces the rounded corners. |
| Random album cover art (`rndart`) | Backgrounds and art | 100x100 | `icons/rndart_100.u2i` | live | The picture on the "Random album" card in the album flow. Exactly 100x100 px, full colour; it is turned in 3D with the other covers. |
| Menu selector (`menusel`) | Menu | 279x48 (corners 18) | `icons/nine_menusel.u2i` | live | The highlighted row in the main menu. Draw it at its real size; the corners (18 px) stay, the middle stretches. |
| Menu row (not selected) (`menurow`) | Menu | 254x38 (corners 12) | `icons/nine_menurow.u2i` | live | Behind each unselected row of the menu and Genres. |
| Menu: Home glyph (outline) (`home`) | Menu | 24x20 | `icons/home_24.u2i` | live | The house beside Home when it is off-centre. Exactly 24x20 px. A picture with any magenta is tinted as a whole in the text colour and flips dark inside the selector. |
| Menu: Home glyph (filled) (`homef`) | Menu | 24x20 | `icons/homef_24.u2i` | live | The house as it reaches the selector (fades in over the outline). Exactly 24x20 px. Same tinting. |
| Now Playing pill (`mini`) | Menu | 194x42 (corners 16) | `icons/nine_mini.u2i` | live | The pill at the bottom of the menu. Draw it at its real size; the corners (16 px) stay, the middle stretches. |
| Now Playing pill: skip button (`miniskip`) | Menu | 33x33 | `icons/miniskip_33.u2i` | live | The round skip button at the right end of the Now Playing pill (menu bottom, Genres). Disc and glyph in one picture, exactly 33 px. Cutout (format 3): magenta (255,0,255) areas take the text colour; drawn colours stay as drawn; transparent = see-through. |
| Play button (`play`) | Now Playing | 88x88 | `icons/play_88.u2i` | live | The button as one picture, exactly 88 px. Cutout (format 3): magenta (255,0,255) areas take the text colour (like Previous/Next); drawn colours stay as drawn; transparent = see-through. A darker magenta darkens the fill. White, grey and black are ordinary colours. Draw a coloured disc behind a white glyph if you want a button. |
| Pause button (`pause`) | Now Playing | 88x88 | `icons/pause_88.u2i` | live | The button as one picture, exactly 88 px. Cutout (format 3): magenta (255,0,255) areas take the text colour (like Previous/Next); drawn colours stay as drawn; transparent = see-through. A darker magenta darkens the fill. White, grey and black are ordinary colours. Draw a coloured disc behind a white glyph if you want a button. |
| Previous button (`prev`) | Now Playing | 64x64 | `icons/prev_64.u2i` | live | Disc and glyph in one picture, exactly 64 px. Cutout (format 3): magenta (255,0,255) areas take the text colour; drawn colours stay as drawn; transparent = see-through. |
| Next button (`next`) | Now Playing | 64x64 | `icons/next_64.u2i` | live | Disc and glyph in one picture, exactly 64 px. Cutout (format 3): magenta (255,0,255) areas take the text colour; drawn colours stay as drawn; transparent = see-through. |
| Clock pill (`clockpill`) | Now Playing | 100x34 (corners 16) | `icons/nine_clockpill.u2i` | live | The dark pill with the clock and battery at the top of Now Playing. |
| Battery cutout (`battery`) | Now Playing | 36x16 | `icons/battery_36.u2i` | live | ONE flat picture, 36x16. Magenta (255,0,255) = the area the player fills with the charge (left to right; darker magenta darkens it). Any other colour (white, grey, black too) = shown exactly as drawn. Transparent = nothing. The Disc bends it along the curved island. |
| Now Playing info box (`npbox`) | Now Playing | 184x131 (corners 16) | `icons/nine_npbox.u2i` | live | The box holding the title and artist. Draw it at its real size; the corners (16 px) stay, the middle stretches. |
| Rim ring dot (`rimknob`) | Now Playing | 14x14 | `icons/rimknob_14.u2i` | live | The dot that rides the progress ring. Exactly 14x14 px; it grows while you drag it. Magenta takes the text colour. |
| Rim letter bubble (`bubble`) | Now Playing | 46x40 (corners 12) | `icons/nine_bubble.u2i` | live | The bubble that shows the letter while you scrub the rim. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Tab (selected) (`tabon`) | Library | 75x26 (corners 12) | `icons/nine_tabon.u2i` | live | Albums / Artists / Genres tabs. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Tab (`taboff`) | Library | 75x26 (corners 12) | `icons/nine_taboff.u2i` | live | Unselected tab. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Speed Dial album bar (`albbar`) | Library | 89x22 (corners 6) | `icons/nine_albbar.u2i` | live | The dark bar under a Speed Dial album. Draw it at its real size; the corners (6 px) stay, the middle stretches. |
| Speed Dial ALBUM tag (`albtag`) | Library | 43x13 (corners 6) | `icons/nine_albtag.u2i` | live | The small ALBUM tag. Draw it at its real size; the corners (6 px) stay, the middle stretches. |
| Speed Dial tile frame (`dialframe`) | Library | 89x89 (corners 12) | `icons/nine_dialframe.u2i` | live | A frame over each Speed Dial tile. Leave the middle transparent so the cover shows. |
| Speed Dial dot: current page (`dialdoton`) | Library | 12x12 | `icons/dialdoton_12.u2i` | live | The page marker under the Speed Dial for the page you are on. Exactly 12 px. Falls back to the Dot: current picture. |
| Speed Dial dot: other pages (`dialdotoff`) | Library | 12x12 | `icons/dialdotoff_12.u2i` | live | The page marker under the Speed Dial for the other pages. Exactly 12 px. Falls back to the Dot: other picture. |
| Play / Shuffle button (`pbtn`) | Album and artist pages | 86x40 (corners 16) | `icons/nine_pbtn.u2i` | live | The pill behind Shuffle and Play on album and artist pages. Draw it at its real size; the corners (16 px) stay, the middle stretches. |
| Shuffle glyph (`shuffle`) | Album and artist pages | 22x22 | `icons/shuffle_22.u2i` | live | The crossed arrows on the Shuffle button. Exactly 22 px. A picture with any magenta is tinted as a whole in the button's ink colour. |
| Play glyph (small) (`playsm`) | Album and artist pages | 23x23 | `icons/playsm_23.u2i` | live | The triangle on the album / artist Play button. Exactly 23 px. A picture with any magenta is tinted as a whole in the button's ink colour. |
| Three dots button (`dotsbtn`) | Album and artist pages | 40x40 | `icons/dotsbtn_40.u2i` | live | The round button behind the "..." on the album page, drawn behind the symbol. Exactly 40 px. |
| Three dots symbol (`dots`) | Album and artist pages | 19x19 | `icons/dots_19.u2i` | live | The "..." symbol on song rows and the album page. Exactly 19 px. A picture with any magenta is tinted as a whole. |
| Queue row card (`qrow`) | Queue | 310x68 (corners 12) | `icons/nine_qrow.u2i` | live | Behind every song in the queue. Draw it at its real size; corners (12 px) stay, the middle stretches. |
| Queue row card (now playing) (`qrowon`) | Queue | 310x68 (corners 12) | `icons/nine_qrowon.u2i` | live | Behind the song that is playing in the queue; fades in over the normal row card. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Queue grab bar (`qgrab`) | Queue | 40x6 (corners 2) | `icons/nine_qgrab.u2i` | live | The small bar at the top of the queue you pull down to close it. |
| Queue drag handle (two bars) (`qgrip`) | Queue | 19x14 | `icons/qgrip_19.u2i` | live | The two bars at the right of every queue row; drag them to reorder. Exactly 19x14 px. Magenta takes the muted colour. |
| Play next (swipe / menu) (`qnext`) | Queue | 22x22 | `icons/qnext_22.u2i` | live | The Play next glyph on the swipe-right row action. Exactly 22 px. Magenta = tinted as a whole. |
| Add to queue (swipe / menu) (`qend`) | Queue | 22x22 | `icons/qend_22.u2i` | live | The Add to queue glyph on the swipe-left row action. Exactly 22 px. Magenta = tinted as a whole. |
| Delete / remove (`trash`) | Queue | 22x22 | `icons/trash_22.u2i` | live | The Delete glyph on swipe-to-remove (queue, suggestions, mini player). Exactly 22 px. Magenta = tinted as a whole. |
| Queue chip (selected) (`chipon`) | Queue | 121x29 (corners 12) | `icons/nine_chipon.u2i` | live | AUTO / RANDOM / ARTIST, selected. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Queue chip (`chipoff`) | Queue | 121x29 (corners 12) | `icons/nine_chipoff.u2i` | live | AUTO / RANDOM / ARTIST. Draw it at its real size; the corners (12 px) stay, the middle stretches. |
| Auto Play container (on) (`aptrkon`) | Queue | 51x22 (corners 8) | `icons/nine_aptrkon.u2i` | live | The track of the Auto Play container. Draw it at its real size; the corners (8 px) stay, the middle stretches. |
| Auto Play container (off) (`aptrkoff`) | Queue | 51x22 (corners 8) | `icons/nine_aptrkoff.u2i` | live | The track of the Auto Play container. Draw it at its real size; the corners (8 px) stay, the middle stretches. |
| Auto Play knob (on) (`apknobon`) | Queue | 18x18 | `icons/apknobon_18.u2i` | live | Disc and glyph in one picture, exactly 18 px. |
| Auto Play knob (off) (`apknoboff`) | Queue | 18x18 | `icons/apknoboff_18.u2i` | live | Disc and glyph in one picture, exactly 18 px. |
| USB DAC button (on) (`usbon`) | USB DAC | 108x108 | `icons/usbon_108.u2i` | live | Disc and glyph in one picture, exactly 108 px. Cutout (format 3): magenta (255,0,255) areas take the second accent colour; drawn colours stay as drawn; transparent = see-through. |
| USB DAC button (off) (`usboff`) | USB DAC | 108x108 | `icons/usboff_108.u2i` | live | Disc and glyph in one picture, exactly 108 px. Cutout (format 3): magenta (255,0,255) areas take the muted colour; drawn colours stay as drawn; transparent = see-through. |
| All sources chip (`usbchip`) | USB DAC | 130x31 (corners 15) | `icons/nine_usbchip.u2i` | live | The pill under the USB button. |
| Popup button (Cancel) (`poprow`) | Popups and messages | 115x45 (corners 16) | `icons/nine_poprow.u2i` | live | The Cancel button in the Clear-queue question. |
| Message toast (`toast`) | Popups and messages | 166x32 (corners 10) | `icons/nine_toast.u2i` | live | The short message that appears near the bottom. |
| Error toast (`toast_big`) | Popups and messages | 173x55 (corners 14) | `icons/nine_toast_big.u2i` | live | The longer message that names a file and a number when a theme is refused. |
| Undo button (`revbtn`) | Popups and messages | 43x43 | `icons/revbtn_43.u2i` | live | The round undo button that appears after a theme change. |
| Lock: swipe-down chevron (`lockchev`) | Lock screen | 14x7 | `icons/lockchev_14.u2i` | live | Three of these fade down the right edge of the lock screen; exactly 14x7 px. |
| Lock: unlock hint (`lockhint`) | Lock screen | 164x30 | `icons/lockhint_164.u2i` | live | Shown when the lock screen is tapped or swiped; replaces the stock "Swipe down to unlock" words. Draw the words yourself, in any language. Exactly 164x30 px. |
| Dot: current (`doton`) | Indicator Dots | 16x16 | `icons/doton_16.u2i` | live | Disc and glyph in one picture, exactly 16 px. |
| Dot: other (`dotoff`) | Indicator Dots | 16x16 | `icons/dotoff_16.u2i` | live | Disc and glyph in one picture, exactly 16 px. |
| Menu / lists backdrop (`bg_menu`) | Screens | 360x360 | `bg_menu.u2i` | live | The menu and sub-lists (Music, Settings…) sit on this. Falls back to the plain background picture. Drawn at the Disc's own 360x360. |
| Browse backdrop (`bg_genres`) | Screens | 360x360 | `bg_genres.u2i` | live | Genres, albums, artists lists. Drawn at the Disc's own 360x360. |
| Queue backdrop (`bg_queue`) | Screens | 360x360 | `bg_queue.u2i` | live | The Playing next screen. Drawn at the Disc's own 360x360. |
| USB backdrop (`bg_usb`) | Screens | 360x360 | `bg_usb.u2i` | live | The USB DAC screen. Drawn at the Disc's own 360x360. |
| Now Playing backdrop (`bg_now`) | Screens | 360x360 | `bg_now.u2i` | live | Behind the cover; only visible where the cover or its shape leaves room. Drawn at the Disc's own 360x360. |
| Lock backdrop (`bg_lock`) | Screens | 360x360 | `bg_lock.u2i` | live | The lock screen, behind the cover. Drawn at the Disc's own 360x360. |
| Home backdrop (`bg_home`) | Screens | 360x360 | `bg_home.u2i` | coming | The Home wheel. Drawn at the Disc's own 360x360. |
| Speed Dial backdrop (`bg_dial`) | Screens | 360x360 | `bg_dial.u2i` | coming | Speed Dial. Drawn at the Disc's own 360x360. |

## Limits

- Whole theme: 4608 KB; any file: 300 KB (atlas.u2i: 416 KB); 24 files in the folder; 64 in icons/.
