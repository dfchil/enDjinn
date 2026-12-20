# Tools

[Documentation](README.md)

The `tools/` directory holds host programs used by the build and the
console workflow. Converters that enDjinn calls but does not contain —
`pvrtex`, `dcaconv`, `mkdcdisc`, `makeip` — must be installed separately; see
[Getting started](getting-started.md#prerequisites).

## font_enj

[`tools/font_enj`](../tools/font_enj/font_enj.c) converts a TrueType font into
an `.enjfont` glyph sheet with `stb_truetype`. The build compiles it into
`tools/font_enj/bin/font_enj` inside the enDjinn checkout the first time a
project has fonts, and the Dreamcast `mrproper` deletes it again.

The font rule runs it as:

```sh
font_enj -i <font.ttf> -o <out.enjfont> -l <line-height> -p <preview.png>
```

| Option | Meaning |
| --- | --- |
| `-i`, `--input` | TrueType font. |
| `-o`, `--output` | Output `.enjfont`. |
| `-l`, `--lineheight` | Line height in pixels. |
| `-p`, `--png_control` | Also write the glyph sheet as a PNG for inspection. |
| `-x`, `--exclude` | Characters to leave out. |
| `-b`, `--bitmap_palette` | One-bit glyphs instead of 16 levels. Used for the quick font; `enj_font_from_file()` and `enj_font_from_blob()` expect 4-bit sheets. |
| `-h` | Changes how the glyph sheet grows when the glyphs do not fit. |
| `-v`, `--verbose` | Print progress. |

[`fonts.mk`](../fonts.mk) also has a rule that regenerates the quick font
header, `include/enDjinn/embeds/enj_qfont_data.h`, from enDjinn's
`assets/fonts/16/Dina-Regular.ttf` with `-l 16 -x "~" -h -b` and `xxd -n`.
No build target depends on it, so builds use the committed header; make the
header file as an explicit target, with `ENJ_INJECT_QFONT` set, to refresh
it.

## Splash geometry

[`tools/splash/svg2splash.py`](../tools/splash/svg2splash.py) writes
`code/enj_splash_art.h`, the [splash screen](splash.md)'s shapes, from the
mascot's SVG. It needs only Python 3:

```sh
python3 tools/splash/svg2splash.py docs/img/enDjinn.svg code/enj_splash_art.h
```

`--tolerance` sets how far a flattened curve may stray from the SVG's, and
`--spacing` the grid of points it adds inside the shapes, both in
the SVG's units (about 32 to a screen pixel). `svgfill.py` reads the SVG's
filled shapes and `earcut.py` triangulates them.

## Splash sound

[`tools/splash/splash_sound.c`](../tools/splash/splash_sound.c) writes the
[splash screen](splash.md)'s AICAflow sound as a bank and a flow, with
AICAforge's event compiler. `splash_sound.sh` builds and runs it, and writes
them as `addons/aicaflow/enj_splash_sound_assets.c` and `.h` with AICAflow's
`embed_assets.py`. It needs an AICAflow checkout with its dependencies
fetched (or `AICAFORGE_DIR` set), a host C compiler and Python 3:

```sh
tools/splash/splash_sound.sh path/to/AICAflow
```

## Console tools

[`tools/dctool/`](../tools/dctool) holds the tools for a shared console,
described in [Console queue](console-queue.md):

- `kos-tool-queued`: `kos-tool` in the console's queue.
- `dctool-run`: runs programs on the console, one folder per run, with
  optional HDMI video, stills and audio.
- `dctool-lock.zsh`: the lock and queue both use, and `environ.sh` sources.
- `hdmi-audio.swift`: records the HDMI capture's audio for `dctool-run --audio`.

## Profilers

[`profilers/`](../profilers/README.md) contains the Dreamcast-side function
tracer and sampling profiler and the `dctrace.py` decoder.

## KOS ABI contract generator

[`backends/pc-endjinn/tools/generate_kos_abi_contract.sh`](../backends/pc-endjinn/tools/generate_kos_abi_contract.sh)
regenerates the KOS structure-layout contract that the host backends check
against. Run it through `make pc-endjinn-kos-abi-contract`; see the
[pc-enDjinn README](../backends/pc-endjinn/README.md#kos-abi-contract).

## Other directories

- `tools/stb/` holds the `stb_truetype.h` and `stb_image_write.h` headers that
  `font_enj` uses.
- `tools/kmeans_enj/` is an unfinished colour-quantisation experiment. Its
  `Makefile` names a `main.c` that does not exist, and nothing in the build
  uses it.
