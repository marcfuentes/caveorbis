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

InputState Ps4Input::poll() {
    InputState st{};
#if defined(CAVEORBIS_PLATFORM_PS4)
    if (pad_handle_ >= 0) {
        OrbisPadData data{};
        if (scePadReadState(pad_handle_, &data) == 0 && data.connected) {
            const u32 b = data.buttons;
            if (b & ORBIS_PAD_BUTTON_UP)       st.p1_buttons |= (1u << 0);
            if (b & ORBIS_PAD_BUTTON_DOWN)     st.p1_buttons |= (1u << 1);
            if (b & ORBIS_PAD_BUTTON_LEFT)     st.p1_buttons |= (1u << 2);
            if (b & ORBIS_PAD_BUTTON_RIGHT)    st.p1_buttons |= (1u << 3);
            if (b & ORBIS_PAD_BUTTON_CROSS)    st.p1_buttons |= (1u << 4); // Shot
            if (b & ORBIS_PAD_BUTTON_CIRCLE)   st.p1_buttons |= (1u << 5); // Bomb
            if (b & ORBIS_PAD_BUTTON_SQUARE)   st.p1_buttons |= (1u << 6); // Full/Laser
            if (b & ORBIS_PAD_BUTTON_R2)       st.p1_buttons |= (1u << 7); // Coin
            if (b & ORBIS_PAD_BUTTON_OPTIONS)  st.p1_buttons |= (1u << 8); // Start
            if ((b & ORBIS_PAD_BUTTON_L3) && (b & ORBIS_PAD_BUTTON_R3)) st.osd_toggle = true;
            if (b & ORBIS_PAD_BUTTON_TOUCH_PAD) st.osd_toggle = true;
            if (b & ORBIS_PAD_BUTTON_L1) st.quick_save_hold = true;
            if (b & ORBIS_PAD_BUTTON_R1) st.quick_load = true;
            if (b & ORBIS_PAD_BUTTON_TRIANGLE) st.btn_triangle = true;
            if (b & ORBIS_PAD_BUTTON_L2) st.rewind_hold = true;
        }
    }
#endif
    return st;
}

} // namespace cave
