# PRD: CaveOrbis v1.2 — Extreme PS4 Optimization, Static Recompilation (AOT) and Hardware Accuracy

> **Status note:** this document describes optimization goals. The real state of each board and the current execution
> plan are in [`PRD_MULTIBOARD.md`](PRD_MULTIBOARD.md). Its milestones must **not** be assumed complete.

| Field | Detail |
| :--- | :--- |
| **Version** | `1.0` (extends [PRD.md](PRD.md) v1.1) |
| **Main objective** | Maximize **hardware accuracy** (*timing*, *slowdown*, cache, blitter and audio) and **native performance on a base PS4 (AMD Jaguar 1.6 GHz)** |
| **Architectural reference** | The AOT paradigm of `tmcleroy/spelunkomp` + CV1000 PCB measurements (*buffi* / MAME `cv1k`) |
| **Codebase** | the repository root (`C++20` / `C11`, OpenOrbis PS4 + host PC CI) |
| **Deliverables** | High-fidelity core, the `tools/sh3_recomp` AOT tool, 4 `EP1C12` SIMD *kernels*, `_mm_stream_si128` presentation, a *Lockstep* suite + a verified `CaveOrbis.pkg` |

---

## 1. Problem and Hardware Budget on the PS4

On the **CAVE CV1000**, the Hitachi SH-3 CPU runs at **102.4 MHz** (`~1,706,144` SH-3 cycles per frame at `60.01838 Hz`).
On a **base PlayStation 4**, each AMD Jaguar core runs at **1.6 GHz** (`~26.6 million` host cycles per frame):

$$\text{Real budget} \approx \mathbf{15.6\text{ Jaguar cycles per SH-3 cycle}}$$

Within those 15.6 cycles per SH-3 instruction/cycle must fit: CPU execution, simulation of the 8 KB unified (single-port)
cache, WCR wait states, bus contention with the `EP1C12` blitter, rasterization, audio and presentation.

> [!IMPORTANT]
> **Central architectural decision:** adopt `spelunkomp`'s **static recompilation (AOT: SH-3 → C++)** approach as the
> primary engine for the CV1000 catalog on PS4. By delegating machine-code optimization to **Clang/LLVM
> (`-O3 -march=btver2 -mmovbe`)** at build time:
> 1. The emulated CPU drops to **< 2–4 ms per frame**, leaving ample room to model the hardware with **cycle accuracy**.
> 2. Orbis OS's **W^X / JIT** restrictions are eliminated entirely.
> 3. The reference interpreter (`sh3_interp.cpp`) stays intact as the **Lockstep oracle** and automatic *fallback* for dynamic code or non-recompiled ROMs.

---

## 2. Functional Requirements (Technical Specifications)

### FR-1: Complete SH-3 Reference Oracle and Single-Port Cache
- **Files:** `src/core/cpu/sh3/sh3_state.hpp`, `sh3_interp.cpp`, `sh3_cache.hpp`, `sh3_cache.cpp`
- **Requirements:**
  1. Complete the missing SH-3 (`HD6417709S`) instruction set:
     - Multiply/divide: `DIV0S`, `DIV1`, `MAC.L`, `MAC.W`, `CLRMAC`.
     - Rotates/shifts: `ROTCL`, `ROTCR`, `ROTL`, `ROTR`, `SHAL`, `SHAR`, `XTRCT`.
     - Arithmetic/flags: `ADDV`, `SUBV`, `NEGC`, `SETT`, `CLRT`, `TAS.B`.
     - System/control: `TRAPA`, `LDC.L`/`STC.L` (`SR`, `GBR`, `VBR`, `SSR`, `SPC`), `LDS.L`/`STS.L` (`MACH`, `MACL`, `PR`).
  2. **Unified cache model (8 KB, 4-way, single port) + WCR:**
     - Model single-port collisions between *instruction fetches* (every 2 16-bit instructions = one 32-bit read) and data reads/writes in `P0`/`P1`.
     - Apply the real latencies configured by `WCR1`/`WCR2` on uncached `P2` accesses (`0xA0000000–0xBFFFFFFF`) and *write-back* bursts when dirty lines are evicted to SDRAM.

### FR-2: Granular `EP1C12` Blitter Synchronization and *End-of-List* Interrupt
- **Files:** `src/core/video/ep1c12/ep1c12_frontend.hpp/.cpp`, `src/core/machines/cv1k_machine.cpp`
- **Requirements:**
  1. Replace the single per-frame advance (`ep_front_.advance_cycles(kCyclesPerFrame)`) with a **granular scheduler by *slices* / events** (e.g. 256–512-cycle *slices* or the next scheduled event).
  2. Model the execution of `EP1C12` command lists at `0x18000000–0x18000057`:
     - SDRAM bus-cycle stealing per pixel + mode (opaque / alpha / tint) + *bus request gaps* + page-crossing penalty in DDR VRAM.
     - **Exact firing of the *End-of-List* IRQ** (`ep_front_.consume_irq()`) at the cycle the blit list finishes, replicating the real CV1000 *frame pacing* and *slowdown*.
  3. Implement the **serial RTC/EEPROM** state machine at `0x10C00000` (persisted in `/data/caveorbis/saves/`).

### FR-3: AOT Static Recompiler (`tools/sh3_recomp`)
- **New files:** `tools/sh3_recomp/main.cpp`, `cfg_analyzer.hpp/.cpp`, `cpp_emitter.hpp/.cpp`, `src/core/cpu/sh3/sh3_aot_runtime.hpp`
- **Requirements:**
  1. **CLI:** `sh3_recomp --rom <nor_or_sdram.bin> --entry <0xA0000000> --out <dir> --id <game_id>`
  2. **CFG analysis:** discover basic blocks and functions from the entry point, resolve direct jumps (`BRA`, `BSR`, `BT`, `BF`, `BT/S`, `BF/S`), *constant pools* (`MOV.L @(disp, PC)` / `MOV.W @(disp, PC)`) and jump tables.
  3. **LLVM-optimizable C++20 emission:**
     - Resolve *delay slots* statically in the exact hardware order (evaluate condition/target → run the *delay slot* → transfer control).
     - Accumulate a block's static cycles in a single subtraction (`cpu.cycles_remaining -= N`).
     - Route memory accesses through `inline` *helpers* (`aot_read32_p1`, `aot_read32_p2`, `aot_write32_io`) that compile to `MOVBE` under `-march=btver2` and consult `Sh3Cache`.
     - A *dispatch* table (`switch` or function-pointer LUT) for `JMP @Rn`, `JSR @Rn`, `RTS`, `BRAF`, `BSRF` with an ***automatic fallback* to `sh3_step()`** if the target falls in unanalyzed or self-modified code in SDRAM.
  4. **Zero proprietary content:** the generated code only contains logic translated from the user's local ROM; graphics/audio assets are always read at runtime from `/data/caveorbis/roms/`.
  5. **AOT-vs-interpreter Lockstep verifier (CI):** run recompiled functions in parallel against `sh3_interp.cpp`, requiring **0 divergences** in `R0–R15`, `SR`, `PR`, `PC`, `MACH/MACL`, `cycles` and SDRAM.

### FR-4: Jaguar SIMD Kernels (128-bit SSE4.2+VEX) and *Zero-Cache-Pollution* Presentation
- **Files:** `src/core/video/ep1c12/ep1c12_blitter.cpp`, `src/platform/ps4/ps4_video_direct.cpp`, `src/core/common/spsc_queue.hpp`
- **Requirements:**
  1. Implement the **4 128-bit SIMD (`SSE4.2` + `VEX`) *kernels*** in `ep1c12_blitter.cpp` (processing **8 RGB555 pixels per iteration**, verified bit by bit against `blend_pixel_ref`):
     - **Kernel 1 (opaque copy):** `_mm_loadu_si128` + `_mm_shuffle_epi8` (Big-Endian *endian-swap*) + `_mm_storeu_si128`.
     - **Kernel 2 (transparent copy):** mask with `_mm_cmpeq_epi16` + branchless `_mm_blendv_epi8`.
     - **Kernel 3 (neutral `0x20` tinting):** unpack 5-bit R/G/B into 3 XMM registers, `_mm_mullo_epi16`, `_mm_srli_epi16(..., 5)`, `_mm_min_epi16(..., 31)` saturation and repacking.
     - **Kernel 4 (8-bit alpha blending):** vectorized linear mix `(src * alpha + dst * (255 - alpha)) >> 8`, branchless.
  2. **Direct `libSceVideoOut` presentation (`ps4_video_direct.cpp`):**
     - Vectorized `RGB555 → BGRA8888` conversion in L1 (64 KB LUT or SSE4.2 *unpacking*).
     - Use **non-temporal stores (`_mm_stream_si128` + `_mm_sfence`)** to the `WC_GARLIC` buffers to avoid evicting hot code/data from Jaguar's L1 (32 KB) and L2 (2 MB) caches.
  3. **Busy-wait-free synchronization and zero *false sharing*:**
     - Align `Sh3State`, `Ep1c12Frontend`, `SpscQueue` and atomic counters with `alignas(64)` across Core 0 (CPU), Core 1 (Blitter) and Core 2 (Render).
     - Replace `std::this_thread::yield()` / `sceKernelUsleep(100)` in the blitter *fence* and flip wait with synchronization events (`std::condition_variable` / `sceKernelWaitEqueue`).

### FR-5: Audio Fidelity (`YMZ770C` AMMS-A and Full `MC68000`)
- **Files:** `src/core/audio/ymz770c/ymz770c.cpp`, `third_party/musashi/`
- **Requirements:**
  1. Replace `ymz770c.cpp`'s approximate decoder with a real **AMMS-A (modified MPEG-1 Layer 2) frame** decoder + multichannel sequencer + `LA4708` filter on Core 4 (L2 Cluster #1).
  2. Integrate the full **MC68000** instruction set (full Musashi, MIT license) for real compatibility with the whole **CAVE 1st Gen** and **IGS PGM** catalog.

### FR-6: Competitive Training Utilities (After Accuracy Validation)
- **Files:** `src/core/common/rewind_buffer.hpp/.cpp`, `src/ui/hitbox_overlay.hpp/.cpp`
- **Requirements:**
  1. **In-RAM rewind:** a preallocated circular buffer (120–300 *snapshots* using VRAM *dirty-page tracking* + LZ4), activated with `L2` to rewind 5–10 seconds at no disk cost.
  2. **Hitbox viewer:** an optional RGB555 overlay based on declarative per-game RAM address tables (ship hitbox, bullets and bosses).

---

## 3. Non-Functional Requirements and Performance Budget (Base PS4)

| Metric | Mandatory budget (base PS4, 1.6 GHz) | Measurement method |
| :--- | :--- | :--- |
| **Core 0 — CPU + cache + `EP1C12` frontend** | **`< 4.0 ms`** average (AOT) / `< 8.0 ms` (JIT) | `selftest.json` / `sceKernelGetProcessTimeCounter` |
| **Core 1 — `EP1C12` SIMD blitter** | **`< 3.0 ms`** at bullet peaks | Internal per-frame profiler |
| **Core 2 — `libSceVideoOut` SSE4.2 presentation** | **`< 1.5 ms`** (TATE + integer scale + scanlines) | Internal per-frame profiler |
| **CV1000 *slowdown* fidelity** | Deviation **`< 3%`** against a real PCB / MAME `cv1k` | Deterministic *replay* harness |
| **Lockstep divergences (AOT vs interpreter)** | **`0`** divergences | `ctest` in CI |
| **Audio underruns** | **`0`** in 30 continuous minutes (`57.55` / `59.17` / `60.018 Hz`) | `Ps4Audio::underruns()` counter |
| **Hot-path heap allocations** | **`0`** `malloc`/`new` calls inside `run_frame()` | `operator new` interception test in CI |
| **Build quality** | **`0`** errors and **`0`** warnings with `-Wall -Wextra -Wshadow` | PC build and PS4 Docker build |

---

## 4. Milestone Execution Plan (with *Definition of Done*)

### Milestone M1 — SH-3 Accuracy, Single-Port Cache and *End-of-List* IRQ
- Complete the missing opcodes in `sh3_interp.cpp`, single-port contention + WCR in `sh3_cache.cpp`, granular advance + *end-of-list* IRQ in `ep1c12_frontend.cpp`/`cv1k_machine.cpp` and the serial RTC/EEPROM.
- **DoD:**
  - [ ] The `test_sh3` suite covers all the new opcodes (`DIV1`, `MAC`, `SHAR`, `ROTCL`, `LDC.L`/`STC.L`, etc.) and single-port cache collisions.
  - [ ] A dedicated test verifies the firing of `EP1C12`'s *End-of-List* IRQ at the exact cycle after a blit list completes.

### Milestone M2 — 4 `EP1C12` SIMD Kernels + `_mm_stream_si128` Presentation
- Implement the 4 SSE4.2+VEX *kernels* in `ep1c12_blitter.cpp`, *non-temporal stores* in `ps4_video_direct.cpp`, `alignas(64)` and *condvar*/event synchronization without *busy-wait*.
- **DoD:**
  - [ ] `test_ep1c12` verifies **bit-for-bit** equality (`0` differing pixels) between the reference path and the 4 SIMD *kernels* (opaque, transparent, tint `0x20` and 8-bit alpha).
  - [ ] A blitter microbenchmark on PC/PS4 confirms an improvement $\ge 3\times$ in 500+ sprite scenes.

### Milestone M3 — AOT Static Recompiler (`tools/sh3_recomp`) + Lockstep CI
- Implement `tools/sh3_recomp` (CFG analyzer + C++20 emitter + *dispatch* *runtime* and interpreter *fallback*).
- **DoD:**
  - [ ] `sh3_recomp` translates an SH-3 test binary (with *delay slots*, loops, *constant pools* and `BSR`/`RTS` calls) into C++20 that compiles with `0` warnings.
  - [ ] The **AOT-vs-interpreter Lockstep** test passes in `ctest` with **`0` divergences** in registers, memory and total cycles.

### Milestone M4 — Real AMMS-A Audio (`YMZ770C`) and Full `MC68000`
- Implement the MPEG-1 Layer 2 / AMMS-A decoder in `ymz770c.cpp` and integrate full Musashi into `third_party/musashi/`.
- **DoD:**
  - [ ] AMMS-A frame decoding tests and a 68000 opcode battery pass 100% in `ctest`.
  - [ ] A *zero-heap-alloc* test confirms `0` dynamic allocations during 600 frames of `run_frame()` + `generate_audio()`.

### Milestone M5 — PS4 Calibration, Docker `.pkg` and *Rewind / Hitbox* Suite
- Validate the full build in `Dockerfile.ps4` → `build-ps4/CaveOrbis.pkg` (evaluating `-flto=thin` with `link.x`), add in-RAM **Rewind** and **Hitbox Overlay**, and calibrate metrics in `selftest.json`.
- **DoD:**
  - [ ] `CaveOrbis.pkg` builds reproducibly in Docker with `0` errors.
  - [ ] `selftest.json` on PS4 meets all the Section 3 budgets (`CPU < 4 ms` AOT, `Blitter < 3 ms`, `0` audio underruns).
  - [ ] Rewind and Hitbox Overlay verified by automated tests on PC and on the console.
