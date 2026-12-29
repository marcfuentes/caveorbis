# Third-Party Notices

CaveOrbis is distributed under **GPL-3.0-only** (see `LICENSE`).

## In-house code (no license header, under the project's license)

`third_party/lz4/`, `third_party/miniz/` and `third_party/z80/` are minimal implementations written in this project
(they are not the upstream projects with those names). `third_party/musashi/` keeps unused in-house files: the current
68000 core is `src/core/cpu/m68k/`.

## ps4-libjbc — NO LICENSE DECLARED

`third_party/ps4-libjbc/` (PS4 sandbox escape) comes from https://github.com/sleirsgoevy/ps4-libjbc.
The repository **declares no license** (checked on 2026-12-20): by default the author reserves all rights.
**Its compatibility with GPL-3.0 cannot be assured.** For that reason it is **not included in the public repository**
(see `.gitignore`): it is downloaded separately (see `README.md`). Before distributing a `.pkg`: ask the author for
permission or a license, or replace it with an in-house implementation.

## MAME (BSD-3-Clause)

The memory, interrupts and registers of the CAVE 68000 boards, the sprite and tile format of the 013 and 038 chips and
the drawing order (`src/core/machines/cave1_machine.cpp`, `src/core/video/cave1_vdp/`), the YMZ280B
(`src/core/audio/ymz280b/`), and the OKI M6295 and NMK112 (`src/core/audio/okim6295/`) were written using these MAME
files as the reference: `src/mame/atlus/cave.cpp`, `cave_v.cpp`, `sprite013.cpp`, `src/devices/video/tmap038.cpp`,
`src/devices/sound/ymz280b.cpp`, `okim6295.cpp`, `okiadpcm.cpp`, `src/devices/machine/nmk112.cpp`.
Copyright of the MAME contributors named in each file (Luca Elia, Paul Priest, David Haywood, Aaron Giles and others).

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
    following conditions are met:
    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
       following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
       following disclaimer in the documentation and/or other materials provided with the distribution.
    3. Neither the name of the copyright holder nor the names of its contributors may be used to endorse or promote
       products derived from this software without specific prior written permission.
    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
    WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
    OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## spelunkomp (GPL-3.0-only) — incorporated code and reference

https://github.com/tmcleroy/spelunkomp (commit c08663bf), Copyright (C) 2026 Tommy McLeroy.

**Incorporated (CV1000 board)** into `third_party/spelunkomp/`, each file keeping its own
`SPDX-License-Identifier: GPL-3.0-only` and copyright header. CaveOrbis changed four of them on 2026-12-25 (each change is
marked in place with "CaveOrbis") and added two of its own beside them, under the same license; the rest are unmodified:

- changed: `runtime/dispatch.cpp` and `machine/sh3.h` (blocks run from a decoded copy with the timing model off),
  `machine/blitter.cpp` and `machine/blitter.h` (noted lists drawn later on another thread; eight pixels at a time)
- added: `runtime/fast_blocks.cpp`, `machine/blit_vector.h`

The files incorporated:

- `machine/`: `cv1000`, `sh3`, `sh3_ops`, `blitter`, `nand`, `rtc9701`, `ymz770`, `amm_decoder`, `bus_timing`,
  `bus_timing_ref`, `bus_timing_shadow`, `inputs`
- `runtime/`: `state`, `blocks`, `dispatch`, `no_blocks`

`src/core/machines/cv1k_machine.cpp` is this project's adapter around them. Per spelunkomp's own notices, those files were
written with these references: MAME's `cv1k.cpp` / `cv1k_v.cpp` (memory map, blitter operations and blending, BSD-3-Clause,
David Haywood, Luca Elia, MetalliC), `rtc9701.cpp` (Angelo Salese, David Haywood), `nandflash.cpp` (Raphael Nabet),
`ymz770.cpp` (R. Belmont, MetalliC, Olivier Galibert), buffi's "CV1000 Blitter Research", and the SH7709S timing
below. The SH-3 core and the block dispatcher are adapted from the same author's SH-4 ports (GPL-3.0-only).

Also used as documentation of the other boards (measured frame rate, where drawing happens, per-game maps); the files for
those boards are not included yet.

## HyperSquid3 (BSD-2-Clause): the SH7709S's timing

`third_party/spelunkomp/machine/bus_timing.h` (the CPU's cache, bus and pipeline timing: the CV1000's "Slowdown as the
board") is spelunkomp's own code, written from the SH7709S hardware manual (Renesas, REJ09B0081) and the SH-3 software manual,
with the cycles each case takes measured on [HyperSquid3](https://github.com/ika-musume/HS3) (HS3), ika-musume's
SH7709S in SystemVerilog, run under Verilator on a CV1000 board around it (docs/SLOWDOWN.md, "Checked against HS3").
No HS3 source is in this repository. The file's author had read MAME's `src/devices/cpu/sh/sh7709s.cpp` (Jesus Ramos), which
the file followed before; it was written afresh and none of MAME's model is left in it.

    Copyright (c) 2024, Raki

    Redistribution and use in source and binary forms, with or without modification, are permitted provided that the
    following conditions are met:

    1. Redistributions of source code must retain the above copyright notice, this list of conditions and the
       following disclaimer.
    2. Redistributions in binary form must reproduce the above copyright notice, this list of conditions and the
       following disclaimer in the documentation and/or other materials provided with the distribution.

    THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES,
    INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
    DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
    SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
    SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
    WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE
    USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.

## Spleen 8x16 font (BSD-2-Clause) — incorporated

https://github.com/fcambus/spleen (version 2.3.0). Its printable ASCII and Latin-1 glyphs, converted to
`src/ui/font8x16.hpp`, draw the menus.

```
Copyright (c) 2018-2026, Frederic Cambus
All rights reserved.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright
    notice, this list of conditions and the following disclaimer.

  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS
BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```
