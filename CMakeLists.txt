cmake_minimum_required(VERSION 3.16)
project(PiBench C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(PI_BUILD_MCU_LIB "Build minimal bare-metal MCU static library" OFF)

set(PI_CORE_SOURCES
    core/pi_bigint.c
    core/pi_bench.c
)

if(PI_BUILD_MCU_LIB)
    add_library(pi_bench_mcu STATIC ${PI_CORE_SOURCES} core/ports/pi_pal_mcu.c)
    target_include_directories(pi_bench_mcu PUBLIC core)
    target_compile_definitions(pi_bench_mcu PUBLIC
        PI_CFG_MCU=1
        PI_CFG_ENABLE_THREADS=0
        PI_CFG_ENABLE_NTT=0
    )
elseif(WIN32)
    add_library(pi_core_win STATIC ${PI_CORE_SOURCES} platform/windows/pi_pal_win32.c)
    target_include_directories(pi_core_win PUBLIC core)
    target_compile_options(pi_core_win PRIVATE -O3 -Wall -Wextra)

    # Native Windows GUI executable
    add_executable(PiBench_x64 WIN32
        platform/windows/gui_main.c
        platform/windows/app.rc
    )
    target_link_libraries(PiBench_x64 PRIVATE pi_core_win comctl32 gdi32 user32 advapi32)
    target_link_options(PiBench_x64 PRIVATE -municode)
    target_compile_options(PiBench_x64 PRIVATE -O3 -Wall -Wextra)

    # Optional CLI runner for verification & automation
    add_executable(PiBench_cli platform/windows/cli_main.c)
    target_link_libraries(PiBench_cli PRIVATE pi_core_win)
    target_compile_options(PiBench_cli PRIVATE -O3 -Wall -Wextra)
else()
    # Linux / Android / POSIX build
    add_library(pi_core_posix STATIC ${PI_CORE_SOURCES} core/ports/pi_pal_posix.c)
    target_include_directories(pi_core_posix PUBLIC core)
    target_link_libraries(pi_core_posix PUBLIC pthread)
    target_compile_options(pi_core_posix PRIVATE -O3 -Wall -Wextra)

    add_executable(pi_bench_cli platform/windows/cli_main.c)
    target_link_libraries(pi_bench_cli PRIVATE pi_core_posix)
endif()
