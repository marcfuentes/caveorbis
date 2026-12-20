#include "../src/core/audio/drc_resampler.hpp"
#include "../src/core/audio/ymz280b/ymz280b.hpp"
#include "../src/core/audio/ymz770c/ymz770c.hpp"
#include "../src/core/machines/machine_interface.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <vector>

namespace {
std::atomic<bool> g_track_allocs{false};
std::atomic<std::size_t> g_alloc_count{0};
} // namespace

void* operator new(std::size_t sz) {
    if (g_track_allocs.load(std::memory_order_relaxed)) {
        g_alloc_count.fetch_add(1, std::memory_order_relaxed);
    }
    void* p = std::malloc(sz == 0 ? 1 : sz);
    if (!p) throw std::bad_alloc();
    return p;
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

int run_audio_drc_tests() {
    cave::DrcResampler drc;
    drc.configure(44100.0, 48000.0, cave::SyncMode::ExactArcadeSpeed, 57.55);
    drc.update_drc(0.75);

    std::vector<cave::s16> in(441 * 2, 1000);
    std::vector<cave::s16> out(512 * 2, 0);
    const std::size_t produced = drc.process(in.data(), 441, out.data(), 512);
    if (produced < 400 || produced > 512) {
        std::printf("FAIL test_audio_drc: unexpected resampled frame count %zu\n", produced);
        return 1;
    }

    // YMZ280B (against MAME's register map): the previous chip met none of this
    {
        using cave::u8;
        std::vector<u8> rom(0x1000, 0);
        for (std::size_t i = 0; i < rom.size(); ++i) rom[i] = static_cast<u8>(0x35 + (i * 7)); // datos ADPCM variados
        cave::Ymz280b y;
        y.init(rom.data(), rom.size());
        auto w = [&](u8 reg, u8 val) { y.write(0, reg); y.write(1, val); };
        auto setup = [&](int v, cave::u32 start, cave::u32 stop, cave::u32 loop_start, cave::u32 loop_end, u8 mode_bits) {
            const u8 b = static_cast<u8>(v * 4);
            w(0x20 + b, static_cast<u8>(start >> 16)); w(0x40 + b, static_cast<u8>(start >> 8)); w(0x60 + b, static_cast<u8>(start));
            w(0x21 + b, static_cast<u8>(loop_start >> 16)); w(0x41 + b, static_cast<u8>(loop_start >> 8)); w(0x61 + b, static_cast<u8>(loop_start));
            w(0x22 + b, static_cast<u8>(loop_end >> 16)); w(0x42 + b, static_cast<u8>(loop_end >> 8)); w(0x62 + b, static_cast<u8>(loop_end));
            w(0x23 + b, static_cast<u8>(stop >> 16)); w(0x43 + b, static_cast<u8>(stop >> 8)); w(0x63 + b, static_cast<u8>(stop));
            w(0x02 + b, 0xFF); w(0x03 + b, 0x08);
            w(0x00 + b, 0xFF);                       // low fnum: 256 steps per native sample
            w(0x01 + b, mode_bits);                  // high fnum, loop and mode
        };
        w(0xFE, 0xFF); // mask: all voices
        w(0xFF, 0x90); // key-on enabled + IRQ enabled
        // Start/end are written as byte addresses; start=0x10 bytes, stop=0x40 bytes
        setup(2, 0x10, 0x40, 0, 0, 0x21); // high fnum 1 (maximum step), mode 1 (ADPCM), no loop
        w(0x01 + 8, 0xA1);                // key-on
        cave::s32 l = 0, r = 0, peak = 0;
        bool irq_seen = false;
        for (int i = 0; i < 400; ++i) {
            y.next_sample(l, r);
            peak = std::max(peak, std::abs(l));
            irq_seen |= y.irq();
            if (!y.state().voice[2].playing) break;
        }
        if (peak == 0 || l != r) { // pan 8 = center: both sides equal
            std::printf("FAIL test_audio_drc: YMZ280B ADPCM silent or off-center (peak=%d)\n", peak);
            return 1;
        }
        if (!irq_seen || !(y.state().status & (1u << 2))) {
            std::printf("FAIL test_audio_drc: YMZ280B did not flag the end of voice 2 (status=%02X)\n", y.state().status);
            return 1;
        }
        y.read(1); // reading the status clears it and lowers the IRQ
        if (y.state().status != 0 || y.irq()) {
            std::printf("FAIL test_audio_drc: YMZ280B status is not cleared on read\n");
            return 1;
        }
        // Voice 5's address must not overwrite voice 2's (the previous map mixed them up)
        const cave::u32 start2 = y.state().voice[2].start;
        setup(5, 0x100, 0x200, 0, 0, 0x21);
        if (y.state().voice[2].start != start2 || y.state().voice[5].start != (0x100u << 1)) {
            std::printf("FAIL test_audio_drc: YMZ280B address register map\n");
            return 1;
        }
        // 16-bit PCM, low byte first: the first sample comes out as is
        rom[0x20] = 0x34; rom[0x21] = 0x12; // 0x1234
        setup(0, 0x20, 0x30, 0, 0, 0x61);
        w(0x01, 0xE1);
        y.next_sample(l, r);
        if (y.state().voice[0].curr_sample != 0x1234) {
            std::printf("FAIL test_audio_drc: YMZ280B PCM16 (%d)\n", y.state().voice[0].curr_sample);
            return 1;
        }
        // Loop: the voice keeps playing past its normal length
        setup(1, 0x10, 0x400, 0x10, 0x30, 0x31 | 0x10);
        w(0x01 + 4, 0xB1 | 0x10);
        for (int i = 0; i < 2000; ++i) y.next_sample(l, r);
        if (!y.state().voice[1].playing) {
            std::printf("FAIL test_audio_drc: YMZ280B loop is not sustained\n");
            return 1;
        }
    }

    // Verify YMZ770C AMMS-A (MPEG-1 Layer 2) frame decoder + LA4708 filter
    {
        std::vector<cave::u8> amms_rom(4096, 0x55);
        // Phrase 0 table entry -> offset 0x000040
        amms_rom[0] = 0x00; amms_rom[1] = 0x00; amms_rom[2] = 0x00; amms_rom[3] = 0x40;
        // Valid MPEG-1 Layer 2 sync header at 0x40: 0xFF 0xFD 0x90 0x00 (128kbps, 44.1kHz)
        amms_rom[0x40] = 0xFF; amms_rom[0x41] = 0xFD; amms_rom[0x42] = 0x90; amms_rom[0x43] = 0x00;
        // Non-zero subband allocation & scalefactors
        for (std::size_t k = 0x44; k < 0x180; ++k) amms_rom[k] = static_cast<cave::u8>((k * 37) | 0x22);

        cave::Ymz770c ymz770;
        ymz770.init(amms_rom.data(), amms_rom.size());
        ymz770.write_reg(0, 0x00); ymz770.write_reg(1, 0x00);
        ymz770.write_reg(0, 0x01); ymz770.write_reg(1, 0x00);
        ymz770.write_reg(0, 0x02); ymz770.write_reg(1, 0xFF);
        ymz770.write_reg(0, 0x03); ymz770.write_reg(1, 0x80); // Key on

        std::vector<cave::s16> pcm770(1024 * 2, 0);
        ymz770.generate_samples(pcm770.data(), 1024, 48000.0, true);
        bool amms_nz = false;
        for (cave::s16 s : pcm770) if (s != 0) { amms_nz = true; break; }
        if (!amms_nz) {
            std::printf("FAIL test_audio_drc: YMZ770C AMMS-A frame produced silence\n");
            return 1;
        }
    }

    // Zero-heap-alloc test: 600 frames of Cv1kMachine::run_frame() + generate_audio()
    {
        auto m = cave::create_cv1k_machine();
        cave::RomArchive arch;
        m->load_rom(arch, "mushisam");
        cave::MachineConfig cfg{};
        cfg.headless = true;
        std::vector<cave::s16> audio_out(800 * 2, 0);

        // Warm up 1 frame, then assert 0 heap allocations for 600 frames
        m->run_frame(0xFFFF, 0xFFFF, cfg);
        m->generate_audio(audio_out.data(), 800);

        g_alloc_count.store(0, std::memory_order_relaxed);
        g_track_allocs.store(true, std::memory_order_release);
        for (int f = 0; f < 600; ++f) {
            m->run_frame(0xFFFF, 0xFFFF, cfg);
            m->generate_audio(audio_out.data(), 800);
        }
        g_track_allocs.store(false, std::memory_order_release);
        const std::size_t allocs = g_alloc_count.load(std::memory_order_relaxed);
        if (allocs != 0) {
            std::printf("FAIL test_audio_drc: %zu heap allocations during 600 hot frames\n", allocs);
            return 1;
        }
    }

    std::printf("PASS test_audio_drc\n");
    return 0;
}
