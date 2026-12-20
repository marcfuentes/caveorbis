# CaveOrbis — CAVE Arcade Board Emulator for PlayStation 4 and Mac

An emulator for CAVE's *shoot 'em up* arcade boards, targeting the PS4 (OpenOrbis `.pkg`) and Mac/PC.
License: **GPL-3.0-only** (see `LICENSE`).

> **ROMs:** this repository contains no ROMs. You must supply your own.

## Real Status of the Games

| Board | Games | Status |
| :--- | :--- | :--- |
| CAVE 68000 | DonPachi, DoDonPachi, Dangun Feveron, ESP Ra.De., Guwange | **Work on Mac** (picture, sound, gameplay, save states). Sound still to be confirmed by ear. Not tested on a PS4 |
| CAVE CV1000 | Mushihimesama, Ibara, Deathsmiles, Futari, Espgaluda II, Pink Sweets, Muchi Muchi Pork!, DoDonPachi DaiFukkatsu, Akai Katana, SaiDaiOuJou | **Work on Mac** (picture, sound, gameplay, save states), using the board model from [spelunkomp](https://github.com/tmcleroy/spelunkomp) (GPL-3.0). Sound still to be confirmed by ear. Speed on a PS4 is unknown and may not reach full speed |
| IGS PGM | Ketsui, Espgaluda, DoDonPachi DaiOuJou | **Does not work**: decryption and protection not implemented |

The work plan is in [`PRD_MULTIBOARD.md`](PRD_MULTIBOARD.md). A game only counts as supported if its title screen and
its gameplay can be seen.

## Building and Testing on the Host

```bash
cmake -S . -B build-pc -G Ninja -DBUILD_PS4=OFF
cmake --build build-pc --parallel
ctest --test-dir build-pc --output-on-failure
```

## Running a Game on the Mac

```bash
open build-pc/CaveOrbis.app          # window: 5 coin, 1 start, arrows, Z/X/C, P pause
build-pc/caveorbis_pc donpachi.zip 3000 --shot 2999:/tmp/a.bmp --wav /tmp/a.wav   # windowless runner
tools/check_games.sh <folder_with_roms>                                          # regression filter
```

## Dependency Not Included (PS4 only)

`third_party/ps4-libjbc/` (sandbox escape) is **not distributed in this repository** because its author declares no
license. To build the `.pkg`, fetch it yourself:

```bash
git clone https://github.com/sleirsgoevy/ps4-libjbc third_party/ps4-libjbc
```

## Building and Packaging the PS4 `.pkg` (Docker + OpenOrbis)

```bash
docker build -f Dockerfile.ps4 -t caveorbis-ps4 .
docker run --rm --platform linux/amd64 -v "$(pwd):/workspace" caveorbis-ps4
# Output: build-ps4/CaveOrbis.pkg (Title ID: CAVE00001)
```

## Paths on the PS4
- ROMs: `/data/caveorbis/roms/`
- Saves (NVRAM/EEPROM): `/data/caveorbis/saves/`
- Save states (LZ4): `/data/caveorbis/states/`
- Logs (`boot.log`, `launch.log`) and the self-test telemetry (`selftest.json`): `/data/caveorbis/logs/`
