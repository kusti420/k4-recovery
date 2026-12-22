# Recovery themes

A theme changes how the recovery looks. It never changes what it does: every
theme has the same actions, reachable by touch and by keys, the same Activity
information (state, percent, current step, ADB, console), and keeps the camera
hole clear.

There are 20 themes. **Default** is the original design. It is built in and
needs no files. The other 19 are in `themes/<id>/`.

## Pick a theme on the phone

Go to **Settings → Theme**. The picker is a 2-column gallery of thumbnails,
drawn in the current theme. Tap a thumbnail (or move to it with the volume
keys and press power) to preview that theme full screen, its own home, with an
Apply / Cancel bar at the foot. Apply keeps it; Cancel or back returns to the
gallery and restores the theme you had.

The choice is saved in `/cache/k4recovery/theme` as one line, the theme id. It
survives Android and recovery boots without access to `/data`. Pick **Default**
to return to the original design. A saved choice takes priority over the
image default. Without a usable choice, public images use **Default** and
images built with the private theme option use `brutalist-type`.

If a theme does not load (missing file, bad value, wrong image size), recovery
keeps the previous theme, or the default at boot, and writes the reason to the
recovery log. The first full redraw after a theme loads (at boot, from the
picker or from a settings page) is timed. A theme that takes longer than 60 ms
on the phone falls back to the default.

Other code can use the same calls: `ThemeList()`, `ApplyTheme(id)` and
`CurrentTheme()` in `screen_ui.h`. They are also virtual methods on
`RecoveryUI`.

## What a theme is

A theme is a folder:

```
themes/<id>/
  theme.conf      required: key = value lines
  font.png        optional: bitmap font (minui format)
  title.png       optional: pre-rendered title strip
  home.png        optional: full home backdrop, 1080x2400
  home_sel.png    optional: the same with every action drawn selected
  page.png        optional: backdrop of sub pages, 1080x2400
```

The id is the folder name: letters, digits, `-` and `_` only.

Recovery looks for themes in two places, in this order:

1. `/cache/k4recovery/themes/<id>/`: themes you add yourself, no rebuild needed.
2. `/system/etc/recovery-themes/<id>/`: themes built into the recovery image.

### theme.conf format

- One `key = value` per line. Spaces around `=` are ignored.
- Lines starting with `#` are comments.
- Colours are `#rrggbb`.
- Numbers are whole pixels on the 1080x2400 screen.
- Rectangles are `x,y,w,h`.
- Switches are `on` or `off`.
- An unknown key or a bad value is an error, and the theme does not load.
- Keys starting with `art.` are for the PC asset builder only. The phone
  ignores them.

### General

| key | meaning | default |
|---|---|---|
| `name` | name shown in the picker (max 40 characters) | the id |
| `layout` | home layout preset (see below) | `grid-tiles` |
| `activity` | Activity panel preset (see below) | `card` |
| `install` | install page centrepiece: `ring`, `steps`, `big`, `sheet` | `ring` |
| `backdrop` | `solid` (bg), `gradient` (bg to bg2, top to bottom) or `image` (needs `home_image`) | `gradient` |
| `select` | how the selected action shows: `glow`, `rim`, `bar` or `sprite` (copies the item from `home_sel_image`) | `glow` |
| `title_text`, `subtitle_text` | header text when there is no title image | `Recovery`, none |
| `idle_prompt` | `slab` Activity while idle: this prompt (up to 20 characters) in place of the big state word | none |

### Palette

| key | used for |
|---|---|
| `bg`, `bg2` | page background (`bg2` is the bottom of the gradient) |
| `surface`, `surface2` | cards and rows (top and bottom of their gradient) |
| `rim` | card borders, rules, unlit parts |
| `ink` | main text, selected text |
| `text` | normal text, menu rows |
| `mute` | secondary text: details, hints |
| `accent`, `accent2` | selection, progress, headings |
| `ok`, `warn`, `danger`, `idle` | done, warning, error, idle states |
| `sel`, `sel2` | selected card (derived from `surface` + `accent` if unset) |
| `press`, `press2` | card during a long press (from `ok`) |
| `dsel`, `dsel2`, `dpress`, `dpress2` | destructive rows (format, wipe), selected or pressed (from `danger`) |
| `act`, `act2` | Activity panel body (from `surface`) |
| `track`, `track2` | empty part of progress bars |
| `hero_disc`, `hero_inner`, `hero_off` | install ring: disc, centre, unlit beads |

When you set `surface`, every derived colour that you leave unset is computed
from your palette, not taken from the default theme.

### Shape

| key | meaning | default |
|---|---|---|
| `radius` | corner radius of cards and buttons (0 = square) | 28 |
| `act_radius` | corner radius of the Activity panel | 40 |
| `rim_width` | border width of cards, 0 for none | 1 |
| `shadow` | short drop shadow under cards | on |
| `glow` | halo around the selected card (small, blended) | on |
| `highlight` | thin light line on card tops (default theme) | on |
| `fish` | the animated fish in the status bar | on |
| `big_dots` | the big percent on the install page is made of round dots | off |
| `activity_image` | the Activity panel body comes from the backdrop image, for baked looks | off |
| `ring_arc` | `ring` Activity and the install ring draw a continuous arc instead of beads; while idle the hub is copied from `home_sel_image` | off |
| `hazard` | a hazard stripe in accent above the big word of a working poster `slab` | off |
| `bar_segments` | the Activity progress bar as this many opaque blocks (0 = solid, max 40) | 0 |
| `rain_font` | background animation layer (capability, off without it): a 96-cell minui font atlas whose cells `!`..`~` are rain glyphs. Falling streams (theme.h `RainDrops`) are drawn last, only into cells of the finished frame that are bare background with a 12 px margin, so they never touch text or a control. Every rain step is a full frame on both buffers; a full frame over 8 ms while a job runs holds the rain for 3 s | none |
| `rain_fps` | rain steps per second (1..30) | 12 |
| `rain_peak` | rain tail brightness, % of `accent` (the head is brighter) | 45 |
| `ring_digits` | `x,y,w,h` in `home_sel_image` holding 11 equal cells `0123456789%`: the big percent in the ring, on the ring's colour | none |

### Typography

| key | meaning |
|---|---|
| `font` | file name of a bitmap font in the theme folder |
| `title_image` | file name of a title strip, at most 1080x250 |
| `big_font` | optional minui atlas for big type (percent, slab word, install page), spaced by each glyph's ink; glyph width at most 125 |

The font is used for the home screen, the Activity panel, the install page and
the console header. Menu rows on sub pages keep the recovery's menu font, so
their row height and touch rows never change.

A minui font is a grayscale PNG: 96 glyphs (ASCII 0x20 to 0x7f) in one row,
regular text in the top half, bold text in the bottom half. Glyph width is
image width / 96, and glyph height is image height / 2. Every glyph has the
same width.

### Layout

`layout` picks one of ten presets. Each preset is a fixed table of rectangles:
the eight actions (Install, Wipe, Backup, Restore, Mount, Files, Advanced,
Reboot), the Activity panel and the console button. Drawing and touch both use
this one table (`recovery_ui/theme.h`, `HomeGeometry`), so what you see is
exactly what you can tap.

| preset | actions | Activity panel | console button |
|---|---|---|---|
| `grid-tiles` | tile grid (default 2 columns) | card at the bottom | inside the panel |
| `single-list` | full-width rows | below the rows | inside the panel |
| `card-stack` | deck of overlapping cards, each shows a 130 px strip | below the deck | own row |
| `radial` | eight circles around a hub | the hub | own button at the bottom |
| `timeline` | nodes on a vertical rail | below the rail | own row |
| `sheets` | two inset groups of four rows | grouped panel | own row |
| `split-console` | 4-column chips at the top | the lower half: a live console | own row |
| `terminal` | numbered command lines | log tail | own row |
| `hud` | 2-column grid | large framed panel | own button |

You can tune the presets:

| key | meaning |
|---|---|
| `cols` | grid columns (1 to 4) |
| `top` | y of the first action |
| `item_h` | height of one action |
| `gap` | space between actions |
| `margin` | left and right margin |
| `activity_rect` | move the Activity panel: `x,y,w,h` |
| `console_rect` | give the console its own button: `x,y,w,h` |

Without `console_rect`, the presets that put the console inside the panel
place it at the bottom right of the Activity panel.

The phone runs the checks below when it loads a theme (`theme::Validate`), and
so does the host test (`tests/custom/themes.cpp`). If you move something so
that one of them fails, the theme is rejected:

- each action is at least 96x96;
- it lies below the status band (y ≥ 146);
- nothing overlaps;
- a tap in the centre of each target hits that target.

### Keys

Volume up and down move the highlight over the eight actions and the Activity
panel (index 8), in every layout. Power opens the highlighted item. Power while
holding volume up opens the console. The highlight has to be visible in every
theme, and the test fails a theme where selecting an item changes no pixels
inside it.

### Activity presets

`activity` picks how the Activity panel draws. All presets show the state,
the percent (while known), the current step, ADB on or off, and a way to the
console.

| preset | look | moves between full redraws |
|---|---|---|
| `card` | rounded panel: label, percent, bar, step, console button | bar fill or pulse |
| `slab` | full-width block that turns accent while working; big percent in block type | bar |
| `statusbar` | strip that fills from left to right like a progress bar | pulse line |
| `sheet` | bottom sheet with a handle | bar |
| `console-tail` | text: `$ jobs`, ASCII progress bar, step, ADB, then the log tail; in a tall rectangle a split console with a progress header | cursor |
| `ring` | ring of 48 beads: percent while working, battery while idle, with the step and ADB below | spinner beads |

On sub pages, the Activity panel always sits in the same bottom box as in the
default design. There, `statusbar` draws as `slab` and `ring` draws as `card`.

### Install page

| `install` | look |
|---|---|
| `ring` | bead ring with the percent (default design) |
| `steps` | rail of the distinct steps seen in this install, with the newest one running |
| `big` | huge percent in block type (dots with `big_dots`), the step, a 20-segment bar |
| `sheet` | a sheet over the page with a smaller ring |

### Images

`home_image`, `home_sel_image` and `page_image` must be exactly 1080x2400.
Use RGB or 8-bit palette PNGs: minui has no alpha for display images.

- With `home_image`, the phone does not draw the actions. It shows the image
  and draws only the selection and the live Activity panel. So the image must
  carry the actions at the rectangles of the chosen layout.
- With `select = sprite`, the selected action is the same rectangle copied from
  `home_sel_image`. That gives exact selected looks, such as inverted rows or
  filled chamfers.
- Keep the top 146 rows black. The status bar, the fish and the camera hole
  are drawn there.

Anything expensive belongs in these images, never in per-frame drawing: blur,
glow, gradients, scanlines, big type.

## Make assets on a PC

`tools/themes/build.py` writes all generated files from the `art.*` keys of
each theme. It needs Python 3 with Pillow, g++, cairo development files and
fontconfig.

```
tools/themes/build.py              # every theme
tools/themes/build.py my-theme     # one theme
```

It also rewrites `themes/Android.bp`.

| key | output |
|---|---|
| `art.font`, `art.font_size` | `font.png`: atlas of the named family (looked up with `fc-match`), the given cell height in px |
| `art.big_font`, `art.big_font_size`, `art.big_font_cell` | `big.png`: the same for the `big_font` key |
| `art.font_style = dots` | the atlas redrawn as LED dots |
| `art.font_cell` | force the glyph width |
| `art.title`, `art.title_size`, `art.title_font`, `art.title_weight` (`bold` or `regular`), `art.title_color`, `art.title_align` (`left` or `center`), `art.title_y`, `art.title_effect = glow` | `title.png`, a 1080x240 strip on `bg` |
| `art.subtitle`, `art.subtitle_size`, `art.subtitle_font`, `art.subtitle_color` | second line of the title |
| `art.scene` = `crt`, `brutalist`, `stack` or `hud` | `home.png`, `home_sel.png`, `page.png`, with the actions drawn at the layout's rectangles |
| `art.label_font`, `art.label_size`, `art.label_weight`, `art.label_case` (`upper` or `lower`) | action labels in a scene |
| `themes/<id>/art.py` with `scene(b, kv, geo, selected, page)` | the theme's own `home.png`, `home_sel.png`, `page.png` (and no title strip); `b` is the builder module for fonts and helpers |

The builder gets the rectangles from the same C++ table the phone uses (it
runs `tests/custom/themes.cpp --geometry`), so the images always line up with
touch. Use fonts whose licence allows redistribution (OFL), because the atlas
ships with the theme.

You can also draw the PNGs in any editor. Then leave out the `art.*` keys and
follow the image rules above.

## Render and test on a PC

```
THEMES_OUT=/some/dir tests/custom/run.sh
```

This runs all host tests. It first checks every theme PNG for formats minui can
load. Then, for every theme, it writes:

- `home.png`
- `home-selected.png`
- `home-working.png`
- `home-pulse.png`
- `install.png`
- `page.png` (a sub page)
- `console.png`

to `/some/dir/<id>/`. It also prints the cost of each frame:

```
  home            0.84 ms   0.47 Mpx   0.04 Mpx blended   1.67 Mpx blit
```

The budget is the same for every theme. A theme fails when any frame (full
redraw of each page, or an animation frame between redraws) takes **8 ms** or
more on the host, or alpha-blends **200,000 pixels** or more. Software minui
pays for every blended pixel, so translucent panels and halos must be baked
into images. The last line names the worst theme and frame.

To run only some themes:

```
g++ -fno-rtti -O2 -std=c++17 tests/custom/themes.cpp -o /tmp/themes $(pkg-config --cflags --libs cairo)
/tmp/themes /some/dir my-theme
```

## Install a theme on the phone

Without a rebuild, in recovery with ADB:

```
adb -s "$SERIAL" shell 'umask 077 && mkdir -p /cache/k4recovery/themes/my-theme'
adb -s "$SERIAL" push themes/my-theme/. /cache/k4recovery/themes/my-theme/
adb -s "$SERIAL" shell restorecon -R /cache/k4recovery
```

Then pick it in **Settings → Theme**. To build it into the image instead, put
it in `themes/`, run `tools/themes/build.py`, and add `recovery-themes` (or
`recovery-theme-<id>`) to `PRODUCT_PACKAGES`.

## Worked example

A blue theme with a list layout, a status bar Activity and a mono font:

```
# themes/deep-blue/theme.conf
name = Deep blue
layout = single-list
activity = statusbar
install = steps
backdrop = gradient
bg = #000814
bg2 = #001d3d
surface = #0a1a33
rim = #1f3a66
ink = #ffffff
text = #d0e0ff
mute = #7a90b8
accent = #ffc300
accent2 = #ffd60a
radius = 20
select = bar
top = 420
item_h = 150
margin = 40
activity_rect = 0,250,1080,150
console_rect = 40,1900,1000,140
font = font.png
title_image = title.png
art.font = Noto Sans Mono
art.font_size = 44
art.title = Recovery
art.title_size = 90
art.subtitle = my phone
```

Then:

```
tools/themes/build.py deep-blue        # makes font.png and title.png
THEMES_OUT=/tmp/out tests/custom/run.sh
```

Look at `/tmp/out/deep-blue/*.png`, then push the folder to
`/cache/k4recovery/themes/deep-blue/` and pick it.

## The 17 bundled themes

| id | layout / Activity / install | made from |
|---|---|---|
| `terminal-cli` | terminal / console-tail / big | font + title |
| `material-you-pills` | grid / card / ring | font + title |
| `brutalist-type` | single-list / slab / big | scene `brutalist` |
| `retro-crt` | terminal / slab / big | scene `crt` |
| `timeline-stepper` | timeline / card / steps | font + title |
| `dashboard-gauges` | 4-column grid / ring / ring | font + title |
| `card-stack` | card-stack / card / ring | scene `stack` |
| `minimal-mono` | single-list / statusbar / big | font + title |
| `dot-matrix` | grid / slab / big with dots | dot font + title |
| `ios-sheets` | sheets / card / sheet | font + title |
| `bottom-sheet-activity` | 3-column grid / sheet / ring | font + title |
| `split-console` | split-console / console-tail / ring | font + title |
| `radial-menu` | radial / ring / ring | scene `art.py` (ring_arc, ring_digits) |
| `e-ink-paper` | single-list / card / steps (light) | scene `art.py` |
| `industrial-hud` | hud / slab / big | scene `art.py` (hazard, bar_segments) |
| `oneui-native` | single-list / card / ring | scene `art.py`: One UI 9 grouped cards, palette from SecSettings |
| `memeui` | 4-column grid / card / ring | scene `art.py`: big rounded header, gradient icon tiles, "definitely not MIUI" |

## Art checks (tests/custom/art_check.h, run by tests/custom/themes.cpp)

Every theme page (home, selected, working, pulse, install, sub page, console)
is drawn a second time without glyphs, and each text box is judged on the
pixels beneath it:

- `decor`: more than 4 % of the box differs from its median colour: a ring,
  gauge, glow, baked art, grid or edge sits under the text. Move the text or
  the decoration; a busy backdrop needs a plain plate under the text.
- `contrast`: text colour vs the worst decile beneath, below 4.5:1 (3:1 for
  type 64 px or taller, or bold 48 px or taller).
- `clip`: a span runs off the screen.
- `grid`: text stacked in one column with left edges 1..7 px apart.
- `baseline`: same-size spans in one row 1..7 px apart vertically.
- `live` (LiveCheck): home, install, sub page and console are drawn through
  idle, 0/42/100 %, indeterminate (sideload), wiping and error, at several
  animation phases; no progress bar, ring, spinner or pulse may reach a text
  box or an action tile in any of them.

`ART_OUT=dir` keeps each frame with hits boxed; `ART_STRICT=1` fails the run
on any hit. The engine lifts dim inks to a readable contrast with
`theme::Readable(fg, bg, ratio)` (console rows, Activity detail and labels,
the console pill), so a theme's `mute` stays dim but never drops below 4.5:1
on the body it sits on. The `statusbar` Activity draws progress as a 10 px
strip on its bottom edge, never as a band behind its text.
- `edge` (also on every page of tests/custom/pages.cpp): no text within 24 px
  of a side edge. The engine keeps `margin_width_` at 40 px or more, so log
  lines and menu headers never start at x = 0.
- The console's "Jump to latest" pill owns the bottom rows while scrolled up:
  no log row is drawn under it. Mount row pills and paths use `Readable`.

## Sub pages (menus, Settings, Mount, Files, dialogs, theme picker)

Every text menu page is drawn by the theme, not the default frame:

| key | values (default) | effect |
| --- | --- | --- |
| `page_title` | `name` (default; `theme` when `page_image` is set) / `theme` | headline of a sub page: the page name ("Advanced", "Mount", "Settings", a short question in a confirm dialog) in display type: `big_font` if it fits (cell up to 230 px), else `mid_font`, else bold body type. Pages without a name show `title_text`. With `name`, build.py leaves the title out of `page.png`. |
| `page_case` | `as-is` / `upper` | case of the headline |
| `row_style` | `card` / `list` / `flat` | `card`: rounded boxes (`radius`, sel/press/dsel/dpress colours); `list`: full-bleed rows on `rim` hairlines, text aligned with the headings at x 64, selection fills the row; `flat`: no box, selection is an accent bar |
| `row_marker` | `chevron` / `index` / `none` | right end of a row: `>`, `01`..`99`, or nothing. "Label   value" rows (Settings) show their value there instead. |
| `row_font` | `body` / `display` | row titles in `mid_font` (when it fits) or the body font |
| `row_case` | `as-is` / `upper` | case of row titles; file and path names keep their case |

The header lines under the headline wrap at word boundaries; a question reads
in `ink` (bold), other lines in `accent2`. Mount rows use the same type and
ground as other rows. The page console pill shortens its label (`Console`,
then `>_`) rather than overrun the pill. All inks pass through `Readable`.
pages.cpp renders every sub page (now including Settings and the theme
picker) in every theme and runs the art checks on each.
It also checks, per theme: a named sub page shows exactly its name in the
header band and the page art bakes no type there (`headline`); console-tail
Activity text never shares the rows of the page console button (`pill`); no
Settings row text runs under the scroll bar (`scrollbar`, list rows end at
`kScrollBarLeft - 24` when the menu scrolls); the Theme row shows the
theme.conf name, never the id (`rawid`). The default theme's rows and
Activity text use res-xxhdpi/images/custom_body.png (Inter, `build.py
--default`), advances from the glyph ink.

## Fonts (shipped)

tools/themes/build.py bakes atlases from the OFL fonts in tools/themes/fonts
(Inter, JetBrains Mono, Space Grotesk, Barlow Condensed, Nunito, VT323, Noto
Sans Mono, Noto Serif; licences beside them), not from the host. A spec is
`Family` or `Family:weight=N` (fontconfig weights: 80 regular, 200 bold, 205
extra bold, 210 black); variable fonts get that weight and an optical size.
A family not shipped falls back to fc-match with a warning. Atlases are minui
fonts sized for 1080x2400 at 450 dpi: `art.font_size` 40-56 for body,
`art.mid_font_size` 72-96 for display, `art.big_font_size` up to 230.
The default theme's sub page headline uses res-xxhdpi/images/custom_display.png
(`build.py --default`, Inter ExtraBold 84).

## Shapes

RoundRect, Rim and Dot draw antialiased corners from a coverage mask baked
once per radius (4x4 supersampled); only the partly covered edge pixels are
blended. Cards cast an 8-row soft shadow; Glow is six 2 px rings with a
quadratic falloff. Large gradients, glass and blur stay baked into the
backdrop images by build.py.

### Proportional body text (`body_font`)

`body_font = body.png` with `art.body_font = Family[:weight=N]` (size
defaults to `art.font_size`): build.py bakes the atlas plus `body.metrics`
(regular and bold rows of 96 "left advance" pairs from the font's real
advance widths). The atlas must have the theme font's line height. With it,
all small text outside rows and headlines (Activity panel, header and hint
lines, install page, status lines, Mount names, ring readouts) is drawn
proportionally (`BText`), measured with `BW` and shortened with `BFit`, so
centring, right alignment and ellipsis use real widths. Console and installer
output keep the fixed fonts (`TText` in the console-tail panel,
`DrawMonoLine`). Without `body_font` everything stays as before; the default
theme is unchanged.
