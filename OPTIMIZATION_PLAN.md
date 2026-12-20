# Hardware Accuracy and Optimization Plan for PS4 (Inspired by `spelunkomp`)

> **Status note:** this is a design plan. The real state of each board and the current execution plan are in
> [`PRD_MULTIBOARD.md`](PRD_MULTIBOARD.md).

**Goal:** get CAVE's shmups (**CV1000 SH-3**, **1st Gen 68000** and **IGS PGM**) running on a **base PlayStation 4
(AMD Jaguar 1.6 GHz)** with **hardware fidelity verified against a real PCB** (timing, *slowdown*, audio and latency),
without sacrificing 60 FPS or relying on *hacks*.

---

## 1. The Real Bottleneck on the PS4 (Cycle Budget)

On the **CAVE CV1000**, the SH-3 CPU runs at **102.4 MHz** (`~1,706,144` cycles per frame at `60.01838 Hz`).
On a **base PS4**, each AMD Jaguar core runs at **1.6 GHz** (`~26.6 million` cycles per frame):

- **Real budget:** only **~15.6 Jaguar cycles per SH-3 cycle** to run CPU + unified cache + bus/WCR + blitter + audio + presentation.
- **Engineering conclusion:** an interpreter or a hand-made JIT burns that margin on *dispatch* and decoding, forcing cuts in cache/bus accuracy to hold 60 FPS.
- **Key lesson from `spelunkomp`:** by moving machine-code translation (SH-3 / 68000 / Z80) to **Static Recompilation (AOT → C++)**, **Clang/LLVM (`-O3 -march=btver2 -mmovbe`)** does the heavy optimization *offline*. Game code drops to **~1–2 ms per frame**, leaving **>12 ms free** to simulate the hardware with **maximum fidelity** and eliminating Orbis OS's W^X/JIT problems entirely.

---

## 2. Ideas We Take from `spelunkomp` (and How We Adapt Them to the PS4)

| `spelunkomp` idea | Why it improves accuracy / speed on PS4 | How it fits into `CaveOrbis` |
| :--- | :--- | :--- |
| **1. Static recompilation (AOT → C++)** | Removes JIT/interpreter overhead and avoids W^X on Orbis OS; Clang optimizes with `MOVBE`, registers and *inlining* for `btver2`. | A new `tools/sh3_recomp` tool (and `m68k_recomp`) that translates the user's ROMs into C++ compilable into `.prx` modules or linked in, reusing 100% of `cv1k_machine`, `ep1c12` and `ymz770c`. |
| **2. Faithful SH-3 cache + bus + pipeline model** | CV1000's real *slowdown* comes from single-port cache contention (8 KB), `P2` (WCR) accesses and *write-back bursts*. | Inject static per-block cycle counters into the generated C++ and consult `Sh3Cache` (with a single-port and WCR model) only on real memory accesses. |
| **3. `EP1C12` blitter *End-of-List* interrupt** | CV1000 games depend on this exact IRQ for their *frame pacing* and *slowdown*. | Connect `Ep1c12Frontend::consume_irq()` to the exact cycle the command list ends (modeling *bus request gaps* and DDR VRAM page crossings) instead of a fixed per-frame IRQ. |
| **4. Calibration against a real PCB (*buffi*)** | Avoids eyeballed *slowdown*; guarantees the game feels identical to the arcade. | An automated *replay* harness that measures CPU cycles, blitter-stolen cycles and *frametime*, comparing against documented real-PCB measurements and MAME `cv1k`. |
| **5. Verification oracle (reference interpreter)** | Guarantees 0 silent bugs in the recompiled/optimized code. | Keep a complete `sh3_interp.cpp` as *Lockstep* mode on PC and as a *fallback* for dynamic indirect jumps or non-recompiled ROMs. |

---

## 3. Five-Stage Execution Plan

### Stage 1 — Base Hardware Accuracy (Without Touching AOT Yet)
Before optimizing further, the hardware model must be **100% faithful**:
1. **Complete the SH-3 (`sh3_interp.cpp`) and MC68000 instruction sets:**
   - Add the missing SH-3 instructions (`DIV0S`/`DIV1`, `MAC.L`/`MAC.W`, `TAS.B`, `TRAPA`, `CLRMAC`, `SETT`/`CLRT`, `ROTCL`/`ROTCR`/`ROTL`/`ROTR`, `SHAR`/`SHAL`, `XTRCT`, `LDC.L`/`STC.L`, `LDS.L`/`STS.L`, `MOV.B/W/L` with `GBR` and `R0`).
   - On the 68000, replace the in-house subset with **full Musashi** (MIT) in `third_party/musashi/` to guarantee real compatibility with all of CAVE 1st Gen and IGS PGM.
2. **Real unified cache and WCR model (`sh3_cache.cpp`):**
   - Model **single-port contention** between *instruction fetch* (every 2 16-bit instructions = one 32-bit read) and data accesses in `P0`/`P1`.
   - Apply real `WCR1`/`WCR2` latencies on uncached accesses (`P2`: `0xA0000000–0xBFFFFFFF`), including uncached SDRAM, NAND, `YMZ770C` and `EP1C12` registers.
3. **Exact `EP1C12` *End-of-List* IRQ and timing (`ep1c12_frontend.cpp` + `cv1k_machine.cpp`):**
   - Advance `ep_front_.advance_cycles()` granularly (every block/cycle slice, not once per frame) and fire the end-of-blit-list IRQ at the exact cycle.
   - Implement real decoding of `EP1C12` command lists (registers `0x18000000–0x18000057`) and the serial RTC/EEPROM controller (`0x10C00000`).
4. **Real AMMS-A / MPEG-1 Layer 2 decoder in `ymz770c.cpp`:**
   - Replace the approximate nibble decoding with a real decoder of Yamaha's modified MPEG-1 Layer 2 frames (`YMZ770C-F`) + phrase sequencer and `LA4708` filter.

### Stage 2 — Static Recompiler Prototype (AOT: SH-3 → C++)
Adopt `spelunkomp`'s central advantage for the PS4:
1. **Create `tools/sh3_recomp/`:**
   - A control-flow-graph (CFG) analyzer that walks the NOR/SDRAM from the boot vector, discovering functions, *switch/jump tables* and *constant pools* (`MOV.L @(disp, PC)`).
   - A clean C++ emitter that generates one C++ function per SH-3 function/block:
     - *Delay slots* resolved statically at translation time.
     - Static cycles accumulated per basic block (`ctx.cycles -= N`).
     - Memory accesses routed through `inline` *helpers* (`read32_p1`, `read32_p2`, `write32_io`) that use `MOVBE` on `btver2` and consult `Sh3Cache`.
     - A *dispatch* table for indirect jumps (`JMP @Rn`, `JSR @Rn`, `RTS`) with automatic *fallback* to the interpreter if it lands in dynamic code in SDRAM.
2. **Lockstep validation on PC:**
   - Run the recompiled C++ in parallel with `sh3_interp.cpp` for thousands of frames, verifying **0 divergences** in registers, `SR`, `PC`, SDRAM and the cycle counter.

### Stage 3 — Deep Optimization for the PS4 Microarchitecture (AMD Jaguar)
Squeeze the real PS4 hardware to the maximum:
1. **100% vectorized `EP1C12` blitter (128-bit SSE4.2 + VEX on Core 1):**
   - Implement the 4 missing SIMD *kernels* in `ep1c12_blitter.cpp` (currently only the opaque `is_fill` uses SSE4.2):
     - Opaque copy, 8 pixels/iteration (`_mm_loadu_si128` + `PSHUFB` *endian-swap* + `_mm_storeu_si128`).
     - Copy with transparency (`_mm_cmpeq_epi16` + `_mm_blendv_epi8`).
     - Vectorized *tinting* with neutral `0x20` (5-bit R/G/B extraction into 3 XMM registers, `_mm_mullo_epi16`, `_mm_srli_epi16(..., 5)`, saturation to 31).
     - Branchless vectorized 8-bit *alpha blending*.
2. **Direct `libSceVideoOut` presentation with *non-temporal stores* (`ps4_video_direct.cpp`):**
   - Replace `_mm_storeu_si128` with **`_mm_stream_si128`** into the `WC_GARLIC` framebuffers to avoid polluting Jaguar's L1 (32 KB) and L2 (2 MB) caches.
   - Vectorize the `RGB555 → BGRA8888` conversion in SSE4.2 (or a 64 KB LUT) instead of calling `rgb555_to_xrgb8888()` pixel by pixel.
3. **Alignment and zero *false sharing*:**
   - Align `Sh3State`, `Ep1c12Frontend`, `SpscQueue` and buffers shared between Core 0 (CPU), Core 1 (Blitter) and Core 2 (Render) to `alignas(64)` inside **L2 Cluster #0**, keeping Audio (`Core 4`) and I/O (`Core 5`) isolated in **L2 Cluster #1**.
4. **Zero *busy-wait* in flips and the blitter fence:**
   - Replace `std::this_thread::yield()` / `sceKernelUsleep(100)` in critical loops with kernel events/semaphores (`sceKernelWaitEqueue` for `libSceVideoOut` VBlank and *condvar/futex* in `Thread_Video`) to reduce latency and bus consumption.

### Stage 4 — Accuracy Calibration and Benchmarks on a Real PS4
1. **Deterministic calibration suite:**
   - Run recorded *replays* of peak-load scenes (*Mushihimesama Futari*, *DoDonPachi DFK*, *DoDonPachi*, *Ketsui*).
   - Measure in `selftest.json` (base PS4):
     - **Core 0 frametime (CPU + slowdown frontend):** target **`< 4 ms`** with AOT (`< 8 ms` with JIT).
     - **Core 1 frametime (`EP1C12` SIMD blitter):** target **`< 3 ms`** at bullet peaks.
     - **Core 2 frametime (`libSceVideoOut` SSE4.2 presentation):** target **`< 1.5 ms`**.
     - ***Slowdown* deviation against PCB/MAME `cv1k`:** **`< 2–3%`**.
     - **Audio underruns:** **`0`** in 30 continuous minutes (`57.55 Hz` / `59.17 Hz` / `60.01838 Hz`).

### Stage 5 — `.pkg` Verification in Docker + OpenOrbis
1. Validate `Dockerfile.ps4` + `ps4_pkg/build_pkg.sh` in a clean build producing `build-ps4/CaveOrbis.pkg`.
2. Try `-flto=thin` with OpenOrbis' `link.x` and measure the real gain in `selftest.json`.
3. Later (once accuracy is 100% validated) add the training utilities inspired by `spelunkomp`: in-RAM **Rewind** and **Hitbox Viewer**.

---

## 4. Immediate Priority (Next Concrete Step)
To maximize technical impact in logical order:
1. **First (Stage 1 + quick Stage 3):** complete the missing `sh3_interp.cpp` instructions, add the granular *end-of-list* IRQ in `ep1c12_frontend.cpp`/`cv1k_machine.cpp`, and vectorize the **4 SSE4.2 SIMD kernels** of `ep1c12_blitter.cpp` + `_mm_stream_si128` in `ps4_video_direct.cpp`.
2. **Second (Stage 2):** build the `tools/sh3_recomp` prototype (AOT SH-3 → C++) with automatic *Lockstep* verification against `sh3_interp.cpp`.
