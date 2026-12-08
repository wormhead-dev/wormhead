# Light from the theme

Part of the planned [lighting](lighting.md) on the [roadmap](../roadmap.md):
how it finds its ambient level. It is built together with it and has no
switch of its own.

## What the player sees

The match's light matches its sky:

- a clear blue sky lights the world almost as the original does;
- a night sky gives a slightly dimmer, bluer light;
- a red or dusk sky gives a warm one.

It works on every map, custom ones too, with no settings per theme.

## How it works

- **The sky's colour.** Take the mean of the palette colours at the sky
  gradient's indices. The renderer already builds that gradient for each
  match. The colours are taken from the palette before the frame's fades,
  or a fade to black would darken the picture twice: once in the palette,
  once in the light.
- **The level.** With `y` the sky's luma, `(77 r + 150 g + 29 b + 128) / 256`,
  the light level is `232 + min(y, 96) * 24 / 96`. That gives 232/256
  under a black sky and full brightness (256) under a sky of luma 96 or
  more.
- **The tint.** Each channel is `level * (c + 640) / (y + 640)`, where `c`
  is the sky's channel, held between the ambient floor and 256. The `+640`
  keeps the tint soft. For example:
  - a clear blue sky (110, 170, 240) gives 240, 256, 256;
  - a night sky (40, 45, 80) gives 240, 242, 254.
- **Once per match.** It is worked out on the CPU when the match loads, and
  again when the match's own palette changes (not on a fade). It reaches
  the GPU as the lighting's ambient colour, so nothing new runs per pixel.

## Rules it keeps

- View only. With lighting off, it does nothing. GPU only (rule 8).

## Tests

- The level and tint for black, white, blue, night and red skies; a sky with
  no indices; and the clamp to the ambient floor.
- Device tests: the lighting's random scenes, half of them with a sky
  colour, compared byte for byte.

## Size

Estimate: about 150 lines of code and 60 of tests.

## Open questions

- None of its own.
