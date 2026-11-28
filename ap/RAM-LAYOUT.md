# AP build RAM layout vs vanilla, JP (G8MJ01), 24 MB

Measured 2026-11-28 in Dolphin, both discs in **gor_01** (the field with the largest map files), standing
still after the room loaded:
- **Vanilla JP:** the clean disc, with only the new-file start changed (`aaa_00`/`prologue` → `gor_01`/`w_bero`,
  12 bytes, `H:\parity_tmp\vanilla_JP_newfile_gor01.iso`). It was a new file, so no partner was out.
- **AP JP:** the 2026-11-28 build (with the Zephiles fixes; the mri smart-heap diagnostic removed), loaded save,
  Goombella out.

The same gor_01 dumps exist for both and can be redone with the scratchpad tools:
- `heapsnap.py`: the pools.
- `heapowners.py`: names each large default-heap block.
- `smartlist.py`: the smart heap file list.

Each reads `GT_VERSION=G8MJ01`. With `GT_SYMS=vanilla` it takes the vanilla addresses from
`config/G8MJ01/symbols.txt`; otherwise the current build's MarioSt.elf.

## 1. Static image (main.dol + bss + stacks)

| | vanilla JP | AP JP | change |
|---|---|---|---|
| .text (T1) | 0x2BB900 | 0x2C0380 | +18.6 KiB (decomp AP edits) |
| .data D2 / D3 | 0x41D00 / 0xBEBC0 | 0x41D80 / 0xBED20 | +0.5 KiB |
| .bss | 0x61B84 | 0x62EF4 | +4.9 KiB |
| `.ap` (the mod: text, data, bss) | — | 0x33040 | +204 KiB |
| image end | 0x80423364 | 0x8045C380 | **+228 KiB** |
| main stack (64 KiB) + debug stack (8 KiB) | same | same | — |

So `__ArenaLo` and everything above it start 228 KiB higher.

## 2. Before the heaps

The XFBs and the other pre-`memInit` arena allocations take 0x11B060 bytes (1132 KiB) on both:

| | first heap at |
|---|---|
| vanilla | 0x80550400 |
| AP | 0x805893E0 (+228 KiB) |

## 3. Top of memory

The apploader puts the FST at the top of MEM1, and ArenaHi sits right under it.

| | vanilla JP | AP JP |
|---|---|---|
| FST | 0x118A1 (70.2 KiB) | 0x12782 (73.9 KiB) |
| ArenaHi | 0x817EE740 | 0x817ED860 |

The extra 3.7 KiB is the added files: gor2, mri2, tou3, the 150 unit packs and the mod files.

## 4. Heaps (memory.c size_table; JP has the battle heap, so 6 heaps)

| heap | vanilla JP | AP JP | change |
|---|---|---|---|
| default | 7300 KiB | **7197** (6967 + REL buffer 230) | −103 |
| map | 3472 | 3472 | — |
| ext | 224 | 224 | — |
| effect | 128 | 128 | — |
| battle | 256 | 256 | — |
| smart (100 % of the rest) | **7685** | **7555** | −130 |

The smart heap pays for the image's 228 KiB and the FST's 3.7 KiB. It gets back the 103 KiB the default heap gave up.

## 5. Default heap, gor_01

| | vanilla JP | AP JP |
|---|---|---|
| used | 7010.0 KiB (420 blocks) | 7008.1 KiB (428 blocks) |
| **free** | **290.0 KiB** (largest 223.6) | **188.9 KiB** (largest 179.2) |

Block by block the two are identical except for:

| block | vanilla JP | AP JP | change |
|---|---|---|---|
| animation heap (animdrv TESTHEAP) | 1536.0 | 1856.0 | +320 (24 ghosts at 51.6 KiB each) |
| area REL buffer (gp->mapAlloc) | 660.0 | 230.0 | −430 (sections only; the mri/gor/tou splits) |
| icon.tpl | 612.5 | 624.5 | +12 (AP icons) |
| icon.bin | 7.5 | 7.6 | +0.1 |
| mod: tracker bytecode (`mod::tracker::sBin`) | — | 40.9 | |
| mod: ghost slots (`mod::ghosts::g_slots`) | — | 18.3 | |
| mod: state (`mod::gMod`, `owr::gState`) | — | 14.6 | |
| mod: message tables (msgWork+0x24, mod.txt) | — | 11.7 | |
| mod: ghost state (`mod::ghosts::g_ghostState`) | — | 6.5 | |
| mod: message index (msgSortDvdData) | — | 3.4 | |
| mod: tracker location flags (`sLocOk`) | — | 1.5 | |
| mod: small tables (partyPtrTbl, owr g_origKindMap, ...) | — | ~1 | |
| **net** | | | **−101 KiB free** |

These are the same size on both and need no AP budget:
- icon.tpl aside, the window, effect and N64-effect TPLs (314.5 / 277.7 / 230.3)
- the game's message table (277.0)
- the JP font (pfh, 258.7)
- sound (275.6 + 111.4 + 87.7 + 43.1 + 69.5)
- GX FIFO (400)
- fileWork (176)
- evtmgr (108 + 108)

Not measured in either: the entrance table (75 KiB, only with the entrance randomizer), ghosts actually connected
(their poses live inside the animation heap) and battles.

## 6. Map heap, gor_01
3472 KiB on both. Vanilla uses 3426.2 KiB (45.7 free), AP 3426.0 (45.9 free): identical.

## 7. Smart heap, gor_01

| | vanilla JP | AP JP |
|---|---|---|
| size | 7685 KiB | 7555 KiB |
| in blocks | 7042.9 KiB (95) | 7250.8 KiB (99) |
| live (no file, or the file in use) | 3376.3 KiB | 3584.1 KiB |

The rest of the blocks are preloaded or released files, such as `demo.tpl` at 1716 KiB, which the game frees on
demand.

**Diffing the file lists by name and size,** the only AP-only blocks are:
- `a/c_pkr` and `a/c_pkr-`, 206.4 KiB: Goombella. She was out on the AP save, and there was no partner on the
  vanilla new file.
- 1.4 KiB of anonymous blocks.

Apart from the partner, AP's live use is vanilla's +1.4 KiB, inside a heap that's 130 KiB smaller. Totals in blocks
depend on what happens to be cached, so the meaningful margin is size minus live:

| | size − live |
|---|---|
| vanilla | 4309 KiB |
| AP (same partner as vanilla) | 4177 KiB |

**Anything that lowers ArenaHi takes the space straight from this heap.** That includes a bigger FST, or a
loader or cheat engine reserving the top of MEM1. Dolphin reserves nothing.

## 8. Hooks and diagnostics
- smartAlloc and smartFree are hooked by the mod's SmartHeap.cpp. It frees cached files when the record list runs
  empty, and checks for invalid frees. The per-call full scans it ran in every `mri_*` map were removed on
  2026-11-28.
- The `AP PROF` frame profiler is still compiled into animdrv/dispdrv/main/mariost. Its cost is small:
  OSGetTick pairs per draw.

## Summary vs vanilla JP

| | change |
|---|---|
| default heap free in gor_01 | −101 KiB (290 → 189) |
| map heap | unchanged |
| smart heap | 130 KiB smaller; live contents the same, +1.4 KiB |

The +320 KiB animation heap for ghosts is the one large cost. The smaller REL buffer, a slightly smaller default
heap and the mod's ~100 KiB of tables balance it.
