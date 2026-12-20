// CaveOrbis for macOS: window, keyboard and audio to try the games without the PS4.
#import <AudioToolbox/AudioToolbox.h>
#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include "../../core/common/rom_loader.hpp"
#include "../../core/machines/machine_interface.hpp"
#include "../../ui/rom_catalog.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace cave {
std::unique_ptr<MachineInterface> create_cave1_machine();
std::unique_ptr<MachineInterface> create_cv1k_machine();
std::unique_ptr<MachineInterface> create_pgm_machine();
} // namespace cave

using namespace cave;

// Queue between the emulation (main thread) and the AudioQueue thread
class AudioOut {
public:
    void start() {
        AudioStreamBasicDescription fmt{};
        fmt.mSampleRate = 48000;
        fmt.mFormatID = kAudioFormatLinearPCM;
        fmt.mFormatFlags = kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked;
        fmt.mBitsPerChannel = 16;
        fmt.mChannelsPerFrame = 2;
        fmt.mBytesPerFrame = fmt.mBytesPerPacket = 4;
        fmt.mFramesPerPacket = 1;
        if (AudioQueueNewOutput(&fmt, &AudioOut::callback, this, nullptr, nullptr, 0, &queue_) != noErr) return;
        for (int i = 0; i < 3; ++i) {
            AudioQueueBufferRef b = nullptr;
            if (AudioQueueAllocateBuffer(queue_, kBufBytes, &b) == noErr) callback(this, queue_, b);
        }
        AudioQueueStart(queue_, nullptr);
    }
    void push(const std::vector<s16>& s, std::size_t count) {
        std::lock_guard<std::mutex> lk(m_);
        if (fifo_.size() > 48000 / 5 * 2) return; // more than 200 ms behind: drop
        fifo_.insert(fifo_.end(), s.begin(), s.begin() + static_cast<std::ptrdiff_t>(count));
    }

private:
    static constexpr UInt32 kBufBytes = 1024 * 4;
    static void callback(void* self, AudioQueueRef q, AudioQueueBufferRef b) {
        auto* a = static_cast<AudioOut*>(self);
        std::memset(b->mAudioData, 0, kBufBytes);
        {
            std::lock_guard<std::mutex> lk(a->m_);
            const std::size_t n = std::min<std::size_t>(a->fifo_.size(), kBufBytes / 2);
            std::memcpy(b->mAudioData, a->fifo_.data(), n * 2);
            a->fifo_.erase(a->fifo_.begin(), a->fifo_.begin() + static_cast<std::ptrdiff_t>(n));
        }
        b->mAudioDataByteSize = kBufBytes;
        AudioQueueEnqueueBuffer(q, b, 0, nullptr);
    }
    AudioQueueRef queue_ = nullptr;
    std::mutex m_;
    std::vector<s16> fifo_;
};

static u16 button_for_key(unsigned short key) {
    switch (key) {
        case 126: return 1u << 0;  // up
        case 125: return 1u << 1;  // down
        case 123: return 1u << 2;  // left
        case 124: return 1u << 3;  // right
        case 6:   return 1u << 4;  // Z: shot
        case 7:   return 1u << 5;  // X: bomb
        case 8:   return 1u << 6;  // C: button 3
        case 23:  return 1u << 7;  // 5: coin
        case 18:  return 1u << 8;  // 1: start
        default:  return 0;
    }
}

@interface GameView : NSView {
@public
    u16 _buttons;
    BOOL _paused;
}
@end

@implementation GameView
- (BOOL)acceptsFirstResponder { return YES; }
- (void)keyDown:(NSEvent*)e {
    if (e.isARepeat) return;
    if (e.keyCode == 35) _paused = !_paused; // P
    _buttons |= button_for_key(e.keyCode);
}
- (void)keyUp:(NSEvent*)e { _buttons &= static_cast<u16>(~button_for_key(e.keyCode)); }
@end

@interface AppDelegate : NSObject <NSApplicationDelegate, NSWindowDelegate>
@property(copy) NSString* romPath;
@end

@implementation AppDelegate {
    std::unique_ptr<MachineInterface> _machine;
    AudioOut _audio;
    NSWindow* _window;
    GameView* _view;
    CFTimeInterval _next;
    double _audioFrac;
    std::vector<s16> _pcm;
    std::vector<u32> _rgba;
}

- (NSString*)load:(NSString*)path {
    const std::string p = path.UTF8String;
    RomArchive archive;
    if (!archive.load_zip(p)) return @"Could not read the .zip file.";
    const auto* game = RomCatalog::identify(archive);
    if (!game) game = RomCatalog::identify_by_filename(p);
    if (!game) return @"Game not recognized.";
    auto m = game->board == HardwareBoard::Cave1stGen ? create_cave1_machine()
           : game->board == HardwareBoard::CaveCV1000 ? create_cv1k_machine()
                                                      : create_pgm_machine();
    if (!m->load_rom(archive, game->set_name)) {
        return [NSString stringWithFormat:@"%s: incomplete ROM or game not supported yet.", game->title];
    }
    _machine = std::move(m);
    _window.title = [NSString stringWithFormat:@"CaveOrbis — %s", game->title];
    return nil;
}

- (void)applicationDidFinishLaunching:(NSNotification*)n {
    _window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 600, 800)
                                          styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable |
                                                    NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskResizable
                                            backing:NSBackingStoreBuffered
                                              defer:NO];
    _window.releasedWhenClosed = NO;
    _window.delegate = self;

    while (!_machine) {
        if (!self.romPath) {
            NSOpenPanel* panel = [NSOpenPanel openPanel];
            panel.message = @"Choose the ROM (.zip)";
            panel.allowedFileTypes = @[ @"zip" ];
            if ([panel runModal] != NSModalResponseOK) { [NSApp terminate:nil]; return; }
            self.romPath = panel.URL.path;
        }
        if (NSString* err = [self load:self.romPath]) {
            NSAlert* a = [NSAlert new];
            a.messageText = @"Cannot open the ROM";
            a.informativeText = err;
            [a runModal];
            self.romPath = nil;
        }
    }

    const bool yoko = _machine->default_orientation() == Orientation::Yoko;
    [_window setContentSize:yoko ? NSMakeSize(960, 720) : NSMakeSize(600, 800)];
    _view = [[GameView alloc] initWithFrame:NSMakeRect(0, 0, 600, 800)];
    _view.wantsLayer = YES;
    _view.layer.backgroundColor = NSColor.blackColor.CGColor;
    _view.layer.magnificationFilter = kCAFilterNearest;
    _view.layer.contentsGravity = kCAGravityResizeAspect;
    _window.contentView = _view;
    [_window center];
    [_window makeKeyAndOrderFront:nil];
    [_window makeFirstResponder:_view];
    [NSApp activateIgnoringOtherApps:YES];

    _pcm.resize(2048 * 2);
    _audio.start();
    _next = CACurrentMediaTime();
    NSTimer* t = [NSTimer timerWithTimeInterval:1.0 / 240 target:self selector:@selector(tick:) userInfo:nil repeats:YES];
    [NSRunLoop.mainRunLoop addTimer:t forMode:NSRunLoopCommonModes];
}

- (void)tick:(NSTimer*)t {
    const CFTimeInterval now = CACurrentMediaTime();
    if (_view->_paused || now - _next > 0.25) _next = now; // without accumulating lag
    if (_view->_paused || now < _next) return;

    MachineConfig cfg{};
    const double hz = _machine->native_refresh_hz();
    while (_next <= now) {
        _next += 1.0 / hz;
        _machine->run_frame(static_cast<u16>(~_view->_buttons), 0xFFFF, cfg);
        _audioFrac += 48000.0 / hz;
        const auto frames = static_cast<std::size_t>(_audioFrac);
        _audioFrac -= static_cast<double>(frames);
        _machine->generate_audio(_pcm.data(), frames);
        _audio.push(_pcm, frames * 2);
    }
    [self present];
}

- (void)present {
    const u32 w = _machine->width(), h = _machine->height();
    const Orientation o = _machine->default_orientation();
    const u32 ow = o == Orientation::Yoko ? w : h, oh = o == Orientation::Yoko ? h : w;
    _rgba.resize(static_cast<std::size_t>(ow) * oh);
    const u16* fb = _machine->framebuffer_rgb555();
    for (u32 y = 0; y < oh; ++y) {
        for (u32 x = 0; x < ow; ++x) {
            u32 sx = x, sy = y;
            if (o == Orientation::TateCW) { sx = y; sy = h - 1 - x; }
            else if (o == Orientation::TateCCW) { sx = w - 1 - y; sy = x; }
            _rgba[y * ow + x] = rgb555_to_xrgb8888(fb[sy * w + sx]);
        }
    }
    NSData* data = [NSData dataWithBytes:_rgba.data() length:_rgba.size() * 4];
    CGDataProviderRef prov = CGDataProviderCreateWithCFData((__bridge CFDataRef)data);
    CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
    const CGBitmapInfo info = static_cast<CGBitmapInfo>(kCGImageAlphaNoneSkipFirst) | kCGBitmapByteOrder32Little;
    CGImageRef img = CGImageCreate(ow, oh, 8, 32, ow * 4, cs, info, prov, nullptr, false, kCGRenderingIntentDefault);
    [CATransaction begin];
    [CATransaction setDisableActions:YES];
    _view.layer.contents = (__bridge id)img;
    [CATransaction commit];
    CGImageRelease(img);
    CGColorSpaceRelease(cs);
    CGDataProviderRelease(prov);
}

- (void)windowDidResignKey:(NSNotification*)n { if (_view) _view->_buttons = 0; }
- (void)windowWillClose:(NSNotification*)n { [NSApp terminate:nil]; }
@end

int main(int argc, const char** argv) {
    @autoreleasepool {
        NSApplication* app = [NSApplication sharedApplication];
        app.activationPolicy = NSApplicationActivationPolicyRegular;
        NSMenu* bar = [NSMenu new];
        NSMenuItem* item = [bar addItemWithTitle:@"" action:nil keyEquivalent:@""];
        item.submenu = [NSMenu new];
        [item.submenu addItemWithTitle:@"Quit CaveOrbis" action:@selector(terminate:) keyEquivalent:@"q"];
        app.mainMenu = bar;
        AppDelegate* d = [AppDelegate new];
        if (argc > 1 && argv[1][0] != '-') d.romPath = @(argv[1]);
        app.delegate = d;
        [app run];
    }
    return 0;
}
