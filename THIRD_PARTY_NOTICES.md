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

## spelunkomp (GPL-3.0-only) — reference

https://github.com/tmcleroy/spelunkomp (commit c08663bf). Used as documentation of the boards (measured frame rate,
where drawing happens, per-game maps). Files incorporated in phases 3 and 4 of `PRD_MULTIBOARD.md` will keep their
copyright header (Tommy McLeroy) and will be listed here.
