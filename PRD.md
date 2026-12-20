# PRD: CaveOrbis — Optimized CAVE Shmup Arcade Board Emulator for PlayStation 4 (`.pkg`)

> **Status note:** this is the original product document. The current execution plan and the real state of each board
> are in [`PRD_MULTIBOARD.md`](PRD_MULTIBOARD.md) (multi-board plan). Where the two disagree, that one wins; the
> milestones below must **not** be assumed complete.

| Field | Detail |
| :--- | :--- |
| **Version** | `1.1` |
| **Target platform** | PlayStation 4 (Orbis OS / x86-64 AMD Jaguar, homebrew `.pkg` via OpenOrbis) |
| **Host platform (dev/CI)** | macOS / Linux x86-64 (development, *golden-frame testing* and *lockstep debugging*) |
| **Language** | `C++20` / `C11` |
| **Final deliverable** | `CaveOrbis.pkg` (`Title ID: CAVE00001`) working out of the box with no proprietary Sony libraries, full source code, an automated test suite and a reproducible Docker pipeline |

---

## 1. Product Purpose and Scope

### 1.1 Vision
Build **CaveOrbis**, a native high-performance emulator for PlayStation 4 specialized in **CAVE**'s shoot 'em up
(*danmaku*) arcade boards, designed from scratch to overcome the low IPC of the PS4's AMD Jaguar CPU (1.6 GHz) and deliver:

- **100% native speed** on a base PS4 (Fat/Slim) with no host drops.
- **Authentic hardware *slowdown*** (no manual underclock hacks).
- **Arcade-grade input latency**: $\le 2$ frames on CV1000, $\le 1$ frame with *Run-Ahead* on 1st Gen/PGM.
- **Competitive-shmup UX**: automatic TATE/YOKO orientation, *integer scaling*, *Rapid-Fire* at exact Hz, instant in-RAM
  *Practice Mode*, *Input Display* and lightweight CRT *shaders*.

### 1.2 Target Boards (by milestone)

| Milestone | Board / architecture | Target titles |
| :--- | :--- | :--- |
| **Milestone 1 (MVP)** | **CAVE 1st Generation** (Motorola 68000) | **1a (`YMZ280B`):** *DoDonPachi, ESP Ra.De., Guwange, Dangun Feveron*<br>**1b (`2× OKI M6295`):** *DonPachi* |
| **Milestone 2 (main core)** | **CAVE CV1000-B / CV1000-D** (Hitachi SH-3 + EP1C12 FPGA) | *Mushihimesama, Ibara, Espgaluda II, Pink Sweets, Muchi Muchi Pork!, Mushihimesama Futari, Deathsmiles, DoDonPachi DaiFukkatsu, Akai Katana, DoDonPachi SaiDaiOuJou*¹ |
| **Milestone 3 (full catalog)** | **IGS PGM / CAVE PGM** (68000 + Z80 + ICS2115 + `IGS027A` HLE) | *DoDonPachi DaiOuJou, Ketsui: Kizuna Jigoku Tachi, Espgaluda* |

> [!NOTE]
> ¹ CRC32 metadata for titles removed from upstream MAME (such as *Akai Katana* and *DoDonPachi SaiDaiOuJou*) is kept
> in a separate table inside the emulator's catalog.

### 1.3 Out of Scope and Legal Restrictions
- **DO NOT** include ROMs, NAND/NOR dumps, BIOS images, or Sony SDK / devkit-firmware proprietary binaries/SPRX files
  (including `libScePigletv2VSH.sprx` / `libSceShaccVSH.sprx`).
- Use exclusively the open-source **OpenOrbis PS4 Toolchain** and third-party code compatible with **GPL-3.0-only**,
  the project's license since 2026-12-20 (see `PRD_MULTIBOARD.md` §1).
- Games are loaded exclusively from the user's own storage on the PS4 (`/data/caveorbis/roms/`).

---

## 2. Technical Environment, Reuse Policy and PS4 Packaging (`.pkg`)

### 2.1 Toolchain and Compiler Flags (OpenOrbis)
- **SDK:** OpenOrbis PS4 Toolchain (`ooToolchain`, Clang/LLVM, `ld.lld`, `crt1.o`, `link.x`, `create-fself`,
  `create-gp4`, `PkgTool.Core`). A reproducible `Dockerfile.ps4` must be included to build the `.pkg` from any
  macOS/Linux host.
- **Target triple (OpenOrbis):** `--target=x86_64-pc-freebsd12-elf` (or `x86_64-ps4-elf` depending on the toolchain
  version in the Docker image; **DO NOT** use Sony's proprietary `x86_64-scei-ps4` triple).
- **Linking:** `ld.lld -pie --script $OO_PS4_TOOLCHAIN/link.x`, linking `$OO_PS4_TOOLCHAIN/lib/crt1.o`.
- **Mandatory compiler flags (Release):**

```text
-march=btver2 -mtune=btver2 -O3 -fPIC -fno-exceptions -fno-rtti -fomit-frame-pointer -msse4.2 -mavx -mmovbe
```

> [!IMPORTANT]
> - `-mmovbe` is **mandatory** to take advantage of AMD Jaguar's native `MOVBE` instruction for Big-Endian accesses
>   (SH-3 and 68000).
> - **LTO:** validate `-flto=thin` with OpenOrbis' `link.x` in Phase 0; enable it only if it does not break PIC
>   relocations or dynamic stubs.
> - Using `-ffast-math` in timing, CPU-cycle or deterministic-audio modules is **forbidden**.

- **Required Orbis system modules:**
  - `libkernel` (memory, `scePthread*` threads, `sceKernelGetProcessTimeCounter` time, `sceKernelDlsym` dynamic resolution for JIT)
  - `libSceVideoOut` (direct video output, *flips*, VBlank sync)
  - `libSceAudioOut` (48 kHz stereo PCM)
  - `libScePad` + `libSceUserService` (DualShock 4 / USB arcade sticks)
  - `libSceSysmodule`
  - **Optional (GLES2 backend):** `libScePigletv2VSH.sprx` + `libSceShaccVSH.sprx`, loaded dynamically only if they exist
    in `/data/self/system/common/lib/` or `/data/caveorbis/modules/` (supplied by the user; never packaged).

### 2.2 Build vs. Reuse Policy
To maximize delivery speed without compromising extreme performance on the PS4's Jaguar:

- **100% in-house development (the differentiating core):**
  - `sh3_interp`, `sh3_cache`, `sh3_jit_x64`, `x64_emitter`
  - `ep1c12_blitter` (reference + SIMD), `cv1k_machine`, `cave1_vdp`, `pgm_vdp`, `igs027a_sim`
  - `drc_resampler`, the `platform/ps4` backend and the UI/OSD
- **Libraries planned for `third_party/` (compatible with GPL-3.0-only, see `PRD_MULTIBOARD.md` §1):**
  - **Musashi** (MC68000) or a lightweight C/C++ equivalent.
  - A lightweight **Z80** core.
  - **miniz** (dependency-free `.zip` decompression).
  - **LZ4** (ultra-fast compression for persisting Save States).
  - Clean tables/decoder for **MPEG-1 Layer 2** as the basis for the `YMZ770C-F`'s proprietary AMMS-A codec.

### 2.3 `.pkg` Layout and Generation Pipeline
`ps4_pkg/build_pkg.sh` MUST run the whole flow:
1. Build the PIC ELF with Clang/LLVM + `ld.lld`.
2. Convert ELF → `eboot.bin` with `create-fself` (setting `--paid` / metadata compatible with homebrew/JIT under GoldHEN/HEN).
3. Generate `param.sfo` and the `CaveOrbis.gp4` descriptor with `create-gp4`.
4. Package `build-ps4/CaveOrbis.pkg` with `PkgTool.Core pkg_build`.

```text
CaveOrbis.pkg (Title ID: CAVE00001, Content ID: IV0000-CAVE00001_00-CAVEORBIS0000001)
├── eboot.bin                  # FSELF generated with create-fself
├── sce_module/
│   ├── libc.prx               # OpenOrbis runtime module
│   └── libSceFios2.prx        # OpenOrbis runtime module
├── sce_sys/
│   ├── param.sfo              # APP_TYPE=1, CATEGORY=gd, ATTRIBUTE=0
│   ├── icon0.png              # 512x512 PNG
│   └── pic0.png               # 1920x1080 PNG (optional)
└── assets/
    ├── shaders/               # GLSL ES 1.00 shaders (only if Piglet is available)
    └── font_bitmap.bin        # Lightweight bitmap font for the OSD (works without Piglet)
```

### 2.4 On-Console File System (Runtime)
On PS4 `getcwd()` is unreliable; **all paths MUST be absolute**:

| Type | Absolute path | Purpose |
| :--- | :--- | :--- |
| **Read-only** (`.pkg`) | `/app0/assets/...` | GLSL ES 1.00 shaders and bitmap font |
| **Read/write** | `/data/caveorbis/roms/` | `.zip` ROMs (MAME/FBNeo) or NAND/NOR folders |
| **Read/write** | `/data/caveorbis/saves/` | Per-game persistent EEPROM / NVRAM / high scores |
| **Read/write** | `/data/caveorbis/states/` | LZ4-compressed Save States (10 slots per game) |
| **Read/write** | `/data/caveorbis/config/` | Global configuration and per-game overrides (`<romname>.ini`) |
| **Read/write** | `/data/caveorbis/logs/` | Telemetry and Self-Test reports (`selftest.json`) |
| **Read/write** | `/data/caveorbis/modules/` | Alternate path for optional Piglet `.sprx` files |

---

## 3. Functional Hardware Specifications to Emulate

### 3.1 Board 1: CAVE 1st Generation (`68000`) — *Milestone 1*

| Component | Specification |
| :--- | :--- |
| **Main CPU** | Motorola MC68000 (Big-Endian) @ **16 MHz** |
| **Audio** | **Milestone 1a:** Yamaha `YMZ280B` (8-channel 4-bit ADPCM / 8–16-bit PCM) — *DoDonPachi, ESP Ra.De., Guwange, Dangun Feveron*<br>**Milestone 1b:** `2× OKI M6295` — *DonPachi* |
| **Video (custom VDP)** | 320×240, 15-bit RGB (32,768 colors), 1–4 *tilemap* layers (8×8 / 16×16, 16/256 colors), up to **1,024 sprites** (16×16 to 512×512) with HW zoom and line (*raster*) interrupts |
| **Orientation / refresh** | Vertical (**TATE**) by default · **57.55 Hz** (the real board measures 57.44 Hz, see `PRD_MULTIBOARD.md`) |

### 3.2 Board 2: CAVE CV1000-B / CV1000-D (`SH-3`) — *Milestone 2 (optimization priority)*

| Component | Specification |
| :--- | :--- |
| **Main CPU** | Hitachi/Renesas **SH-3 (`HD6417709S`, Big-Endian)** @ **fixed 102.4 MHz** (`12.8 MHz × 8`) on both CV1000-B and CV1000-D |
| **SH-3 architecture** | 32-bit RISC, 16-bit instructions, *delay slots*, register banks (`R0_BANK0..7` / `R0_BANK1..7`), **single-port unified cache** (8 KB on the 7709S), virtual regions `P0`/`P1`/`P2`/`P4`, `CCN`/`BSC`/`WCR` (*Wait Control Registers*), `TMU`, `DMAC`, `INTC` |
| **Blitter / GPU** | Altera Cyclone FPGA **`EP1C12`** (`ep1c12`) with **64 MB DDR VRAM** (`U6`/`U7`, `2× MT46V16M16`): copy/fill/stamp into an **RGB555** framebuffer (320×240), X/Y *flipping*, 8-bit *alpha blending* and *color tinting* (**HW quirk:** the neutral brightness value is `0x20`, not `0x1F`). No hardware zoom or rotation |
| **Slowdown model** | **Mandatory:** model SH-3 single-port cache contention, uncached accesses through the `P2` region (`0xA0000000–0xBFFFFFFF`) with `WCR` wait states, bus-cycle stealing by the `EP1C12` blitter and *bus request gaps*, replicating real PCB documentation (`buffis/cv1k_research` / MAME `cv1k.cpp`) |
| **Audio** | Yamaha **`YMZ770C-F`** (@ **16.384 MHz**): sequencer + proprietary AMMS-A decoder (a modified MPEG-1 Layer 2 variant) from dedicated Flash. Mono output on JAMMA (duplicate to stereo + optional `LA4708`-style low-pass filter) |
| **Memory and storage** | Main SDRAM (**8 MB** on CV1000-B / **16 MB** on CV1000-D), 64 MB FPGA DDR VRAM, boot NOR Flash (`MX29LV`), NAND Flash (`K9F1G08` for assets), serial RTC / EEPROM |
| **Orientation / refresh** | Vertical (**TATE**) for most of the catalog; Horizontal (**YOKO**) for *Deathsmiles* and *Akai Katana* · **60.01838 Hz** (`6.4 MHz / (407 × 262)` — measured on a real PCB) |

#### Required Memory Map (`CV1000` — SH-3 virtual and physical spaces)
- **SH-3 virtual regions:**
  - `P0` (`0x00000000–0x7FFFFFFF`) and `P1` (`0x80000000–0x9FFFFFFF`): **cached** access (masking the 3 high bits → physical `addr & 0x1FFFFFFF`).
  - `P2` (`0xA0000000–0xBFFFFFFF`): **UNCACHED** access (WCR penalty + SDRAM bus; e.g. `0xAC000000` uncached SDRAM, `0xB0000000–0xB8000000` peripherals).
  - `P4` (`0xE0000000–0xFFFFFFFF`): SH-3 internal registers (`CCN`, `BSC/WCR`, `TMU`, `INTC`, `DMAC`) and the memory-mapped cache array (`0xF0000000–0xF0FFFFFF`).
- **Physical addresses (`addr & 0x1FFFFFFF`):**
  - `0x00000000 – 0x003FFFFF`: boot NOR Flash (`U4`).
  - `0x0C000000 – 0x0C7FFFFF` (`0x0CFFFFFF` on CV1000-D): main SDRAM (work RAM).
  - `0x10000000 – 0x10000007`: NAND Flash controller (`K9F1G08`).
  - `0x10400000 – 0x10400007`: `YMZ770C-F` registers (uncached access with a bus penalty).
  - `0x10C00000 – 0x10C00007`: serial RTC / EEPROM interface.
  - `0x18000000 – 0x18000057`: `EP1C12` blitter control registers, VRAM transfers and commands.

### 3.3 Board 3: IGS PGM (`CAVE`) — *Milestone 3*

| Component | Specification |
| :--- | :--- |
| **Main CPU** | Motorola MC68000 (Big-Endian) @ **20 MHz** |
| **Audio CPU** | Zilog Z80 @ **8.468 MHz** + **ICS2115 WaveFront** (32-channel PCM *wavetable*) |
| **Protection and RTC** | `igs027a_sim` HLE simulation + 68k ROM decryption (`pgm_crypt`) for *DOJ, Ketsui, Espgaluda* + `V3021` RTC. *(The `IGS027A` ARM7's internal 16 KB ROMs are `NO_DUMP`; **DO NOT** implement an ARM7 CPU core)* |
| **Video** | 448×224, 15-bit RGB, 2 *tilemaps* (8×8 4bpp + 32×32 5bpp with *line-scroll*), 5bpp sprites with HW zoom |
| **Orientation / refresh** | Vertical (**TATE**) · **~59.17 Hz** |

---

## 4. Architecture and Extreme Optimization Requirements (PS4 Jaguar)

> [!CAUTION]
> The PS4's AMD Jaguar CPU runs at **1.6 GHz** with low IPC, 2 *clusters* of 4 cores (`L2 = 2 MB` per *cluster*) and
> supports **AVX1** (no 256-bit integer AVX2). A generic single-threaded interpreter will **NOT** reach 60 FPS on
> CV1000. The optimizations in this section are **non-negotiable**.

### 4.1 Thread Allocation and L2-Cluster-Aware *Core Pinning* (`scePthreadSetaffinity`)
The PS4 exposes 6 application cores split into 2 L2 *clusters* (`Cores 0–3` on L2 #0; `Cores 4–5` on L2 #1). Pinning the
threads avoids *cache thrashing* over the JIT cache and the blitter:

```mermaid
flowchart LR
    subgraph Cluster0["L2 Cluster #0 (2 MB shared)"]
        C0["Core 0: Thread_CPU\nSH-3 JIT x86-64 / 68k\nBus + Slowdown + EP1C12 Frontend"]
        C1["Core 1: Thread_Video\nEP1C12 Rasterizer SIMD (SSE4.2+VEX)\nor VDP (1st Gen / PGM)"]
        C2["Core 2: Thread_Render\nlibSceVideoOut SSE4.2 / Piglet GLES2\nOSD + libScePad (Late Polling)"]
        C3["Core 3: Free\nOrbis OS / Driver / Future"]
    end

    subgraph Cluster1["L2 Cluster #1 (2 MB shared)"]
        C4["Core 4: Thread_Audio\nYMZ770C / YMZ280B / ICS2115\nDRC Resampler -> libSceAudioOut"]
        C5["Core 5: Thread_IO\nROM/NAND Async + EEPROM\nLZ4 Save States"]
    end

    C0 -- "Lock-Free SPSC Queue" --> C1
    C0 -- "Lock-Free SPSC Queue" --> C4
    C1 -- "RGB555 Triple Buffer" --> C2
```

### 4.2 Dynamic Recompiler (x86-64 JIT) for the SH-3

1. **Executable memory management on Orbis OS (`ps4_jit.cpp`):**
   - Implement dynamic resolution through `sceKernelDlsym` (or direct `sys_jitshm_create` / `sys_jitshm_alias` *syscalls*) with a **3-level probing** strategy:
     - **Level 1 (preferred, W^X):** `sceKernelJitCreateSharedMemory` + `sceKernelJitCreateAliasOfSharedMemory` → dual mapping **RX** (execution) and **RW** (x86-64 emission).
     - **Level 2 (HEN/GoldHEN fallback):** `mmap(PROT_READ | PROT_WRITE | PROT_EXEC)` when the kernel payload allows direct `RWX` pages.
     - **Level 3 (safe fallback):** SH-3 interpreter + an explicit OSD/log warning (**never crash**).
   - On PC (macOS/Linux), abstract behind `PlatformJIT::allocate(size)` (`mmap` + `mprotect`, or `MAP_JIT` + `pthread_jit_write_protect_np` on Apple Silicon).

2. **JIT compiler design (`x64_emitter.hpp` + `sh3_jit_x64.cpp`):**
   - **Basic-block compilation** with direct ***block linking*** (jumping between hot blocks without going through the C++ *dispatcher*).
   - **Realistic x86-64 register allocation (System V ABI):**
     - Globally pin only 4 non-volatile registers: `RBP` (`CPUState*`), `RBX` (`cycles_remaining`), `R12` (`fastmem_page_lut`), `R13` (cached `SR` / `T-bit`).
     - Use a per-basic-block local allocator over volatile registers (`RAX`, `RCX`, `RDX`, `RSI`, `RDI`, `R8–R11`) + `R14–R15` to keep the most active SH-3 registers inside the block, spilling only dirty registers on exit or on *slow paths*.
   - **Big-Endian fastmem (`MOVBE`):** a page LUT (4 KB / 64 KB) distinguishing `P0`/`P1` (cached) from `P2` (uncached). Direct SDRAM reads/writes in 2–4 x86-64 instructions using `MOVBE` for hardware *endian-swap*; I/O accesses (`0x10xxxxxx`, `0x18xxxxxx`) or unmapped pages jump to C++ *slow paths*.
   - **Delay slots and constant pools:** compile every jump with a *delay slot* (`BT/S`, `BF/S`, `BRA`, `BSR`, `JMP`, `JSR`, `RTS`, `RTE`) atomically (no interrupts in between) and resolve `MOV.L @(disp, PC), Rn` loads using the slot's real address.
   - **Idle-loop detection:** detect VBlank/Blitter wait loops and fast-forward the cycle counter to the next scheduled event (preserving exact *slowdown* timing with ~25–40% less CPU load).
   - **Slowdown without IPC loss:** precompute each block's static cycle cost and subtract it once at the end; add dynamic penalties only on uncached accesses (`P2`/WCR), cache contention and blitter commands.
   - **Code coherency:** intercept SH-3 cache *flushes* (`CCR` and writes to `0xF0000000–0xF0FFFFFF`) together with marking pages executed from SDRAM, to selectively invalidate JIT blocks when the game decompresses code at boot.

3. **Lockstep verifier (PC/tests only):**
   - Runs every block simultaneously in `sh3_interp` and `sh3_jit_x64`, aborting with an exact dump on any discrepancy in registers, *flags* or memory.

### 4.3 Split Video Architecture, Jaguar SIMD and Dual PS4 Backend
- **Frontend / Backend separation in `EP1C12`:**
  - **Frontend (`Core 0`, synchronous with the SH-3):** immediately computes the blitter command's time, SDRAM bus-cycle stealing, *bus request gaps*, expiry of the *busy* bit and IRQ firing. The *slowdown* is **100% deterministic** and independent of `Core 1`.
  - **Backend (`Core 1`, asynchronous):** consumes immutable draw packets through a lock-free SPSC queue and rasterizes onto the framebuffer. Includes a synchronization barrier (*fence*) if the SH-3 overwrites a VRAM region still pending to be read by a queued *blit* or at the frame change.
- **Jaguar SIMD vectorization (128-bit SSE4.2 + VEX `-mavx`):**
  - Process **8 RGB555 pixels per iteration** using 128-bit XMM registers with 3-operand VEX encoding (Jaguar has no 256-bit AVX2 integer SIMD): 5-bit channel extraction, *tinting* with neutral `0x20` and branchless 8-bit alpha mixing.
  - **Zero hot-path dynamic allocations:** all buffers (framebuffers, SPSC queue, DSP buffers, Save State RAM slots) are preallocated when the game loads.
- **Dual presentation backend on PS4 (`Core 2`):**
  - **Primary backend — direct `libSceVideoOut` (Zero-SPRX, default):** integer scaling (3×/4× at 1080p), TATE rotation (0°/90°/270°), `RGB555 → XRGB8888` conversion and lightweight SSE4.2-vectorized *scanlines* directly on `libSceVideoOut`'s *flip* buffers. Guarantees immediate execution on any PS4 without Sony proprietary files.
  - **Optional backend — Piglet OpenGL ES 2.0:** enabled automatically (or from the menu) if the user provides `libScePigletv2VSH.sprx` + `libSceShaccVSH.sprx`. Uploads the 320×240 framebuffer in standard GLES 2.0 *core* `GL_RGBA` + `GL_UNSIGNED_SHORT_5_5_5_1` format (writing `(rgb555 << 1) | 1` at zero cost with exact 5-bit precision and no *bitwise* unpacking in GLSL ES 1.00) or a `GL_RGB` + `GL_UNSIGNED_SHORT_5_6_5` LUT, applying TATE, *integer scaling* and advanced CRT *shaders* on the AMD GCN GPU.

### 4.4 Audio and Refresh Synchronization (57.55 / 59.17 / 60.018 Hz → 60 Hz HDMI)
Since `57.55 Hz → 60 Hz` implies a `+4.26%` deviation and `59.17 Hz → 60 Hz` a `+1.40%` one (impossible to absorb with a pure `±0.5%` DRC), **two configurable modes** are implemented:

- **`Exact Arcade Speed`** *(default on CAVE 1st Gen — 57.55 Hz)*: decouples the emulation pace from the 60 Hz VSync using `sceKernelGetProcessTimeCounter` + *triple buffering*. Keeps game speed and musical pitch 100% faithful; the DRC (`±0.5%`) *resampler* only absorbs micro-drifts of the host clock toward `libSceAudioOut` (48 kHz stereo, 256–512 sample target).
- **`VSync Lock 60 Hz`** *(default on CV1000 — 60.018 Hz [`-0.03%`]; optional on PGM and 1st Gen)*: locks 1:1 to the 60 Hz VSync (zero *judder* and minimum latency), computing the base *resampling* ratio `60.0 / native_hz` and applying DRC (`±0.5%`) around that base ratio.

### 4.5 Shmup-Grade Latency, Run-Ahead and Save States `< 50 ms`
- **Late input polling:** read `libScePad` immediately before running the emulated frame.
- **Frame delay (`0–10 ms`):** delays the start of the frame after VBlank to reduce on-screen latency.
- **Run-Ahead (`1–2 frames`, 1st Gen and PGM):** during speculative frames the core MUST run synchronously and *headless* (disabling submission to `Thread_Video` and `Thread_Audio`); only the final visible frame rasterizes pixels and only the non-speculative frame produces audio.
- **Instant Save States (`< 50 ms` even with 80 MB on CV1000):**
  - **RAM slots for Practice Mode:** keep the active slots in the PS4's main memory (~4.5 GB available) → save/load in **`< 5 ms`**.
  - **VRAM dirty-page tracking (64 KB pages):** record only the modified pages of the 64 MB DDR VRAM relative to the base state (initial decompression) + asynchronous **LZ4** compression on `Thread_IO` when persisting to `/data/caveorbis/states/`.

---

## 5. User Interface Requirements (UX / OSD on PS4)

Rendered at **60 FPS** on both the direct `libSceVideoOut` backend (bitmap font) and Piglet GLES2, fully operable with a DualShock 4 or an arcade stick:

- **Main menu (game selector):**
  - Scan of `/data/caveorbis/roms/` with CRC32/set-name detection (clean title, board `[CAVE 1st]`, `[CV1000]`, `[PGM]`, native orientation and status). Launch in `< 2 s`.
- **In-game menu (OSD — `L3 + R3` or `Touchpad` shortcut):**
  - **Video:** per-game auto-orientation (`Auto TATE/YOKO`, `0°`, `90° CW`, `270° CCW`), *Integer Scaling*, backend (`Direct VideoOut` / `Piglet GLES2`), filter (`None`, `Scanlines`, `CRT Shader`).
  - **Audio & sync:** sync mode (`Exact Arcade Speed` / `VSync Lock 60 Hz`), CV1000 filter (`PCB Authentic LA4708` / `Clean Digital`), volume.
  - **Practice Mode / Save States:** 10 slots per game; quick shortcuts with overwrite protection (`L1` held `0.4 s` to save, `R1` instant tap to load), *Frame-Step*, *Slow-Motion* (`50%`) and *Input Display Overlay* (live stick + buttons).
  - **Hardware / slowdown:** slowdown (`Authentic Hardware` [default], `Reduced`, `No Slowdown`), direct access to the arcade **Test / Service Menu** and *DIP Switches*.
  - **Input & latency:** remapping (`Shot`, `Bomb`, `Laser/Full`, `Coin`, `Start`), *Auto-Fire / Rapid-Fire* at exact Hz (`30`, `20`, `15`, `12`, `10 Hz`) assignable to independent buttons, *Frame Delay* (`0–10 ms`), *Run-Ahead* (`0–2 frames` on 1st Gen/PGM).
  - **Performance HUD (optional):** FPS, CPU frametime (ms), blitter frametime (ms), audio buffer (%), JIT cache usage and active JIT mode (`W^X` / `RWX` / `Interp`).

---

## 6. Code Architecture and Repository Structure

Strict separation between `core/` (zero OS dependencies), `third_party/` and `platform/`:

```text
./
├── PRD.md                          # This document
├── CMakeLists.txt                  # Dual build: -DBUILD_PS4=ON/OFF
├── Dockerfile.ps4                  # Reproducible environment with the OpenOrbis Toolchain
├── cmake/
│   └── ps4-openorbis.cmake         # Toolchain file (-march=btver2 -mmovbe, link.x)
├── third_party/
│   ├── musashi/                    # MC68000 (MIT)
│   ├── z80/                        # Lightweight Z80 (MIT/BSD)
│   ├── miniz/                      # .zip decompression
│   └── lz4/                        # Fast Save State compression
├── src/
│   ├── core/
│   │   ├── common/                 # types.hpp, spsc_queue.hpp, profiler.hpp, rom_loader.hpp
│   │   ├── cpu/
│   │   │   └── sh3/                # sh3_interp.cpp, sh3_cache.cpp, sh3_jit_x64.cpp, x64_emitter.hpp
│   │   ├── video/
│   │   │   ├── ep1c12/             # ep1c12_frontend.cpp, ep1c12_blitter.cpp (ref + SIMD)
│   │   │   ├── cave1_vdp/          # CAVE 1st Gen tilemaps & sprites
│   │   │   └── pgm_vdp/            # IGS PGM tilemaps & sprites
│   │   ├── audio/
│   │   │   ├── ymz770c/            # CV1000 decoder/sequencer (AMMS-A + LA4708)
│   │   │   ├── ymz280b/            # CAVE 1st Gen audio
│   │   │   ├── okim6295/           # DonPachi audio
│   │   │   ├── ics2115/            # PGM audio (32-ch wavetable)
│   │   │   └── drc_resampler.hpp   # Dynamic Rate Control -> 48 kHz
│   │   └── machines/
│   │       ├── machine_interface.hpp
│   │       ├── cave1_machine.cpp
│   │       ├── cv1k_machine.cpp
│   │       ├── pgm_machine.cpp
│   │       ├── pgm_crypt.cpp       # PGM 68k ROM decryption
│   │       └── igs027a_sim.cpp     # CAVE PGM protection HLE
│   ├── platform/
│   │   ├── platform_interface.hpp  # Abstraction: Video, Audio, Input, JIT, Threads, FS
│   │   ├── pc/                     # Host runner (development, lockstep and CI)
│   │   └── ps4/                    # Native OpenOrbis backend
│   │       ├── main_ps4.cpp
│   │       ├── ps4_jit.cpp         # 3 levels (W^X dual-map / RWX / Interp)
│   │       ├── ps4_video_direct.cpp# libSceVideoOut + SSE4.2 TATE/Integer/Scanlines
│   │       ├── ps4_video_piglet.cpp# Optional Piglet GLES2 loading
│   │       ├── ps4_audio.cpp       # libSceAudioOut
│   │       ├── ps4_input.cpp       # libScePad
│   │       ├── ps4_threads.cpp     # scePthreadSetaffinity per L2 cluster
│   │       └── ps4_telemetry.cpp   # Self-Test -> /data/caveorbis/logs/selftest.json
│   └── ui/                         # Bitmap OSD + ROM manager and Practice Mode
├── shaders/
│   ├── present.vert                # TATE rotation + Integer Scaling (GLES 1.00)
│   └── present.frag                # GL_UNSIGNED_SHORT_5_5_5_1 + CRT Scanlines
├── ps4_pkg/
│   ├── build_pkg.sh                # create-fself + create-gp4 + PkgTool.Core -> CaveOrbis.pkg
│   └── sce_sys/                    # icon0.png, pic0.png, template param.sfo
└── tests/                          # CTest suite (opcodes, EP1C12, Lockstep, Golden CRC32)
```

---

## 7. Phased Execution Protocol

The agent advances **phase by phase** and does **NOT** move to the next one without meeting every exit criterion (*Definition of Done*):

### Phase 0 — Scaffolding and Dual CI (PC + PS4 `.pkg`)
- Create `CMakeLists.txt`, `cmake/ps4-openorbis.cmake`, `Dockerfile.ps4`, the base `third_party/` and `ps4_pkg/build_pkg.sh` (including `sce_module/`, `create-fself`, `create-gp4` and `PkgTool.Core`). Validate `-flto=thin` compatibility with `link.x`.
- **DoD:**
  - [ ] Builds with no errors on the host PC (`cmake --build build-pc`).
  - [ ] Produces an installable `CaveOrbis.pkg` via Docker/OpenOrbis that shows a test screen on the PS4 using direct `libSceVideoOut` (no external SPRX files).

### Phase 1 — Native PS4 Subsystems + JIT Smoke Test + Telemetry
- Implement `ps4_video_direct.cpp` (SSE4.2 integer scaling + TATE + *scanlines*), `ps4_video_piglet.cpp` (safe optional loading), `ps4_audio.cpp` (440 Hz tone), `ps4_input.cpp`, `ps4_threads.cpp` (L2-*cluster* *pinning*), `ps4_jit.cpp` (3 levels) and `ps4_telemetry.cpp`.
- **DoD:**
  - [ ] Self-Test mode on PS4 produces `/data/caveorbis/logs/selftest.json` verifying: x86-64 code emission and execution in `ps4_jit`, `0` *audio underruns*, `libScePad` response at 60 FPS and TATE rotation without FPS loss.

### Phase 2 — Functional MVP: CAVE 1st Gen (`68000`)
- **Phase 2a:** integrate `musashi`, implement `cave1_vdp`, `ymz280b`, `drc_resampler` (`Exact Arcade Speed` and `VSync Lock` modes), `cave1_machine`, a basic ROM UI and in-RAM Save States.
- **Phase 2b:** add `okim6295` for *DonPachi* and *Run-Ahead* support (1–2 *headless* frames).
- **DoD:**
  - [ ] *DoDonPachi*, *ESP Ra.De.* and *DonPachi* playable on PC (with *Golden Frame* CRC32 in CI) and in `CaveOrbis.pkg` at exactly `57.55 Hz` with TATE, clean audio and frametime `< 5 ms`.

### Phase 3 — Exact Reference: CAVE CV1000 (`SH-3` interpreter + `EP1C12` + `YMZ770C`)
- Implement `sh3_interp.cpp`, `sh3_cache.cpp` (unified cache + `P0`/`P1`/`P2`/`P4` regions + WCR), the NAND/NOR controller, 64 MB DDR VRAM, `ep1c12_frontend.cpp` (real *timing*/*slowdown* at `60.01838 Hz`), `ep1c12_blitter.cpp` (RGB555/alpha/tint `0x20` reference), `ymz770c` (AMMS-A mono) and `cv1k_machine.cpp`.
- **DoD:**
  - [ ] Boot and *gameplay* verified on PC with *Mushihimesama*, *Espgaluda II* and *Deathsmiles*.
  - [ ] SH-3 opcode unit tests, `P2`/cache memory tests and blitter tests 100% green; deterministic *replays* with saved *golden* hashes.

### Phase 4 — Extreme PS4 Optimization: SH-3 x86-64 JIT + SIMD Blitter
- Implement `x64_emitter.hpp` and `sh3_jit_x64.cpp` (`MOVBE` *fastmem*, per-block local register allocator, *block linking*, atomic *delay slots*, *idle-loop skip*, invalidation through `CCR`/`0xF0000000`).
- Validate with the **Lockstep Verifier** on PC (`0` divergences over 5 minutes of automated *gameplay*).
- Vectorize `ep1c12_blitter.cpp` with 128-bit SSE4.2+VEX on `Core 1` with a VRAM *fence*; add VRAM *dirty-page tracking* + LZ4 for Save States.
- **DoD:**
  - [ ] On a base PS4 (`1.6 GHz`), Self-Test reports **100% native speed (`60.018 Hz`)**, CPU+Blitter frametime **`< 10 ms` average (`< 14 ms` p99)** at bullet peaks of *Mushihimesama Futari* / *DFK*, in-RAM Save States `< 5 ms` and authentic *slowdown*.

### Phase 5 — IGS PGM Expansion
- Integrate `z80`, implement `ics2115`, `pgm_vdp`, `pgm_crypt`, `igs027a_sim` (`ddp3`/`ket`/`espgal` HLE), the `V3021` RTC and `pgm_machine.cpp`.
- **DoD:**
  - [ ] *DoDonPachi DaiOuJou*, *Ketsui* and *Espgaluda* playable at 100% speed in `CaveOrbis.pkg` with *Run-Ahead* support (1–2 frames).

### Phase 6 — Final Polish and `.pkg` Release
- Complete the full OSD, *Rapid-Fire* in Hz, overwrite protection in *Practice Mode*, *Frame-Step*, *Input Display*, the `LA4708` filter, optional CRT *shaders* (Piglet), warning cleanup (`-Wall -Wextra`) and `README.md`.
- **DoD:**
  - [ ] Stable final `CaveOrbis.pkg` (`> 30 min` with no *crashes* or *audio underruns*), validated with Self-Test on PS4 and a reproducible Docker build.

---

## 8. Acceptance Criteria and Automated Verification

| Category | Mandatory criterion |
| :--- | :--- |
| **Build & packaging** | The PC `cmake` build has `0` errors; `Dockerfile.ps4` + `build_pkg.sh` produce a valid `CaveOrbis.pkg` installable on a PS4 without Sony proprietary files |
| **Automated PC tests (`ctest`)** | Coverage of critical SH-3 opcodes (including *delay slots* and `MOVBE`), pixel-exact `EP1C12` (alpha + neutral tint `0x20`), Save State determinism, *Golden Frame* CRC32 over *replays* and JIT-vs-interpreter lockstep with `0` divergences |
| **PS4 telemetry (`selftest.json`)** | An automated test on a real console reports the active JIT mode, CPU+Blitter frametime `< 10 ms` average (`< 14 ms` p99) on CV1000 and `< 5 ms` on 1st Gen/PGM |
| **Audio & sync** | `0` *underruns* over 30 continuous minutes in both `Exact Arcade Speed` (57.55 Hz) and `VSync Lock 60 Hz` (CV1000 60.018 Hz) |
| **Memory** | `0` leaks and `0` `malloc`/`new` calls inside `run_frame()` |
| **Latency & UX** | TATE/YOKO auto-orientation with no FPS penalty, in-RAM Save States `< 5 ms` (asynchronous disk persistence `< 50 ms` perceived), total latency $\le 2$ frames ($\le 1$ with *Run-Ahead*) |
