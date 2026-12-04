cmake_minimum_required(VERSION 3.16)

# VitaPlugTV - two targets from one tree:
#   -DVPTV_TARGET=desktop : portable core + test bench (host compiler), see scripts/test.sh
#   -DVPTV_TARGET=vita    : PS Vita VPK (VitaSDK toolchain), see scripts/build.sh
set(VPTV_TARGET "desktop" CACHE STRING "desktop or vita")

if(VPTV_TARGET STREQUAL "vita")
  if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
    if(DEFINED ENV{VITASDK})
      set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
    else()
      message(FATAL_ERROR "Please define VITASDK (or use scripts/vita.sh scripts/build.sh)")
    endif()
  endif()
endif()

project(VitaPlugTV C)
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

set(VPTV_VERSION "1.2.0")
find_package(Python3 COMPONENTS Interpreter REQUIRED)

# ---------------------------------------------------------------- core
# The core must give bit-identical results on x86-64 and ARM (golden hashes are
# shared by the desktop bench and the Vita autotest): no -ffast-math, no FMA contraction.
set(VPTV_CORE_SOURCES
  src/emu/api/vptv.c
  src/emu/cpu/unsp/unsp.c
  src/emu/cpu/unsp/unsp_ram1000.c
  src/emu/machine/spg2xx/spg2xx.c
  src/emu/machine/spg2xx/spg2xx_io.c
  src/emu/machine/i2cmem.c
  src/emu/machine/eeprom93.c
  src/emu/machine/spg243/jakks_gkr.c
  src/emu/video/spg2xx_video.c
  src/emu/video/spg_renderer.c
  src/emu/video/spg110_video.c
  src/emu/audio/spg2xx_audio.c
  src/emu/machine/spg2xx/spg2xx_sysdma.c
  third_party/rebox/zip.c
)
add_library(vptv_core STATIC ${VPTV_CORE_SOURCES})
target_include_directories(vptv_core PUBLIC src/emu/api)
target_compile_options(vptv_core PRIVATE -Wall -Wextra -Wno-unused-parameter -ffp-contract=off -fno-fast-math)
option(VPTV_RELEASE "Release build: no CPU trace hook, no developer badge, performance log only when detailed" OFF)
option(VPTV_CORE_THUMB "Vita: build the core in Thumb-2 instead of ARM (A/B test on the console)" OFF)
if(VPTV_RELEASE)
  target_compile_definitions(vptv_core PRIVATE VPTV_NO_TRACE=1)
endif()
if(VPTV_TARGET STREQUAL "vita" AND NOT VPTV_CORE_THUMB)
  # the interpreter in ARM mode (VitaSDK defaults to Thumb-2): measured with scripts/vitaperf.sh,
  # ARM makes ~2.5 % more instructions but 4-8 % fewer memory accesses than Thumb-2 on the same games
  target_compile_options(vptv_core PRIVATE -marm)
endif()
target_link_libraries(vptv_core PUBLIC z m)

# test card ROM (original program, assembled at build time)
set(VPTV_TESTCARD ${CMAKE_BINARY_DIR}/testcard.bin)
add_custom_command(
  OUTPUT ${VPTV_TESTCARD}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py ${CMAKE_SOURCE_DIR}/tests/roms/testcard.s ${VPTV_TESTCARD}
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/roms/testcard.s ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py
  COMMENT "Assembling the u'nSP test card")
set(VPTV_HWTEST ${CMAKE_BINARY_DIR}/hwtest.bin)
add_custom_command(
  OUTPUT ${VPTV_HWTEST}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py ${CMAKE_SOURCE_DIR}/tests/roms/hwtest.s ${VPTV_HWTEST} 0x20000
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/roms/hwtest.s ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py
  COMMENT "Assembling the u'nSP hardware test")
set(VPTV_SPG110TEST ${CMAKE_BINARY_DIR}/spg110test.bin)
add_custom_command(
  OUTPUT ${VPTV_SPG110TEST}
  COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py ${CMAKE_SOURCE_DIR}/tests/roms/spg110test.s ${VPTV_SPG110TEST} 0x20000
  DEPENDS ${CMAKE_SOURCE_DIR}/tests/roms/spg110test.s ${CMAKE_SOURCE_DIR}/tools/unsp_asm/unsp_asm.py
  COMMENT "Assembling the SPG110 test")
add_custom_target(testcard ALL DEPENDS ${VPTV_TESTCARD} ${VPTV_HWTEST} ${VPTV_SPG110TEST})

if(VPTV_TARGET STREQUAL "desktop")
  enable_testing()
  set(VPTV_WARN -Wall -Wextra -Wno-unused-parameter)

  add_executable(vptv_run tests/desktop/vptv_run.c tests/desktop/png.c)
  target_link_libraries(vptv_run vptv_core)
  target_compile_options(vptv_run PRIVATE ${VPTV_WARN})

  add_executable(test_unsp tests/cpu/test_unsp.c src/emu/cpu/unsp/unsp.c)
  target_include_directories(test_unsp PRIVATE src/emu/cpu/unsp)
  target_compile_options(test_unsp PRIVATE ${VPTV_WARN})
  add_test(NAME cpu_unsp COMMAND test_unsp)

  add_executable(test_api tests/desktop/test_api.c)
  target_link_libraries(test_api vptv_core)
  target_compile_options(test_api PRIVATE ${VPTV_WARN})
  add_test(NAME api_without_rom COMMAND test_api)

  add_executable(test_machine tests/machine/test_machine.c tests/desktop/png.c)
  target_link_libraries(test_machine vptv_core)
  target_compile_options(test_machine PRIVATE ${VPTV_WARN})
  add_dependencies(test_machine testcard)
  add_test(NAME machine_testcard COMMAND test_machine ${VPTV_TESTCARD} ${CMAKE_SOURCE_DIR}/tests/golden/testcard.txt ${CMAKE_BINARY_DIR}/testcard-frame.png)
  add_executable(test_hwtest tests/machine/test_hwtest.c tests/desktop/png.c)
  target_link_libraries(test_hwtest vptv_core)
  target_compile_options(test_hwtest PRIVATE ${VPTV_WARN})
  add_dependencies(test_hwtest testcard)
  add_test(NAME machine_hwtest COMMAND test_hwtest ${VPTV_HWTEST} ${CMAKE_SOURCE_DIR}/tests/golden/hwtest.txt ${CMAKE_BINARY_DIR}/hwtest-frame.png ${CMAKE_SOURCE_DIR}/drivers/jakks_gkr.ini)

  add_executable(test_async tests/desktop/test_async.c)
  target_link_libraries(test_async vptv_core)
  target_compile_options(test_async PRIVATE ${VPTV_WARN})
  add_dependencies(test_async testcard)
  add_test(NAME async_render_testcard COMMAND test_async ${VPTV_TESTCARD} jakks_gkr_mv_i2c 400)
  add_test(NAME async_render_hwtest COMMAND test_async ${VPTV_HWTEST} jakks_gkr_mv_i2c 400)
  add_test(NAME async_render_spg110 COMMAND test_async ${VPTV_SPG110TEST} "gkr:soc=110;map=4m;pa=plain;p3=0;name=spg110" 400)

  add_executable(test_spg110 tests/machine/test_spg110.c tests/desktop/png.c)
  target_link_libraries(test_spg110 vptv_core)
  target_compile_options(test_spg110 PRIVATE ${VPTV_WARN})
  add_dependencies(test_spg110 testcard)
  add_test(NAME machine_spg110 COMMAND test_spg110 ${VPTV_SPG110TEST} ${CMAKE_SOURCE_DIR}/tests/golden/spg110test.txt ${CMAKE_BINARY_DIR}/spg110-frame.png)

  add_executable(test_i2cmem tests/machine/test_i2cmem.c src/emu/machine/i2cmem.c)
  target_compile_options(test_i2cmem PRIVATE ${VPTV_WARN})
  add_test(NAME machine_i2c_eeprom COMMAND test_i2cmem)

  add_executable(test_eeprom93 tests/machine/test_eeprom93.c src/emu/machine/eeprom93.c)
  target_compile_options(test_eeprom93 PRIVATE ${VPTV_WARN})
  add_test(NAME machine_93c66_eeprom COMMAND test_eeprom93)

  add_executable(test_update_release tests/frontend/test_update_release.c src/frontend/update_release.c)
  target_compile_options(test_update_release PRIVATE ${VPTV_WARN})
  add_test(NAME frontend_update_release COMMAND test_update_release)

  # Optional: a user dump for a smoke run (never committed). cmake -DVPTV_USER_ROM=/path/jak_spdm.zip
  set(VPTV_USER_ROM "" CACHE FILEPATH "optional user dump for the smoke test")
  if(VPTV_USER_ROM)
    add_test(NAME user_rom_smoke COMMAND vptv_run --rom ${VPTV_USER_ROM} --machine jakks_gkr_mv_i2c --frames 600 --png-last ${CMAKE_BINARY_DIR}/user-rom-600.png)
  endif()
else()
  include("$ENV{VITASDK}/share/vita.cmake" REQUIRED)
  add_subdirectory(src/platform/vita)
endif()
