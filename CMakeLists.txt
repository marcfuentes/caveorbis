cmake_minimum_required(VERSION 3.20)
project(CaveOrbis VERSION 1.15 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(BUILD_PS4 "Build native PlayStation 4 ELF using OpenOrbis Toolchain" OFF)
option(BUILD_TESTS "Build unit tests and lockstep verification suite" ON)

# Common warnings (strict, clean)
set(CAVEORBIS_WARNINGS -Wall -Wextra -Wshadow -Wno-unused-parameter)

if(BUILD_PS4)
    message(STATUS "Configuring CaveOrbis for PlayStation 4 (OpenOrbis / AMD Jaguar)")
    set(CAVEORBIS_ARCH_FLAGS
        -march=btver2
        -mtune=btver2
        -O3
        -fPIC
        -fno-exceptions
        -fno-rtti
        -fomit-frame-pointer
        -msse4.2
        -mavx
        -mmovbe
    )
    add_compile_definitions(CAVEORBIS_PLATFORM_PS4=1)
else()
    message(STATUS "Configuring CaveOrbis for Host PC (${CMAKE_SYSTEM_PROCESSOR})")
    set(CAVEORBIS_ARCH_FLAGS -O2)
    add_compile_definitions(CAVEORBIS_PLATFORM_PC=1)
endif()

# Core portable emulation library (zero OS dependencies)
add_library(caveorbis_core STATIC
    src/core/common/rom_loader.cpp
    src/core/common/save_state.cpp
    src/core/common/rewind_buffer.cpp
    src/core/cpu/m68k/m68k.cpp
    src/core/video/cave1_vdp/cave1_vdp.cpp
    src/core/video/pgm_vdp/pgm_vdp.cpp
    src/core/video/cv1k_raster.cpp
    src/core/audio/ymz280b/ymz280b.cpp
    src/core/audio/okim6295/okim6295.cpp
    src/core/audio/ics2115/ics2115.cpp
    src/core/machines/cave1_machine.cpp
    src/core/machines/cv1k_machine.cpp
    src/core/machines/pgm_machine.cpp
    src/core/machines/pgm_crypt.cpp
    src/core/machines/igs027a_sim.cpp
    src/ui/controls.cpp
    src/ui/settings.cpp
    src/ui/canvas.cpp
    src/ui/app_ui.cpp
    src/ui/rom_catalog.cpp
    src/ui/hitbox_overlay.cpp
    src/platform/ps4/ps4_jit.cpp
    src/platform/ps4/ps4_threads.cpp
    third_party/z80/z80.c
    third_party/spelunkomp/machine/sh3.cpp
    third_party/spelunkomp/machine/blitter.cpp
    third_party/spelunkomp/machine/cv1000.cpp
    third_party/spelunkomp/machine/ymz770.cpp
    third_party/spelunkomp/machine/amm_decoder.cpp
    third_party/spelunkomp/runtime/dispatch.cpp
    third_party/spelunkomp/runtime/fast_blocks.cpp
    third_party/spelunkomp/runtime/no_blocks.cpp
    third_party/miniz/miniz_tinfl.c
    third_party/lz4/lz4.c
)

target_include_directories(caveorbis_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_compile_definitions(caveorbis_core PUBLIC CAVEORBIS_VERSION="${PROJECT_VERSION}")
target_compile_options(caveorbis_core PRIVATE
    ${CAVEORBIS_WARNINGS}
    ${CAVEORBIS_ARCH_FLAGS}
)
if(NOT BUILD_PS4)
    find_package(Threads REQUIRED)
    target_link_libraries(caveorbis_core PUBLIC Threads::Threads) # (the CV1000's drawing thread)
endif()

# Third-party code (spelunkomp's CV1000 board): built without our strict warnings
file(GLOB SPELUNKOMP_SOURCES third_party/spelunkomp/machine/*.cpp third_party/spelunkomp/runtime/*.cpp)
set_source_files_properties(${SPELUNKOMP_SOURCES} PROPERTIES COMPILE_OPTIONS "-w")

if(BUILD_PS4)
    add_library(ps4_libjbc STATIC
        third_party/ps4-libjbc/jailbreak.c
        third_party/ps4-libjbc/kernelrw.c
        third_party/ps4-libjbc/utils.c
    )
    set_target_properties(ps4_libjbc PROPERTIES C_EXTENSIONS ON)
    target_compile_options(ps4_libjbc PRIVATE -O2 -fPIC -mno-red-zone)

    add_executable(CaveOrbis.elf
        src/platform/ps4/main_ps4.cpp
        src/platform/ps4/ps4_jbc.c
        src/platform/ps4/ps4_video_direct.cpp
        src/platform/ps4/ps4_video_piglet.cpp
        src/platform/ps4/ps4_audio.cpp
        src/platform/ps4/ps4_input.cpp
        src/platform/ps4/ps4_telemetry.cpp
        src/platform/ps4/ps4_memory.cpp
        src/platform/ps4/ps4_diag.cpp
    )
    target_link_libraries(CaveOrbis.elf PRIVATE caveorbis_core ps4_libjbc)
    target_compile_options(CaveOrbis.elf PRIVATE ${CAVEORBIS_WARNINGS} ${CAVEORBIS_ARCH_FLAGS})
    # OpenOrbis system stubs
    target_link_libraries(CaveOrbis.elf PRIVATE
        -lkernel
        -lSceVideoOut
        -lSceAudioOut
        -lScePad
        -lSceSystemService
        -lSceUserService
        -lSceSysmodule
        -lc
        -lc++
    )
else()
    add_executable(caveorbis_pc
        src/platform/pc/main_pc.cpp
    )
    target_link_libraries(caveorbis_pc PRIVATE caveorbis_core)
    target_compile_options(caveorbis_pc PRIVATE ${CAVEORBIS_WARNINGS} ${CAVEORBIS_ARCH_FLAGS})
    find_package(Threads REQUIRED)
    target_link_libraries(caveorbis_pc PRIVATE Threads::Threads)

    if(APPLE)
        enable_language(OBJCXX)
        set(CMAKE_OBJCXX_STANDARD 20)
        add_executable(CaveOrbisMac MACOSX_BUNDLE src/platform/mac/main_mac.mm)
        set_target_properties(CaveOrbisMac PROPERTIES
            OUTPUT_NAME CaveOrbis
            MACOSX_BUNDLE_BUNDLE_NAME CaveOrbis
            MACOSX_BUNDLE_GUI_IDENTIFIER local.caveorbis.mac)
        target_compile_options(CaveOrbisMac PRIVATE -fobjc-arc -O2 -Wno-deprecated-declarations)
        target_link_libraries(CaveOrbisMac PRIVATE caveorbis_core
            "-framework Cocoa" "-framework QuartzCore" "-framework AudioToolbox")
    endif()

    if(BUILD_TESTS)
        enable_testing()
        add_executable(caveorbis_tests
            tests/test_main.cpp
            tests/test_m68k_z80.cpp
            tests/test_audio_drc.cpp
            tests/test_savestate.cpp
            tests/test_rewind_hitbox.cpp
            tests/test_sh3_fast_blocks.cpp
            tests/test_cv1k_blit.cpp
            tests/test_ui.cpp
        )
        target_link_libraries(caveorbis_tests PRIVATE caveorbis_core Threads::Threads)
        target_compile_options(caveorbis_tests PRIVATE ${CAVEORBIS_WARNINGS} ${CAVEORBIS_ARCH_FLAGS})
        add_test(NAME CaveOrbisUnitTests COMMAND caveorbis_tests)
    endif()
endif()
