#include "ps4_io.hpp"

#if defined(CAVEORBIS_PLATFORM_PS4)
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/libkernel.h>
#endif

namespace cave {

bool Ps4Input::init() {
#if defined(CAVEORBIS_PLATFORM_PS4)
    OrbisUserServiceInitializeParams param{};
    param.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    sceUserServiceInitialize(&param);
    scePadInit();
    int uid = 0;
    if (sceUserServiceGetInitialUser(&uid) == 0) {
        pad_handle_ = scePadOpen(uid, 0, 0, nullptr);
    }
    return pad_handle_ >= 0;
#else
    return true;
#endif
}

PadState Ps4Input::poll() {
    PadState st{};
#if defined(CAVEORBIS_PLATFORM_PS4)
    st.connected = false;
    if (pad_handle_ >= 0) {
        OrbisPadData data{};
        if (scePadReadState(pad_handle_, &data) == 0 && data.connected) {
            struct Map { u32 orbis, pad; };
            static constexpr Map kMap[] = {
                {ORBIS_PAD_BUTTON_UP, pad::Up},           {ORBIS_PAD_BUTTON_DOWN, pad::Down},
                {ORBIS_PAD_BUTTON_LEFT, pad::Left},       {ORBIS_PAD_BUTTON_RIGHT, pad::Right},
                {ORBIS_PAD_BUTTON_CROSS, pad::Cross},     {ORBIS_PAD_BUTTON_CIRCLE, pad::Circle},
                {ORBIS_PAD_BUTTON_SQUARE, pad::Square},   {ORBIS_PAD_BUTTON_TRIANGLE, pad::Triangle},
                {ORBIS_PAD_BUTTON_L1, pad::L1},           {ORBIS_PAD_BUTTON_R1, pad::R1},
                {ORBIS_PAD_BUTTON_L2, pad::L2},           {ORBIS_PAD_BUTTON_R2, pad::R2},
                {ORBIS_PAD_BUTTON_L3, pad::L3},           {ORBIS_PAD_BUTTON_R3, pad::R3},
                {ORBIS_PAD_BUTTON_OPTIONS, pad::Options}, {ORBIS_PAD_BUTTON_TOUCH_PAD, pad::Touch},
            };
            for (const Map& m : kMap) {
                if (data.buttons & m.orbis) st.buttons |= m.pad;
            }
            st.lx = data.leftStick.x;
            st.ly = data.leftStick.y;
            st.connected = true;
        }
    }
#endif
    return st;
}

} // namespace cave
