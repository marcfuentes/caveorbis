# PRD: CaveOrbis — Real support for the CAVE 68000, CV1000 and PGM boards

| Field | Detail |
| :--- | :--- |
| Date | 2026-12-20 |
| Audience | Executing agent / contributor with no prior context |
| Goal | Each game boots, looks right, sounds right and is playable — first on Mac, then on PS4 |
| Relation to other documents | Replaces the work order of `PRD.md`, `PRD_OPTIMIZATION.md` and `OPTIMIZATION_PLAN.md`. Their product goals still stand; their milestones must **not** be assumed complete |

## 1. Decisions

| ID | Decision | Status |
| :--- | :--- | :--- |
| D1 | Does the emulator become GPL-3.0-only so `spelunkomp` code can be incorporated for CV1000 and PGM? | **APPROVED by the project owner (2026-12-20)** |
| D2 | Everything is validated on Mac first; PS4 comes after | Approved |
| D3 | Start with DoDonPachi | Proposed; does not depend on D1 |

**What D1 implies:**
- The whole project is distributed under **GPL-3.0-only**. For personal use there is no obligation; if the emulator is
  shared, its full source must be offered under that license.
- The `spelunkomp` code detailed in phases 3 and 4 may be incorporated. Keep each file's license and copyright header
  and mark the files that are modified.
- Code adapted from MAME keeps its BSD-3-Clause notice.
- D1 authorizes **incorporating that code**. It does not authorize using ROMs, or code derived from them, in anything
  that is distributed.

## 2. Real State of the Project

| Part | State | Evidence |
| :--- | :--- | :--- |
| DonPachi, DoDonPachi, Dangun Feveron, ESP Ra.De., Guwange | **Work on Mac** (phases 0–2, executed 2026-12-20): title, gameplay, sound, save states | `tools/check_games.sh`; 10,000 frames per game under ASan/UBSan with no errors |
| 68000 CPU (`src/core/cpu/m68k/`) | Complete, in-house | `tests/test_m68k_z80.cpp`; per-instruction timings are approximate |
| CAVE video (`src/core/video/cave1_vdp/`) | 038 and 013 chips, including zoomed and 8 bpp sprites | Line scroll and flipped screens untested |
| YMZ280B | Rewritten after MAME (phase 1) | `tests/test_audio_drc.cpp` |
| CV1000 | **Shows no game** | 5 games, 900 frames: 4 show a single color, Espgaluda II shows 3 |
| PGM | **Skeleton, unusable** | `pgm_crypt.cpp` is a XOR with invented keys; `igs027a_sim.cpp` answers invented values; `third_party/z80` is 106 lines |
| PS4 | The `.pkg` builds. **A game has never been confirmed to run on the console** | CE-34878-0 appeared when loading ROMs; unknown whether it persists |

Warnings to avoid repeating mistakes:
- **Passing tests does not mean a game works.** None of them runs a real game.
- Catalog entries in `src/ui/rom_catalog.cpp` with a CRC of `0` are identified by `.zip` file name only.
- Keep the `README.md` status table honest.

## 3. Working Rules

1. **Never declare a game "supported" without seeing screenshots** of the title and of gameplay, opened and looked at.
2. Report separately what was verified on Mac, what was verified on PS4 and what was not verified.
3. **Do not run, build or incorporate other third-party code without the owner's permission.** D1 covers incorporating
   the `spelunkomp` files of phases 3 and 4. If the environment blocks something, do not look for shortcuts: ask for
   authorization.
4. ROMs are never copied into the repository, a commit or an external service. Neither is code generated from them
   (phase 5) nor a `.pkg` that contains it.
5. C++20. The core must build with `-fno-exceptions -fno-rtti` and no new warnings (`-Wall -Wextra -Wshadow`).
6. `run_frame()` and `generate_audio()` do not allocate memory.
7. Every doubtful hardware fact is checked against the reference; registers, keys and addresses are never invented.
8. DonPachi must not break: re-test it at the end of every phase.
9. Repository content (code, comments, documentation, commit messages) is written in English.

## 4. Environment

```bash
# Mac: build and test
cmake -S . -B build-pc -G Ninja -DBUILD_PS4=OFF
cmake --build build-pc --parallel && ctest --test-dir build-pc --output-on-failure

# Run without a window: screenshots, inputs and audio
build-pc/caveorbis_pc "<rom.zip>" 3000 --shot 2999:/tmp/a.bmp --press 1000:8:80 --press 1050:8:100 --wav /tmp/a.wav
#   --press FRAME:DURATION:HEX_MASK   1 up, 2 down, 4 left, 8 right, 10/20/40 buttons 1-3, 80 coin, 100 start
#   --check-state FRAME:N             save a state, restore it into a new machine, compare N frames

# Windowed app (5 coin, 1 start, arrows, Z/X/C, P pause)
open build-pc/CaveOrbis.app

# Regression filter over the supported games
tools/check_games.sh <folder_with_roms>

# PS4 (needs the Docker image from Dockerfile.ps4 and ps4-libjbc, see README.md)
docker run --rm --platform linux/amd64 -v "$(pwd):/workspace" caveorbis-ps4   # -> build-ps4/CaveOrbis.pkg
```

If the shell is `zsh`, write `"${f}:a.bmp"`: `$f:a` is parsed as a modifier.

**ROMs** are supplied by the user and are never part of the repository. Set names follow MAME (`donpachi`, `ddonpach`,
`dfeveron`, `esprade`, `guwange`, `mushisam`, `ibara`, `ket`, `espgal`, ...). CRCs were checked against the ones
`spelunkomp` requires: every game of phases 2 to 4 can be complete, except DoDonPachi DaiOuJou (`ddpdoj`), which needs
`ddp3_v101.u36` (CRC `195b5c1e`).

**References**
- MAME (BSD-3-Clause): `src/mame/atlus/cave.cpp`, `cave_v.cpp`, `sprite013.cpp`, `src/devices/video/tmap038.cpp`,
  `src/devices/sound/ymz280b.cpp`, `src/mame/cave/cv1k.cpp`, `cv1k_v.cpp`.
- `spelunkomp` (**GPL-3.0-only**): https://github.com/tmcleroy/spelunkomp, commit
  `c08663bf1568ee4aabdffc179596a4409ee51db4`. Start with `docs/CAVE68K.md`, `docs/PGM.md`, `docs/TOOLKIT.md`,
  `docs/SLOWDOWN.md` and `games/<id>/game.cfg`.

---

## 5. Phases

### Phase 0 — Safe baseline *(done)*

1. Put the project under version control with a `.gitignore` that excludes `build-*`, `*.zip`, `*.pkg` and generated
   code.
2. Replace the placeholder catalog CRCs with real program CRCs for each set. Verify them against the `.zip` files.
3. Fix the supported-games table in `README.md`.
4. Add `LICENSE` (official GPL-3.0 text) and `THIRD_PARTY_NOTICES.md` covering what is already used: lz4, libjbc, miniz,
   z80 and the MAME references. Verify each license and its compatibility with GPL-3.0; report anything unclear.
5. Create `tools/check_games.sh <roms_folder>`: runs an input recipe per game, saves screenshots and audio outside the
   repository, and fails if the process exits badly, if the final picture has fewer than 16 colors or if the audio is
   silent. It is an automatic filter; it does not replace looking at the screenshots.

**Done when:** the script passes DonPachi and fails a current CV1000 game.

### Phase 1 — DoDonPachi *(done, audio awaiting the owner's confirmation by ear)*

#### 5.1 Configurable board
Turn `Cave1Machine` into a board described by a per-game table (addresses, formats, sound, inputs), without duplicating
the class. Memory maps, according to MAME:

| Block | donpachi | ddonpach | dfeveron | esprade | guwange |
| :--- | :--- | :--- | :--- | :--- | :--- |
| Program ROM | 000000–07FFFF | 000000–0FFFFF | same | same | same |
| RAM | 100000 | 100000 | 100000, plus 710C00–710FFF | 100000 | **200000** |
| Sound | OKI B00000 | YMZ 300000 | YMZ 300000 | YMZ 300000 | YMZ **800000** |
| Sprites (64 KB) | 500000 | 400000 | 400000 | 400000 | 400000 |
| Layer 0 / 1 | 300000 / 200000 | 500000 / 600000 | 500000 / 600000 | 500000 / 600000 | 500000 / 600000 |
| Layer 2 | 400000, 8×8 only | 700000, 8×8 only, mirrored up to 70FFFF | none | 700000, full | 700000, full |
| Video registers (W) / IRQ cause (R) | 900000 | 800000 | 800000 | 800000 | **300000** |
| Layer 0/1/2 control | 700000 / 600000 / 800000 | 900000 / A00000 / B00000 | 900000 / A00000 / – | 900000 / A00000 / B00000 | 900000 / A00000 / B00000 |
| Palette | A08000, 4 KB | C00000, 64 KB | 708000, 4 KB | C00000, 64 KB | C00000, 64 KB |
| Inputs | C00000 | D00000 | B00000 | D00000 | **D00010** |
| EEPROM (W, byte) | D00000 | E00000 | C00000 | E00000 | **D00011** |

Graphics formats:

| | donpachi | ddonpach | dfeveron | esprade / guwange |
| :--- | :--- | :--- | :--- | :--- |
| Sprites | 4 bpp, high nibble first, no zoom | same | 4 bpp, **low nibble first**, **zoomed** | **8 bpp, zoomed** |
| Sprite color step | 16 | **256** | 16 | 256 |
| Layers | 4 bpp | 0 and 1: 4 bpp; 2: **8 bpp** | 4 bpp | **8 bpp** |
| Layer color base / step | 400h / 16 | **4000h / 256** | 400h / 16 | 4000h / 256 |
| Background color | 7F0h | 7F00h | **3F0h** | 7F00h |

- 8 bpp tile (64 bytes): each byte pair `b0 b1` gives two pixels, `(b1 & F0) | (b0 >> 4)` and
  `((b1 & 0F) << 4) | (b0 & 0F)`.
- All five games use `TateCCW` orientation (ROT270 in MAME).

Loading DoDonPachi (by CRC):

| Region | Files |
| :--- | :--- |
| Program, byte-interleaved | even `b1.u27` b5cdc8d3, odd `b2.u26` 6bbb063a |
| Sprites, swap the bytes of each word | `u50` 14b260ec, `u51` e7ba8cce, `u52` 02492ee0, `u53` cb4c10f0 |
| Layers 0 / 1 / 2 | `u60` 903096a7 / `u61` d89b7631 / `u62` 292bfb6b |
| YMZ samples | `u6` 9dfdafaf, `u7` 795b17d5 |
| Initial EEPROM | 315fb546 |

Interrupts: IRQ 1 is the OR of vblank and the YMZ280B. DoDonPachi's handler tells one from the other with bit 2 of
800000, which is 0 during vblank. If this is not modeled the game stalls when the first sound ends.

Frame: `spelunkomp` documents 57.44 Hz measured on a Dangun Feveron board (272 lines, 278,528 cycles; 32-line vblank)
and composes the picture 155,648 cycles after the IRQ. The emulator now uses those measured values.

#### 5.2 YMZ280B
`src/core/audio/ymz280b/` and its test were rewritten. Defects found against MAME in the previous chip:

- **Addresses:** the voice is `(reg >> 2) & 7` and the field `reg & 3` (start, loop start, loop end, stop), with the
  high, middle and low bytes in blocks 20h, 40h and 60h. The old code used another order and had no loop end.
- **Missing registers:** FEh (IRQ mask) and FFh (bit 7 enables key-on, bit 4 enables IRQ, bit 6 external memory).
- **Status:** reading it must clear the bits and lower the IRQ.
- **Mode:** 1 = 4-bit ADPCM, 2 = PCM 8, 3 = PCM 16; mode 0 is equivalent to key-off. In mode 1 8 bits of `fnum` are
  used; in the others, 9.
- **ADPCM:** decode a nibble only once per position. The old code advanced the state on every output sample.
- **Pan:** 8 is the center, with full volume on both sides.
- **End-of-voice IRQ:** must happen in emulated time. The chip advances inside the frame (16 steps, plus on every
  read/write), not only at the end.

**Done when:**
- [x] Screenshots reviewed: title, ship select and gameplay with enemies and score.
- [x] 10,000 frames with inputs, built with ASan and UBSan, no errors.
- [ ] Audio present in title and gameplay, without continuous clipping. **The owner confirms by ear that it sounds right.**
- [x] Saving a state, restoring it in another instance and advancing 600 frames gives the same picture and audio.
- [x] New YMZ280B tests: register map, end of voice with IRQ, loop, status clearing, PCM16.
- [x] DonPachi passes `check_games.sh`.

### Phase 2 — ESP Ra.De., Guwange and Dangun Feveron *(done)*

1. 8 bpp formats and sprite zoom, with `sprite013.cpp` as the reference. With zoom, the list format differs:
   X, Y, attributes, code, zoom X, zoom Y, size.
2. Layouts and loading of each set according to MAME's `ROM_START`. esprade's and guwange's sprites use
   `ROM_LOAD32_WORD_SWAP`; guwange also repeats `u086` and `u085` (`ROM_RELOAD`).
3. Guwange: both players' inputs in a single word at D00010 (bit 0 start 1; bits 1–7 directions and buttons; player 2
   in the high byte). Coins at D00012, bits 0 and 1; EEPROM output on bit 7. EEPROM write: data bit 7, clock bit 6,
   select bit 5.
4. esprade and guwange: "013"-variant IRQ cause register and vblank 2 ms earlier (see `irq_cause_013_r` and
   `init_esprade`).

**Done when:** each game meets the phase 1 criteria.

### Phase 3 — CV1000

The current machine (`cv1k_machine.cpp`, `ep1c12/`) **is replaced, not repaired**. Fundamental differences from the board:

| Topic | Real board | Current code |
| :--- | :--- | :--- |
| Video | The game builds a list of operations in RAM (upload image, draw, clip) and starts the blitter | Expects coordinates in registers that do not exist like that |
| VRAM | 8192 × 4096 16-bit pixels; the screen is a 320 × 240 window with scroll | 64 MB linear and a separate framebuffer |
| Controls | CPU ports: C coins and start, D player 1, L player 2, F test | Read at 10C00000 |
| Settings | RTC-9701, serial lines at 10C00001 (10C00003 is the NAND select) | 93C46 EEPROM |
| RAM | 8 MB (B board) or 16 MB (D board) | Always 16 MB |
| Sound | YMZ770 with the AMM decoder; `u23` + `u24` ROM | Approximation |

Incorporate from `spelunkomp`'s `machine/` folder the files `cv1000`, `sh3`, `sh3_ops`, `blitter`, `nand`, `rtc9701`,
`ymz770`, `amm_decoder` and `bus_timing` (about 6,300 lines), plus what they use from `runtime/` (`state.h`,
`blocks.h`, `dispatch.cpp`, `no_blocks.cpp`). Do not bring the launcher, SDL, networking or training. Write an adapter
to `MachineInterface` and use our `.zip` reader instead of `romset*.cpp`, which depends on zlib and `recomp-common`.

Game order: Mushihimesama, Ibara, Deathsmiles (horizontal), Futari 1.5, Espgaluda II and the rest.

**Done when:**
- [ ] The first three games meet the phase 1 criteria.
- [ ] The remaining CV1000 games with a complete ROM reach the title and gameplay, with reviewed screenshots.
- [ ] Time per frame is measured on Mac in interpreter mode, with and without timing simulation.

### Phase 4 — PGM

Replace `pgm_machine`, `pgm_crypt`, `igs027a_sim`, `pgm_vdp`, `ics2115` and the Z80 with the `pgm`, `pgm_crypt`,
`igs023`, `ics2115`, `z80` and `m68k` files from `spelunkomp`'s `machine/`, with an adapter to `MachineInterface` as in
phase 3. `pgm` also depends on `arm7`, which only DoDonPachi II uses. DonPachi and the games of phases 1 and 2 keep
using our 68000 CPU.

- Board: 68000 at 20 MHz, 128 KB of battery-backed RAM, IGS023 video at 448 × 224, Z80 at 8.4664 MHz whose program is
  copied by the 68000, 32-voice ICS2115. 59.18 Hz, 264 lines.
- Interrupts: level 6 at vblank and level 4 every 62 lines.
- The program is encrypted by position, with per-game rules and a 256-byte table. See `pgm_crypt.*` and `docs/PGM.md`
  in `spelunkomp`.
- The IGS027A of Cave's games was never dumped: its answers are simulated (500000 on DaiOuJou, 400000 on the others).

Order: Ketsui, Espgaluda. DaiOuJou stays pending until the owner obtains the missing file; do not download it.

**Done when:** Ketsui and Espgaluda meet the phase 1 criteria.

### Phase 5 — PS4

**5.1 Confirm the console works.** Can be done at any time, and is best done as soon as phase 1 ends. Needs the owner.
1. The owner enables GoldHEN's FTP, provides the IP (usual port 2121) and installs the `.pkg`.
2. Test DonPachi. If it fails, read `/data/caveorbis/logs/launch.log` and `boot.log`. **Do not propose another cause of
   CE-34878-0 without that log.**
3. Add `run_frame` time (average and maximum) to the log every 600 frames.

**5.2 Measure before optimizing.** A frame is 16.7 ms. Figures published by `spelunkomp` on a Steam Deck, with
translated code and **not counting drawing**, which the GPU does there:

| Timing simulation | Mushihimesama | Futari 1.5 | SaiDaiOuJou | Akai Katana |
| :--- | :--- | :--- | :--- | :--- |
| Full | 4.1 ms | 5.5 ms | 8.1 ms | 12.9 ms |
| "Lighter" | 1.8 ms | 2.4 ms | 3.4 ms | 5.0 ms |

If the PS4's CPU were about 4 times slower (**unmeasured estimate**), Mushihimesama in "Lighter" would be around 7 ms and
Akai Katana 20 ms, plus drawing. Mushihimesama must be measured on the console before adapting the rest.

**5.3 According to what is measured:**
1. Blitter drawing on another core. The game does not read VRAM, so only the order of operations must be preserved.
2. Reduced timing simulation.
3. Ahead-of-time translation of each game's code to C++ on the computer, compiled into the `.pkg`. Avoids the JIT on
   the console. That `.pkg` contains ROM-derived code: it is **for the owner's personal use only**.

The SH-3 JIT stays disabled on PS4.

**Speed policy (open decision):** the PS4 loop currently advances one game frame per 60 Hz display refresh, i.e. about
4% faster than the original CAVE 68000 boards (57.44 Hz) and 1.4% faster than PGM (59.18 Hz). Proposed: an
*original speed* option (default; repeats a frame every so often) and a *fluid 60 Hz* option.

**Done when:**
- [ ] DonPachi and DoDonPachi play on the console with picture, sound and controls, confirmed by the owner.
- [ ] Maximum `run_frame` below 16.7 ms over 10 minutes of play, according to the log.
- [ ] For each CV1000 and PGM game: measured time and reported result, including those that do not reach full speed.

---

## 6. Out of Scope

Netplay, training tools, rewind, shaders, a new launcher, Toaplan and Psikyo boards, and CAVE games with a Z80 (Air
Gallet, Hotdog Storm, Mazinger Z), even if ROMs are available.

## 7. Risks

| Risk | Response |
| :--- | :--- |
| CV1000 does not reach 60 fps on PS4 | Measure early (5.2); publish which games make it and which do not |
| The PS4 crash persists | Early phase 5.1, with a real log |
| The origin or license of an incorporated file is lost | Keep headers and maintain `THIRD_PARTY_NOTICES.md` |
| Silent regressions | `check_games.sh` and version control |
| PS4 memory is not enough for CV1000 | `launch.log` already records free memory per step; do not pre-reserve save-state slots |

## 8. Report at the End of Each Phase

Which games were tested and how; screenshots; test results; what remains unverified; third-party files added with their
license; and the decisions the owner needs to make.

---

## 9. Execution Log

### Phases 0, 1 and 2 — 2026-12-20

**Done and verified on Mac**
- Phase 0: `LICENSE` (GPL-3.0), `THIRD_PARTY_NOTICES.md`, `.gitignore`, a catalog with real CRCs (checked against the
  owner's ZIP files), a README with the real state, `tools/check_games.sh`.
- Phase 1: YMZ280B rewritten; CAVE 68000 machine driven by a per-game table (`kBoards`); DoDonPachi playable.
- Phase 2: ESP Ra.De., Guwange and Dangun Feveron playable (8 bpp and zoomed sprites, 8 bpp layers).
- Frame rate 57.44 Hz and picture composition at 155,648 cycles after the IRQ.
- Screenshots reviewed by eye: title, attract mode, ranking, gameplay with enemies, bombs, score and game over in all five games.
- 10,000 frames per game under ASan/UBSan: 0 errors. State saved and restored in another instance: 600 identical frames
  (picture and audio) in all five (`caveorbis_pc <zip> 1 --check-state FRAME:N`).
- New YMZ280B tests (register map, end of voice with IRQ, status clearing on read, PCM16, loop).
- PS4 `.pkg` rebuilt with no errors. **Not tested on the console.**

**Unverified**
- That the sound is right by ear. DoDonPachi and ESP Ra.De. reach full volume a few dozen samples per 20 s track;
  not adjusted.
- PS4: nothing (phase 5).
- The other sets of these games (clones, Japanese versions): only the sets listed by CRC load.
- Fine details against the board: exact 68000 instruction timings (approximate), line scroll and screen flipping
  (untested), and black sprite "shadows" appearing in Dangun Feveron and Guwange (assumed correct because they come
  from the palette; not cross-checked against another reference).

**Third-party files added:** none. The dependency on `third_party/musashi` was dropped (the old code remains unused).
`ps4-libjbc` **declares no license**: see `THIRD_PARTY_NOTICES.md`; it is not redistributed in this repository.

**Decisions the owner needs to make**
1. `ps4-libjbc`: ask the author for permission or replace it before distributing a `.pkg`.
2. The PS4 default speed policy (see 5.3).
