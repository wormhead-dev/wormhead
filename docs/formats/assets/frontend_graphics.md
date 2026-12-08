# Front-end graphics: BMP pictures, .pal palettes, bitmap fonts, numbered frames

How WA.exe 3.8.1's front end reads its pictures, palettes and fonts.
`wh-assets` follows it in `wh/assets/pictures/bmp.hh`,
`wh/assets/pictures/palette_file.hh`, `wh/assets/text/frontend_font.hh` and
`wh/assets/pictures/frontend_frames.hh` (section 10). The match's HUD fonts
are another format (`wh/assets/text/font.hh`).

## 1. Summary

- The front end runs at a fixed 640x480: the display is set to that size and
  the window moved to (0, 0, 640, 480). Files are opened by relative path
  (`Graphics\...`) from the game folder; no archive, no search path.
- **`graphics\_super` (Fonts, x240, x720, x960) is never read by WA.exe
  3.8.1**: no name in it reaches that folder (`_super`, `x240`, `x720`,
  `x960`, UTF-16 too). x240 holds half-size, x720 1.5x and x960 2x copies of
  the menus' pictures; they belong to another build.
- Two BMP readers, both producing raw 8-bit palette indices:
  1. **Windows**: `LoadImageA(.., LR_LOADFROMFILE|LR_CREATEDIBSECTION)` and
     `GetObjectA`, used for fonts, frame sheets, strips, picture controls and
     buttons. The colour table is ignored.
  2. **WA's own decoder**: 1/4/8-bit, raw or RLE, used for the backdrop, the
     scroll arrows, the intro, numbered frame folders, two-state pictures and
     button borders. Its colour table is used only when the caller asks for a
     remap to a palette (weighted nearest colour, section 3.3).
- `.pal` is a RIFF `PAL ` file, but WA reads **256 PALETTEENTRYs from fixed
  file offset 24** without parsing anything (section 4).
- Front-end fonts: 13 fonts from vertical glyph-strip BMPs (section 6): one
  `cell`-row band per charset entry, ink box found by scanning for non-zero
  pixels, `advance = inkWidth + spacing`, spaces `cell/4`. Glyph ink uses
  indices 0xFC..0xFF, recoloured through a 16-entry ramp when drawn.
- `.seq` folders are numbered frames `%.6d.bmp` read for a FIXED count given
  by the caller (no directory scan; one missing frame fails the set). The ten
  `Grafitti*.seq` folders WA opens belong to the map editor (not followed
  further).

## 2. What the front end loads, and how

- A font, a frame sheet or a strip: the Windows reader into a packed 8-bit
  picture (3.1), then sliced (sections 6 and 7).
- A picture control or a button: the Windows reader straight into a surface
  (3.1), colour key 0. A button's own pictures can also come from WA.exe's
  bitmap resources, which are not files.
- The backdrop, the scroll arrows, the intro, the numbered folders, the
  two-state pictures and the button borders: WA's decoder (3.2), then the
  optional remap (3.3).
- A palette: section 4; the screen fades to it.
- `graphics\Font.bmp` is only checked to exist (3.4).
- A font measures text by summing advances (6.2), and list controls jump to
  tab stops (6.6).
- The Wormnet animation: 32 frames
  `graphics\ServerLobby\WormnetFrames\%.06d.bmp` from 1 (section 7).

## 3. BMP readers

### 3.1 Windows reader (LoadImageA)

Into a packed picture (fonts, sheets, strips):
1. `LoadImageA(WA.exe's module, name, IMAGE_BITMAP, 0, 0,
   LR_LOADFROMFILE|LR_CREATEDIBSECTION)`.
2. It fails when the handle is null, `GetObjectA` for a `DIBSECTION`
   returns 0, `bmBitsPixel != 8` or `bmBits == NULL`.
3. The picture's height is bmHeight (stored before any sign handling), its
   width bmWidth, and its pixels a buffer of `bmWidth * bmHeight` bytes; a
   failed allocation fails.
4. bmHeight >= 0: the rows are read from the last one up, with a stride of
   `(bmWidth+3) & ~3`; else the rows run forward and the count is negated.
   Each row copies `width` bytes into the packed buffer. WA.exe never reads
   the colour table, but Windows has: the DIB section LoadImageA builds takes
   each pixel by its colour, so a pixel becomes the first table entry with
   its red, green and blue (the fourth byte does not count). Measured with
   LoadImageA on all 2870 8-bit files of the game (496 have a colour twice);
   a pixel past a short table maps by no rule found, so `wh-assets` refuses it
   (`PIXEL_PAST_COLOUR_TABLE`).
5. The bitmap is deleted unless the caller asked for the handle.

Consequences: only 8-bit files load; indices are raw; a top-down file either
appears flipped (if `GetObjectA` reports a positive bmHeight for a top-down
DIB section) or fails the allocation (`w * negative`), which is not settled.
The rest of the decoding (header variants, bfOffBits, RLE8 via
LR_CREATEDIBSECTION) is Windows' and is narrowed in `wh-assets` to what every
file of the game uses: BITMAPINFOHEADER-family (40/108/124), 1 plane, 8 bits,
BI_RGB, bottom-up, <= 256 colours, pixels at bfOffBits.

Into a surface (picture controls, buttons): `GetObjectA` for a `BITMAP`, a
surface of bmWidth x bmHeight, then `min((bmWidth+3)&~3, pitch)` bytes per
row, rows bottom-up by the sign of bmHeight, rows of 0 when bmBits is null.
**No bit-depth check**: a 24-bit file shows wrong pixels, a 1-bit file reads
past the DIB (its 8-bit stride is longer than its own). Then colour key 0.
The surface's holder is allocated without a check.

### 3.2 WA's decoder

The surface's old pixels are freed, 8 bits are requested, and the file is
read whole:

- The file is opened for binary reading (failing fails), its size taken by
  seeking to its end; **size 0 fails**; a buffer of that size (failing
  fails) receives what can be read.
- The header:
  1. u16 bfType, 8 bytes skipped, u32 bfOffBits (cursor at 14);
     `bfType != 0x4D42` fails. Then **40 header bytes from offset 14
     whatever biSize says**, into a block allocated without a check.
     `biSize < 40` (unsigned) fails and the block leaks. `biBitCount <= 8`:
     the colour table. Its count is biClrUsed, or `1 << biBitCount` when 0;
     a **0x400-byte block** receives `count` entries from **offset 54** as
     `B,G,R,0xFF` (bytes 0, 1, 2, then 0xFF). Entries past count are left as
     they were; a count above 256 crashes the game; a negative count copies
     nothing. Finally the cursor moves to **bfOffBits** whatever was
     consumed. Nothing is bounds-checked.
  2. A requested depth of 0 becomes 8 or 32 by the file's depth; then the
     pixels get a buffer of `w*h*bpp/8` bytes (the product divided by 8,
     rounding toward zero), and **the allocation is not checked**.
  3. The requested depth must be 8 or 32; then by biBitCount:
     - 1: most significant bit first, each bit becomes **index 0 or 1**,
       not a table lookup; rows padded to 4 bytes.
     - 4: compression 0 is raw (high nibble first, the nibble is the index);
       **any non-zero compression** is RLE4.
     - 8: compression 0 is raw; **any non-zero compression** is RLE8.
       BI_BITFIELDS (3) on an 8-bit file is decoded as RLE8.
     - 24, 32: only for a 32-bit request; with 8 it fails.
     - anything else fails.
  4. On success the picture's depth is the requested one, so the loader's
     own test for 8 bits never fails for a file. Every decode failure is
     the same error.
- Raw 8-bit rows: file row y goes to output row `h-1-y`, `w` bytes, then the
  cursor skips `((w+3)&~3) - w`. The output stride is `w*bpp/8`, no padding.
- RLE8: per file row the destination starts at output row `h-1-y` and only
  advances. `n v` (n>0): fill n; `00 00`: next row; `00 01` **and `00 02`
  (delta)**: stop the whole picture; `00 n` (n>=3): copy n bytes, skip one
  more when n is odd. Nothing is clipped: a run past the row end writes into
  the next row of memory (past the buffer for file row 0); pixels never
  written keep whatever the buffer held.
- RLE4: decodes each row into a scratch of `4*w+28` bytes that is **not
  cleared between rows**, copies its first `w` bytes at `00 00` or `00 01`
  (the latter then stops), returns immediately at `00 02` (row not copied).
  Runs beyond the scratch overflow it.

### 3.3 The optional remap

The picture's rows (`w*bpp/8` bytes each) are copied into the locked
surface. If the caller passed a palette (a block of 256 PALETTEENTRYs):
- identity test over **all 256 entries**: target R,G,B == source bytes
  2,1,0. Entries past the BMP's count are left as they were, so a 255-entry
  file almost never passes and is remapped.
- else for each source entry i: j = the first index with the smallest
  `trunc(|tR-sR| + |tG-sG| * 1.2000000476837158 + |tB-sB| *
  0.800000011920929)` (the two weights are 1.2 and 0.8 as floats, widened
  to doubles; the sum is truncated toward zero; a strict `<` from j=0).
  The whole surface **pitch** is remapped. Duplicate colours in the target
  collapse to the lower index.

Callers with a palette: the scroll arrows, the intro, the team editor's flag
and grave lists, the map editor's borders and water. Everyone else passes
none and the indices are used raw (the backdrop, the numbered folders, the
button borders, custterrain, ...).

### 3.4 Which reader each picture uses (fixed names; there is no table)

WA.exe names 80 pictures by fixed strings; all exist and load:
- **control** (Windows reader into a surface; 57): main menu
  `wgn/multi/net/options/1up`, 1-up menu, network menu, options menu and its
  ext-options pictures, game options
  `reset/secretstar/utilitydrops/HealthDrops/weapondrop`, host/join buttons,
  create-team icons, team-info and mission medals, mission thumbnails, the
  first Wormnet frame, weapon editor secret star.
- **image8** (Windows reader into a packed picture; 10): `Cursor.bmp`, the
  three background particle sheets, server-lobby strips (`ChannelList`,
  `nopadlock`, `nationflags`, `rankstrip`), intro `NukePulse1/2`.
- **wa** (WA's decoder; 13): `backdrop.bmp`, the four scroll arrows,
  `multiplay\custterrain.bmp`, intro
  `team17/MPSlogo/back/title/title2/title3/Blink`.
- Names built with `%s` or `%d` go through WA's decoder: the two-state
  "On"/"Off" pictures, the numbered folders, and
  `graphics\buttonborders\%d%d.bmp` (no palette).
- `graphics\Font.bmp` is only tested for existence at start-up (missing ->
  the START_FILEMISSING message).

## 4. `.pal` and palettes

File (all 40 of the game's): RIFF form `PAL `, chunk `data` = LOGPALETTE
{u16 palVersion 0x300, u16 count, count x {R,G,B,flags}}, then (in 35 files)
three 32-byte chunks `offl`, `tran`, `unde` (editor metadata). 256-entry
files are 1168 or 1048 bytes; `stars.pal`/`tmp.pal` hold 12 entries,
`GrafittiBin.seq\Palette1.pal` 64 (none of the three is opened by WA).

Reading entries `first..last` of a palette file:
- The file is opened for binary reading; a failure to open reads nothing
  and fails.
- `last > 0xFF` becomes 0xFF (a signed compare). Every front-end read asks
  for entries 0..255, but `water\blue.pal` is read as entries 0x78..0x7F
  only.
- The read starts at offset `24 + 4*first` and takes `(last-first+1)*4`
  bytes into entries `first..last`; the range read is kept beside the
  entries. **No RIFF check, no count check**: a short file leaves the
  caller's bytes (a screen clears its block first and ignores the result: a
  missing palette shows black). With a 12-entry file the bytes after the
  colours (the `offl` chunk) become entries 12..41.
- Entries are PALETTEENTRY (R,G,B,flags); every flag in the game's files is
  0.

Applying: a screen fades to the palette it brings or, without one, to
`guistarsbluegrad.pal` read into a cleared block; the fade ends with all
1024 bytes in the display's palette. WA reserves no entries itself;
pictures must already be drawn in the screen palette's indices (the table
of `MainMenu\1up.bmp` equals `palettes\mainmenu.pal` exactly). The text ink
entries are 0xFC..0xFF (section 6.5).

Screen palettes by name (all `graphics\palettes\` unless noted):
guistarsbluegrad (the default, and at start-up), MainMenu, 1UpPalette,
netmenu, HostJoin, optionsmenu, gameoptions, createteam, MissionStart,
weaponpalette, MapEditor, `graphics\teaminfo\palette.pal`,
`graphics\ServerLobby\flagsandwormnet.pal`, intro
`Graphics\Intro\SplashPalette/team17/mps.pal`, `graphics\water\blue.pal`.

## 5. Fonts: where and what

At start-up, after the colour ramp, the front end builds 13 fonts from
`Graphics\` (no resolution folder):

| # | File | cell | alloc | charset | spacing | all codes |
|---|---|---|---|---|---|---|
| 0 | StdFont2.bmp | 17 (0x11) | 4 | master | 1 | yes |
| 1 | MedFont2.bmp | 25 | 4 | master | 1 | yes |
| 2 | BigFont2.bmp | 33 | 4 | master | 1 | yes |
| 3 | SmlFont2.bmp | 12 | 8 | master | 1 | yes |
| 4 | Numbers.bmp | 28 | 4 | digits | 1 | no |
| 5 | Numbers.bmp | 28 | 4 | digits | 1 | no |
| 6 | NumbersPlain.bmp | 21 | 4 | digits | 0 | no |
| 7 | NumbersOnBlue.bmp | 24 | 4 | digits | 0 | no |
| 8 | NumSmall.bmp | 14 | 4 | digits | 1 | no |
| 9 | NumSmallPlain.bmp | 11 | 4 | digits | 0 | no |
| 10 | NumSmallOnBlue.bmp | 12 | 4 | digits | 0 | no |
| 11 | NumbersMapEd.bmp | 21 | 4 | digits | 0 | no |
| 12 | NumbersWeapEd.bmp | 23 | 4 | digits | 0 | no |

A text sprite names its font by this index. `alloc` is a surface-memory
hint for the glyphs' surfaces (8 falls back to 4); it does not change
pixels. The "Numbers" fonts are 10-band digit pictures drawn in many palette
colours, not just the ink ramp.

Charsets:
- master, 220 bytes:
  `A..Z a..z 0..9` then `` `!@#$%^&*()-_=+[{]};:'"\|,<.>/? `` then
  `A3 7E 9F`, `C0..FF`, `BF A1`, `80..94`, `96..9E`, `A2`, `A5..B8`, **`0A`**,
  `B9..BE`. Missing: 0x00..0x09, 0x0B..0x1F, 0x20, 0x7F, 0x95, 0xA0, 0xA4.
  The sheets have 221 bands: band 213 (LF) is a return-arrow glyph, band 220
  (the "not in charset" band, section 6.1) an empty box.
- digits: "0123456789".

Failure: a missing or non-8-bit sheet, a null pixel buffer or a glyph
surface that cannot be allocated fails the font, and with it the start-up:
WA.exe shows `START_GRAPHICS_LOAD_ERROR` / `GRAPHICS_INIT_ERROR` and quits;
the front end does not start.

## 6. Building a font

A font keeps its cell height, its spacing, whether it takes all codes, its
file's name, a record for each of the 256 codes, the height of its tallest
glyph and its average advance. A code's record has a glyph surface, a
"transparent" flag, an advance, a top, and whether it has a glyph.

### 6.1 The steps

1. Read the sheet with the Windows reader (3.1); a failure fails the font.
   Keep the name, the cell, the spacing and "all codes". A null pixel
   buffer fails the font. W is the sheet's width (also its row stride), H
   its height.
2. minTop = cell, maxBottom = 0, count = 0, total = 0.
3. For each code 0..255:
   1. The record has no glyph and an advance of 0. Its top is **not**
      reset.
   2. Code 0x20 or 0xA0: the advance is `cell / 4` (rounded toward zero);
      count it, add it to total, next code.
   3. Code 0x0D or 0x0B: next code.
   4. idx = the code's position in the charset, else the charset's length
      (code 0 always gets the length, since the terminating NUL never
      matches).
   5. Without "all codes", a code not in the charset is skipped.
   6. The band starts at row `idx * cell`; if `bandTop + cell > H` (signed)
      the code is skipped.
   7. The record has a glyph. In the band: top = the first row with a
      non-zero byte in the W columns, else cell; bottom = the last such row,
      else -1; left = the first column with a non-zero byte in the band's
      rows, else W; right = the last such column, else -1.
   8. The record's top is top; inkW = right + 1 - left, inkH = bottom + 1 -
      top; the advance is inkW + spacing.
   9. A glyph surface of inkW x inkH is allocated (a failure fails the
      font), the rectangle {left, bandTop+top, right+1, bandTop+bottom+1}
      copied into it, the record marked transparent and the surface given
      colour key 0.
   10. minTop = min(minTop, top); maxBottom = max(maxBottom, bottom + 1);
       count it and add the advance to total.
4. The average advance is total / count (rounded toward zero; count >= 2).
5. The tallest glyph's height is maxBottom - minTop + 1.
6. For p in 0 .. the charset's length - 1: the top of **code p** (not of
   the charset's p-th character) is lowered by minTop.
7. The sheet's pixels are freed.

Rules worth naming:
- **Fallback band**: with "all codes", every code not in the charset (except
  the two spaces, CR, VT) gets band `strlen(charset)` = 220 (the box glyph):
  0x00..0x09, 0x0C, 0x0E..0x1F, 0x7F, 0x95, 0xA4 (32 codes).
- **LF is a glyph** (band 213) because 0x0A is in the master charset.
- Bands past the sheet are silently skipped (no glyph, advance 0).
- The ink box drops the left bearing: glyphs are drawn at the pen position
  and advance by ink width + spacing; there is no kerning.
- **Tops are normalised by code**, not by the charset's characters (step 6).
  For the text fonts minTop is 0 (no effect). For the digit fonts with
  minTop 1 (Numbers x2, NumbersPlain, NumbersOnBlue, NumbersMapEd,
  NumbersWeapEd) codes 0..9 get top -1 and **the digits keep their
  un-normalised tops**.
- The tallest glyph's height is one more than the tallest ink extent.
- A blank band for a used code (no ink) gives an ink box of `-W x -cell`;
  the surface is allocated `W*cell` and the copy then takes `-W` bytes per
  row -> crash. No band of the game's sheets is blank.

### 6.2 Measuring

Every measure sums the advances over the bytes up to the NUL (a list's
measure takes its widest line). A code without a glyph adds its advance,
which is 0 except for the spaces. Text sprites are
`w = (sum-1 > 0 ? sum-1 : 0) + 1` wide and the tallest glyph's height + 1
tall, in colour 3 unless asked otherwise.

### 6.3 Drawing

Drawing text into a sprite clears the sprite to 0, then for each byte of
the string: if its code has a glyph, its surface is drawn at `(pen, top)`
(clipped); `pen += advance` for every byte. Drawing at a point is the same
at `(x + pen, y + top)`. Glyph pixel 0 is transparent (the record's flag is
set, and the copy skips zero sources).

### 6.4 Lost surfaces

If drawing a glyph reports an error (presumably a lost DirectDraw surface;
not verified), the font's surfaces are freed (tops kept) and the font is
built again from its name, cell, spacing and "all codes", with alloc 4 and
the MASTER charset, and the glyph drawn again. For the digit fonts this
rebuild uses the master charset: `A..J` get the digit pictures, `0..9`
(master bands 52..61) fall past the 10-band sheet and disappear; tops of
codes 0..219 are normalised a second time.

### 6.5 Colours

The colour ramp holds 16 groups of 4:

| colour | 0xFC 0xFD 0xFE 0xFF map to |
|---|---|
| 0 | 252 253 254 255 (identity) |
| 1 | 248 249 250 251 |
| 2 | 244 245 246 247 |
| 3 | 240 241 242 243 (text sprites' default) |
| 4 | 236 237 238 239 |
| 5 | 243 242 241 240 |
| 6 | 250 249 248 218 |
| 7..15 | 215, 214, 213, 212, 211, 238, 237, 235, 186 (all four bytes) |

With colour != 0 the draw builds a 256-byte table, zero except
`table[0xFC+k] = ramp[colour][k]`, and draws through it, so only sheet
pixels 0xFC..0xFF are drawn. Drawing into a sprite does this only once the
640x480 display is up (before, a coloured string draws nothing); drawing
at a point has no such test. Text sheets use only 0xFC..0xFF (SmlFont2 only
0xFF), so colour 0 shows the screen palette's own entries 252..255.

After every palette change, the front end can replace bytes 0..2 of colours
7..15 with the nearest screen colours (`3dR^2 + 5dG^2 + 2dB^2`, the first
strict minimum over 256) to 1/4, 2/4, 3/4 of the solid colour, but only
when a switch is on that nothing in 3.8.1 turns on.

### 6.6 Tabs (list controls)

A list control's text width: a TAB jumps to the next tab stop. With 2+ tab
stops it is the first stop greater than x (the last stop if none); with 1
stop s, or none (`s = 8 * average advance`, the only use of the average),
it is `s * (x/s + 1)` (s = 1 if 0). The measure gives the width and the
tallest glyph's height.

## 7. Frame sheets, numbered folders and `.seq`

- A frame sheet: frames are `cellW x cellH` rectangles from
  `(x + i*stepX, y + i*stepY)`; frameCount 0 with cellW set and cellH 0
  slices square cells along the longer side, otherwise frameCount 0 means
  `width / stepX` (divide by zero for 0). Rects are not checked against the
  image. The cursor: `Graphics\Cursor.bmp` 80x16, 16 wide -> 5 frames.
- A strip: frames along the longer side, `longer / cell` of them (cell 0
  divides by zero).
- Numbered folders: `folder + '\'` (unless it ends in one) `+
  sprintf(format, n)`, n = first, first+step, ... for a fixed count. The
  numbered animations step by 1 and fail the whole set, freeing the frames,
  on the first error; another loader adds a step to the number; the Wormnet
  loop is 32 frames from 1. All read frames with WA's decoder, with no
  palette. Known calls: game options `WinsRequired` 7 from 0, `Stockpiling`
  3 from 1, `SuddenDeathModes` 4 from 1 with `%.5d.bmp`,
  `TurnTime`/`WormEnergy` single frames; `multiplay\piesmall` 32 from 2
  step 2; `ServerLobby\WormnetFrames` 32 from 1. A folder's load takes the
  folder, the format, the first number, the count and the surfaces' flags.
- `.seq` folders: the ten `Grafitti*.seq` (counts 18, 10, 20, 14, 1, 21, 9
  from 0, 19, 19, 20) and `mapedmisc\BridgeCount`/`ObjectCount`/
  `piebig`/`piesmall` are the **map editor**; not followed further.
  `hostjoinscreen\bigreadybulb.seq\on_btn.bmp`/`off_btn.bmp` are just two
  button pictures in a folder named `.seq`. `ReadyYN.seq` and
  `GrafittiExit.seq` are never opened.

## 8. Bad input: what WA.exe does, what `wh-assets` reports

| Input | WA.exe | Error |
|---|---|---|
| no `BM` | Windows refuses; WA's decoder fails | NOT_BMP |
| file shorter than 54 bytes | the game reads past the file | TRUNCATED_HEADER |
| biSize < 40 | WA reader fails (header leaked); Windows reads core headers | UNSUPPORTED_HEADER |
| biSize > 40 | WA reader takes colours from offset 54 anyway | none: `colour_table_at_54` is set. The WINDOWS reader refuses 52 and 56 (UNSUPPORTED_HEADER) |
| font/sheet/strip not 8-bit | the Windows reader fails; a font fails the start-up -> START_GRAPHICS_LOAD_ERROR | NOT_8_BIT |
| button/picture-control file not 8-bit | the picture shows wrong pixels or reads past the file | NOT_8_BIT |
| 24/32-bit through WA's decoder | the decode fails | NOT_PALETTED |
| 2/16-bit | the decode fails | UNSUPPORTED_BIT_DEPTH |
| compression != 0 (Windows reader) | Windows' behaviour, not verified | UNSUPPORTED_COMPRESSION |
| compression != 0 and != 1/2 (WA reader) | decoded as RLE | none: `compression_read_as_rle` is set |
| height < 0 | Windows: flip or failed allocation; WA reader: an unchecked failed allocation, then writes through null | TOP_DOWN_UNSUPPORTED |
| width or height 0, width < 0 | allocation of 0 / negative | EMPTY_IMAGE |
| > 256 colours | WA reader overflows its 0x400-byte block | TOO_MANY_COLOURS |
| colour table or pixels past the end | reads past the file's bytes (no bounds checks anywhere) | TRUNCATED_PIXELS |
| RLE run past the row | writes into the next row / past the picture | RLE_RUN_PAST_ROW |
| RLE ends early (`00 01`, delta, row cut) | pixels are left unset | UNWRITTEN_PIXELS |
| pixel index >= colour count, remap requested | shows an unset colour | UNINITIALISED_COLOUR_USED |
| pixel index >= colour count (Windows reader) | Windows maps it by no rule found | PIXEL_PAST_COLOUR_TABLE |
| `.pal` shorter than 24 + 4*256 | short read, caller's bytes kept (black on a screen) | `read_palette_file` returns the entries read; `read_screen_palette` gives SHORT_FILE |
| `.pal` missing | the read fails, ignored -> black palette | the caller's |
| `.pal` range last < first / first < 0 | the read size wraps / the seek fails | BAD_RANGE |
| font sheet width 0 / cell <= 0 | scan loops count down from 0 (2^32 iterations) | EMPTY_SHEET / BAD_CELL_HEIGHT |
| blank band for a used code | negative-size copy -> crash | BLANK_GLYPH |
| missing numbered frame | the set fails, frames freed, error returned | the caller's |

## 9. The game's own files

- `graphics` holds 2885 `.bmp` and 40 `.pal` files.
- BMP headers: **all 2885 are `BM` + BITMAPINFOHEADER (40), BI_RGB,
  bottom-up**, bfOffBits always at the end of the colour table. Of the 8-bit
  files 1455 have a full 256-entry table (biClrUsed 0), 2 have biClrUsed 256,
  **1064 have 255 entries**, 346 have 192 and 3 have 160. 12 files are 1-bit
  and 3 are 24-bit; WA.exe opens none of those 15. 1457 files carry 2 bytes
  after the pixels.
- The Windows reader's rules load the 2870 8-bit files, WA.exe's own reader
  all but the three 24-bit ones. **No picture with a short colour table uses
  an index past it**, so the entries never written never reach a pixel.
- All 80 pictures with fixed names exist and load with their reader (57
  control, 10 image8, 13 wa). Every numbered folder of section 7 has all its
  frames.
- Palettes: every file is RIFF `PAL ` version 0x300; 37 hold 256 entries (35
  with the offl/tran/unde chunks), 3 are short and never opened. All flags
  are 0. The ink entries 0xFC..0xFF of `guistarsbluegrad.pal` are
  (52,52,52), (136,136,136), (206,206,206), (255,255,255).
- Fonts (all 13 build, no blank band, no error):

| Font | sheet | bands | glyphs | advance | avg | tallest glyph | minTop | ink indices |
|---|---|---|---|---|---|---|---|---|
| StdFont2 | 16x3757 | 221 | 252 | 3..17 | 8 | 18 | 0 | 0xFC-0xFF |
| MedFont2 | 24x5525 | 221 | 252 | 5..23 | 12 | 26 | 0 | 0xFC-0xFF |
| BigFont2 | 32x7293 | 221 | 252 | 5..31 | 15 | 34 | 0 | 0xFC-0xFF |
| SmlFont2 | 12x2652 | 221 | 252 | 2..11 | 5 | 13 | 0 | 0xFF |
| Numbers (x2) | 28x280 | 10 | 10 | 13..18 | 14 | 28 | 1 | 64 indices |
| NumbersPlain | 21x210 | 10 | 10 | 9..13 | 10 | 20 | 1 | 31 indices |
| NumbersOnBlue | 24x240 | 10 | 10 | 11..15 | 11 | 24 | 1 | 47 indices |
| NumSmall | 14x140 | 10 | 10 | 7..10 | 7 | 15 | 0 | 49 indices |
| NumSmallPlain | 11x110 | 10 | 10 | 5..7 | 5 | 11 | 0 | 26 indices |
| NumSmallOnBlue | 12x120 | 10 | 10 | 6..8 | 6 | 13 | 0 | 31 indices |
| NumbersMapEd | 21x210 | 10 | 10 | 9..13 | 10 | 20 | 1 | 21 indices |
| NumbersWeapEd | 23x230 | 10 | 10 | 10..14 | 11 | 22 | 1 | 22 indices |

  252 glyphs = 256 codes - 2 spaces - CR - VT; 32 codes use the fallback
  band 220.
- Sheets that look like fonts and are never opened: `stdfont/medfont/bigfont/
  smlfont.bmp` (older sheets of 160 bands), `Font.bmp` (only checked to
  exist) and the sheets under `_super\Fonts`.
- Remap: `MainMenu\1up.bmp` against `mainmenu.pal` passes the identity test
  (its table is the screen palette); `MapedMisc\SoilBorder.bmp` against
  `mapeditor.pal` remaps, and 1 of its 18 used indices moves.

## 10. In wh-assets

- `wh/assets/pictures/bmp.hh`: `read_bmp` with `BmpReader::WINDOWS` (section
  3.1) or `BmpReader::WA` (3.2) gives the picture's palette indices, top row
  first, and its colour table, or the `BmpError` of section 8. `remap_table`
  and `remap_pixels` are the remap of 3.3.
- `wh/assets/pictures/palette_file.hh`: `read_palette_file` is section 4's read,
  short reads included; `read_screen_palette` wants all 256 colours.
- `wh/assets/text/frontend_font.hh`: `frontend_fonts` is the table of section 5,
  `build_game_font` is 6.1, and a `GameFont` measures and lays out text
  (6.2, 6.3, 6.6). `text_colour_ramp` and `text_colour_table` are 6.5.
- `wh/assets/pictures/frontend_frames.hh`: `numbered_frame_paths` and
  `strip_frames` (section 7).

The two readers agree on every file of the game, so `BmpReader` only changes
what is accepted at the edges. A font does not depend on a palette: its
pixels are palette indices and the screen palette decides their colours. The
tests are in `tests/assets/`.

## 11. Not verified

- Windows' own decoding for `LoadImageA(LR_LOADFROMFILE|LR_CREATEDIBSECTION)`:
  BITMAPCOREHEADER and 52/56-byte headers, RLE8/RLE4 files, bfOffBits = 0,
  and above all whether `GetObjectA` reports a negative bmHeight for a
  top-down DIB section (WA.exe flips the picture if it does not).
  `wh-assets` refuses all of these.
- Whether a lower float precision (DirectX may set 24-bit) changes a remap tie;
  `remap_table` computes in doubles.
- Whether anything turns on the shading of colours 7..15 (6.5); if nothing
  does, it never runs.
- The error a glyph draw reports and when it occurs (section 6.4).
- Which palette the scroll arrows' and the intro's loads pass as the remap
  target.
- The intro's lettered pictures (`a1.bmp, r.bmp, ...` in `Graphics\Intro\`),
  the host screen's ally and handicap pictures, and `padlock.bmp`: which
  reader they use.
- How the background particle sheets (`stars/spanner/chalk.bmp`, 24x3096)
  are sliced.
- Whether the game options' `TurnTime`/`WormEnergy` single-frame loads are
  later reloaded with other numbers (only the first load was followed).
