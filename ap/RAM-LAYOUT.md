# AP build RAM layout, 24 MB (after the C port)

Measured 2026-11-29 in Dolphin (24 MB, no RAM override) with the C-port builds. Unless a section says otherwise,
the numbers are JP (G8MJ01), the tightest version: its font is about 126 KiB larger than US's.

Tools (session scratchpad, not in the repo): `heapsnap.py` (the heaps), `heapowners.py` (who owns each large
default-heap block), `battlewatch.py` (packs and heap low point per battle), `frametime.py` (CPU per frame from
vanilla's `gp->deltaGame`, any build). Each reads `GT_VERSION`; `GT_SYMS=vanilla` reads a vanilla or v0.14.1 disc.

## 1. Static image (main.dol + bss)

The mod is ordinary C in the decomp (src/ap and `#ifdef AP_MOD` edits); there is no `.ap` section any more.

| | text | data | bss | image end | vs vanilla |
|---|---|---|---|---|---|
| JP | +148.7 KiB | +28.7 | +71.3 | 0x80460CEC | **+246.4 KiB** |
| US | +146.8 | +28.7 | +69.3 | 0x8046632C | +242.5 |
| EU | +146.8 | +28.6 | +69.2 | 0x80472DEC | +242.4 |

- The largest single piece of bss is the unit-pack stubs, 48 KiB (one `ApUnitStub` per randomizable unit).
- The C++ build of v0.15 (mod in a `.ap` section) was +228 KiB on JP; the C port is about 18 KiB larger. That
  comes out of the smart heap, which has megabytes to spare.

## 2. Heaps (memory.c size_table)

All three versions have 5 heaps: JP's fixed 256 KiB battle heap is gone (`BATTLE_MAP_SUBHEAP`; battles carve
256 KiB from the map heap with `battleMapAlloc`, as US/EU carve 400 KiB).

| heap | JP | US | notes |
|---|---|---|---|
| default | **7453 KiB** (6967 + 256 + REL buffer 230) | 7197 (6967 + 230) | JP got the old battle heap's 256 KiB |
| map | 3472 | 3472 | vanilla |
| ext | 224 | 224 | vanilla |
| effect | 128 | 128 | vanilla |
| smart | ~7535 (rest of the arena) | ~7768 | vanilla JP 7685 |

Anything that lowers ArenaHi (a bigger FST, a loader reserving the top of MEM1) comes straight out of the smart heap.

## 3. Default heap

| where | JP free (largest) | US free (largest) |
|---|---|---|
| gor_01 | 444.6 KiB (435.2) | 404.9 (397.5) |
| tik_01 | 436.7 (435.2) | |
| las_29, the Shadow Queen's room | 426.6 (422.8) | |
| the Pit (jon) | ~385, from 138.8 measured before the +256 | |

The Pit runs about 50 KiB below the other maps; its area REL lives in the map heap, so that isn't the cause.

What the mod keeps here: the animation test heap (animdrv TESTHEAP, 1856 KiB for 24 ghosts; vanilla 1536), the
tracker bytecode (41 KiB), ghost slots (18 KiB) and state (6.5), the AP state (15), the mod's message tables
(mod.txt 11.7, desc.txt 3.2), and icon.tpl's AP icons (+12). The area-REL buffer is 230 KiB (vanilla 660) thanks to
the gor/mri/tou splits (ap/rel_splits.json).

**Battles.** A battle's unit packs load whole into the default heap (the file, then trimmed to its fixed part):

| pack | unit | file | after the trim |
|---|---|---|---|
| 124 | Doopliss | 77.4 KiB | 59.2 |
| 129 | Shadow Queen and her hands | 74.1 | 54.2 |
| 096 | Lord Crump | 72.4 | 52.3 |
| 090 | Cortez | 61.7 | 45.8 |
| median of all 150 | | 11.1 | |

The Shadow Queen's own fight (JP): 426.6 KiB free in the field, 371.9 (largest 368.5) in battle with her pack
loaded; the battle carve used 38 of its 256 KiB. A boss fought in its own map no longer loads that map's messages
a second time (25.5 KiB for her), and a boss's message table is freed when its battle ends (ap_scaling.c).
Failed pack loads print a `UNIT PACK` line (ap_unit_packs.c).

## 4. Map heap

gor_01, the largest map files on the disc: JP 3426.0 of 3472 KiB used (45.9 free), US 3411.5 (60.4 free), as in
vanilla. The mod's message tables are not in it (msgdrv.c msgLoad puts tables 2-15 in the default heap).

## 5. Smart heap

gor_01 JP: about 7017 of 7535 KiB in blocks, most of it cached files the game frees on demand (`demo.tpl` alone
is 1716 KiB). AP's live use matches vanilla's apart from the partner out.

## 6. Ghosts

24 ghosts standing in gor_01: the animation test heap had 1604 of 1856 KiB in live use (367 with none), 104 of
256 pose slots and 27 of 64 animation files. Ghosts use no other heap.

## 7. Frame time (CPU per frame, gor_01, budget 16.67 ms)

| | v0.14.1 US | v0.15 US |
|---|---|---|
| no ghosts | 8.3-8.5 ms | 7.2-8.4 |
| 24 ghosts, one colour | 17.3 (30 fps) | 14.3 |
| 24 ghosts, each its own colours | (no per-player colours) | ~16.4-16.6 |

v0.15's draw-path work: staggered ghost animation, a per-draw light cache, a per-draw colour-stage cache
(animdrv.c, mapdrv.c), and skipping an unchanged vertex format between a model's parts (-0.4 ms at 24 ghosts).
Tried and dropped: per-part vertex display lists (-0.1 ms for 6 KiB) and batched recolour registers (no gain).
The heap integrity check (ap_error.c) runs once a second, not every frame.

## 8. v0.14.1 for comparison

v0.14.1 (the C++ mod in RELs) used about 50 MB of heaps: default 13300 KiB, map 4472, and a 31744 KiB smart heap
at 0x82000000, past the console's 24 MB, which only Dolphin provides. v0.15 fits the console.
