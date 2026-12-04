# VitaPlugTV - PS Vita application (frontend + platform-vita + portable core)
set(VITA_APP_NAME "VitaPlugTV")
set(VITA_TITLEID  "VPTV00001")
set(VITA_VERSION  "01.20")   # app 1.2.0

set(ROOT ${CMAKE_SOURCE_DIR})

# the update check compares APP_VERSION with the GitHub release tag: the three versions must agree
file(STRINGS ${ROOT}/src/frontend/app.h APP_VERSION_LINE REGEX "^#define APP_VERSION ")
string(REGEX REPLACE "^#define APP_VERSION \"([^\"]*)\".*" "\\1" APP_VERSION_H "${APP_VERSION_LINE}")
string(REGEX MATCH "^([0-9]+)\\.([0-9]+)" _v "${VPTV_VERSION}")
set(_sfo_ver "0${CMAKE_MATCH_1}.${CMAKE_MATCH_2}0")
if(NOT APP_VERSION_H STREQUAL VPTV_VERSION OR NOT VITA_VERSION STREQUAL _sfo_ver)
  message(FATAL_ERROR "version mismatch: CMakeLists ${VPTV_VERSION}, app.h ${APP_VERSION_H}, VITA_VERSION ${VITA_VERSION} (expected ${_sfo_ver})")
endif()
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d PARENTAL_LEVEL=1")

add_executable(VitaPlugTV
  main.c gfx.c text.c audio.c sys.c net_update.c promote.c
  ${ROOT}/src/frontend/app.c
  ${ROOT}/src/frontend/ui.c
  ${ROOT}/src/frontend/config.c
  ${ROOT}/src/frontend/library.c
  ${ROOT}/src/frontend/scr_main.c
  ${ROOT}/src/frontend/scr_library.c
  ${ROOT}/src/frontend/scr_settings.c
  ${ROOT}/src/frontend/scr_play.c
  ${ROOT}/src/frontend/autotest.c
  ${ROOT}/src/frontend/drivers.c
  ${ROOT}/src/frontend/gamemeta.c
  ${ROOT}/src/frontend/scr_browser.c
  ${ROOT}/src/frontend/update.c
  ${ROOT}/src/frontend/update_release.c
)
target_compile_options(VitaPlugTV PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation)
if(VPTV_RELEASE)
  target_compile_definitions(VitaPlugTV PRIVATE VPTV_RELEASE=1)
endif()
target_include_directories(VitaPlugTV PRIVATE $ENV{VITASDK}/arm-vita-eabi/include/freetype2)
target_compile_definitions(VitaPlugTV PRIVATE VPTV_TITLE_ID="${VITA_TITLEID}")
# update test build: reports this version to the update check (never in a release)
set(VPTV_UPDATE_TEST_VERSION "" CACHE STRING "pretend to be this version for the update check (testing)")
if(VPTV_UPDATE_TEST_VERSION)
  target_compile_definitions(VitaPlugTV PRIVATE VPTV_UPDATE_TEST_VERSION="${VPTV_UPDATE_TEST_VERSION}")
endif()

option(VPTV_AUTOTEST "Build the self-test variant (drives the UI, dumps screens, checks the core, exits)" OFF)
if(VPTV_AUTOTEST)
  # golden hashes of the desktop bench: the Vita build must produce the same bytes
  file(STRINGS ${ROOT}/tests/golden/testcard.txt GOLDEN_V REGEX "^video_frame120 ")
  file(STRINGS ${ROOT}/tests/golden/testcard.txt GOLDEN_A REGEX "^audio_a30 ")
  string(REGEX REPLACE "^video_frame120 " "" GOLDEN_V "${GOLDEN_V}")
  string(REGEX REPLACE "^audio_a30 " "" GOLDEN_A "${GOLDEN_A}")
  file(STRINGS ${ROOT}/tests/golden/hwtest.txt GOLDEN_HV REGEX "^video_frame60 ")
  file(STRINGS ${ROOT}/tests/golden/hwtest.txt GOLDEN_HA REGEX "^audio_60 ")
  string(REGEX REPLACE "^video_frame60 " "" GOLDEN_HV "${GOLDEN_HV}")
  string(REGEX REPLACE "^audio_60 " "" GOLDEN_HA "${GOLDEN_HA}")
  # its own data folder: a clean run every time, never the user's dumps / saves
  target_compile_definitions(VitaPlugTV PRIVATE VPTV_DATA="ux0:data/vitaplugtv_autotest")
  target_compile_definitions(VitaPlugTV PRIVATE VPTV_AUTOTEST=1 VPTV_GOLDEN_VIDEO=0x${GOLDEN_V} VPTV_GOLDEN_AUDIO=0x${GOLDEN_A}
    VPTV_GOLDEN_HW_VIDEO=0x${GOLDEN_HV} VPTV_GOLDEN_HW_AUDIO=0x${GOLDEN_HA})
endif()

# allocation counter for the diagnostic screen (sys.c __wrap_malloc ...)
target_link_options(VitaPlugTV PRIVATE -Wl,--wrap=malloc -Wl,--wrap=calloc -Wl,--wrap=realloc)
target_link_options(VitaPlugTV PRIVATE -Wl,--wrap=inet_pton)   # net_update.c: strict address parsing for libcurl

target_link_libraries(VitaPlugTV
  vptv_core
  vita2d freetype png bz2
  curl ssl crypto z zstd pthread m    # HTTPS for the updates (libcurl.pc order)
  SceDisplay_stub SceGxm_stub SceSysmodule_stub SceCtrl_stub SceTouch_stub
  ScePgf_stub ScePvf_stub SceCommonDialog_stub SceAppUtil_stub SceAppMgr_stub
  ScePower_stub SceRtc_stub SceAudio_stub SceKernelDmacMgr_stub
  SceNet_stub SceNetCtl_stub ScePromoterUtil_stub
)

# The updater app (VPTVUPDAT): installed and started by VitaPlugTV when it updates itself,
# it installs the new version and starts VitaPlugTV again (an app cannot replace itself).
add_executable(VitaPlugTVUpdater updater/main.c promote.c)
target_compile_options(VitaPlugTVUpdater PRIVATE -Wall -Wextra -Wno-unused-parameter)
target_compile_definitions(VitaPlugTVUpdater PRIVATE VPTV_TITLE_ID="${VITA_TITLEID}")
target_link_libraries(VitaPlugTVUpdater SceAppMgr_stub SceSysmodule_stub ScePromoterUtil_stub)
vita_create_self(updater.bin VitaPlugTVUpdater UNSAFE)
add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/updater_param.sfo
  COMMAND vita-mksfoex -s TITLE_ID=VPTVUPDAT -s APP_VER=01.00 -d PARENTAL_LEVEL=1 "VitaPlugTV Updater" ${CMAKE_CURRENT_BINARY_DIR}/updater_param.sfo
  VERBATIM)
add_custom_target(updater_files DEPENDS updater.bin ${CMAKE_CURRENT_BINARY_DIR}/updater_param.sfo)

vita_create_self(eboot.bin VitaPlugTV UNSAFE)
add_dependencies(VitaPlugTV testcard updater_files)
vita_create_vpk(VitaPlugTV.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION}
  NAME ${VITA_APP_NAME}
  FILE ${ROOT}/sce_sys/icon0.png sce_sys/icon0.png
  FILE ${ROOT}/sce_sys/pic0.png sce_sys/pic0.png
  FILE ${ROOT}/sce_sys/livearea/contents/bg0.png sce_sys/livearea/contents/bg0.png
  FILE ${ROOT}/sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${ROOT}/sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml
  FILE ${ROOT}/assets/fonts/Exo2-Medium.ttf assets/fonts/Exo2-Medium.ttf
  FILE ${ROOT}/assets/fonts/Exo2-SemiBold.ttf assets/fonts/Exo2-SemiBold.ttf
  FILE ${ROOT}/assets/fonts/Exo2-Bold.ttf assets/fonts/Exo2-Bold.ttf
  FILE ${ROOT}/assets/fonts/Exo2-ExtraBoldItalic.ttf assets/fonts/Exo2-ExtraBoldItalic.ttf
  FILE ${ROOT}/assets/fonts/Exo2-MediumItalic.ttf assets/fonts/Exo2-MediumItalic.ttf
  FILE ${ROOT}/assets/fonts/JetBrainsMono-Regular.ttf assets/fonts/JetBrainsMono-Regular.ttf
  FILE ${ROOT}/assets/fonts/OFL-Exo2.txt assets/fonts/OFL-Exo2.txt
  FILE ${ROOT}/assets/fonts/OFL-JetBrainsMono.txt assets/fonts/OFL-JetBrainsMono.txt
  FILE ${CMAKE_BINARY_DIR}/testcard.bin assets/testcard.bin
  FILE ${CMAKE_BINARY_DIR}/hwtest.bin assets/hwtest.bin
  FILE ${ROOT}/assets/backdrop.png assets/backdrop.png
  # updates: Mozilla CA list (curl.se, MPL-2.0), package header template (VitaShell, GPL-3.0), updater app
  FILE ${ROOT}/assets/cacert.pem assets/cacert.pem
  FILE ${ROOT}/assets/update/head.bin assets/update/head.bin
  FILE ${CMAKE_CURRENT_BINARY_DIR}/updater.bin updater/eboot.bin
  FILE ${CMAKE_CURRENT_BINARY_DIR}/updater_param.sfo updater/param.sfo
  # pre-installed drivers (MAME data, tools/mame2driver): read from app0:drivers/
  FILE ${ROOT}/drivers/jakks_gkr.ini drivers/jakks_gkr.ini
  FILE ${ROOT}/drivers/jakks.ini drivers/jakks.ini
  FILE ${ROOT}/drivers/spg2xx_other.ini drivers/spg2xx_other.ini
  FILE ${ROOT}/drivers/spg110.ini drivers/spg110.ini
)
