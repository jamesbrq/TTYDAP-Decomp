Paper Mario: The Thousand-Year Door — Archipelago build
=====================================================

This repository builds the game side of the [Archipelago](https://archipelago.gg) randomizer for Paper Mario:
The Thousand-Year Door. It is a fork of a decompilation of the game: the randomizer (the "AP mod") is written in C
inside the decompiled game code, and the build produces the modified `main.dol` and area RELs for the US
(G8ME01), European (G8MP01) and Japanese (G8MJ01) releases.

Players don't need anything from here: the [TTYD APWorld](https://github.com/jamesbrq/ArchipelagoTTYD) ships the
patches this build produces and applies them to your own copy of the game.

## How the AP build works

- The game's code is the decompilation, built with the original Metrowerks compiler. Every source sees `AP_MOD`
  in an AP build; the randomizer's changes to the game's own code are `#ifdef AP_MOD` blocks, marked with
  `AP:` comments. Where the randomizer wraps a game function whole, the game's body is `<name>_vanilla`.
- The randomizer itself is `src/ap/*.c` and `include/ap/*.h`, linked into `main.dol`. Area-specific code and
  data are `rels/<area>/src/<area>_ap*.c`, linked into that area's REL.
- Battle units the randomizer moves between areas are built as separate unit packs (`ap/area_units*.json`,
  `ap/tools/unit_packs.py`), loaded when a battle needs them.
- The layout of `main.dol` and the RELs is free: code and data move with every change. Only the low-memory block
  shared with the APWorld and its client (`include/ap/lowmem.h`) has fixed addresses; everything else is found
  through symbols at patch time.

This tree only builds the AP versions. The `#else` branches are the original game's code, kept for reference;
the build is no longer byte-matching.

## Building

You need Python 3, [ninja](https://ninja-build.org), and a clean, unmodified copy of each game version you
want to build (an `.iso`, not `.ciso`, `.nkit` or `.rvz`), extracted into `orig/<GAMEID>/` (`sys/` and
`files/`). `configure.py` downloads decomp-toolkit and the compilers on first use.

Everything is built and checked with one script:

```sh
python ap/tools/ship.py --version G8ME01 --apworld <path to the APWorld's worlds/ttyd>
```

`--version` is `G8ME01` (US, the default), `G8MP01` (Europe) or `G8MJ01` (Japan). Each run rebuilds every step
in order and writes the results into the APWorld: the `main.dol` and REL patches (bsdiff4, against the original
disc files), the unit packs, `dol_symbols.json` and the item locations. It then checks that the patches reproduce
the build from the disc files. Nothing is incremental, because every layout can shift between builds;
`python ap/tools/ship.py --help` lists the steps.

## Layout

| Path | What it holds |
|---|---|
| `src/`, `include/` | `main.dol`: the game, the SDK and libraries, and the randomizer (`src/ap`, `include/ap`) |
| `rels/<area>/` | Each area REL's code and data, with the area's randomizer code in `src/<area>_ap*.c` |
| `config/<GAMEID>/` | decomp-toolkit's split and symbol configuration per version |
| `ap/` | The AP build's data (unit lists, REL splits, item anchors) and its tools (`ap/tools`) |
| `libs/` | The Dolphin SDK, MSL and runtime libraries |

## Credits

The decompilation this fork builds on is the work of many people: [NWPlayer123](https://github.com/NWPlayer123)'s
original G8MJ01 decomp-toolkit setup, [doldecomp/ttyd](https://github.com/doldecomp/ttyd) and its contributors,
[LLCOOLT/ttyd](https://github.com/LLCOOLT/ttyd), and
[Silver-136/ttyd_dtk_Silver136](https://github.com/Silver-136/ttyd_dtk_Silver136), which this repository is
forked from. The project structure, build system, splits, symbols and the decompilation itself come from them.
Struct field names in the battle, pouch and item headers follow jdaster64's ttyd-utils notes, and the icon names
follow Zephiles' IconType list from his Practice Codes (both used with permission). Zephiles also reported
several of the JP fixes in this tree.

The randomizer started as the TTYDAP mod (a C++ REL mod for the game) and was ported into the decompilation as
C. Much of the code added in this fork was written with the help of AI tools (Anthropic's Claude).

This is an independent project. It is not affiliated with Nintendo, Intelligent Systems or doldecomp; please
don't take questions about it to the doldecomp community. Use this repository's issues, or the TTYD
Archipelago community.

The original MIT licence and copyright notice are kept in [LICENSE](LICENSE). You need your own copy of the game:
this repository contains no game data.
