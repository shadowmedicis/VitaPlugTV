# VitaPlugTV - PS Vita application (frontend + platform-vita + portable core)
set(VITA_APP_NAME "VitaPlugTV")
set(VITA_TITLEID  "VPTV00001")
set(VITA_VERSION  "01.00")   # app 1.0.0

set(ROOT ${CMAKE_SOURCE_DIR})
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d PARENTAL_LEVEL=1")

add_executable(VitaPlugTV
  main.c gfx.c text.c audio.c sys.c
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
)
target_compile_options(VitaPlugTV PRIVATE -Wall -Wextra -Wno-unused-parameter -Wno-format-truncation)
if(VPTV_RELEASE)
  target_compile_definitions(VitaPlugTV PRIVATE VPTV_RELEASE=1)
endif()
target_include_directories(VitaPlugTV PRIVATE $ENV{VITASDK}/arm-vita-eabi/include/freetype2)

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

target_link_libraries(VitaPlugTV
  vptv_core
  vita2d freetype png bz2 z m
  SceDisplay_stub SceGxm_stub SceSysmodule_stub SceCtrl_stub SceTouch_stub
  ScePgf_stub ScePvf_stub SceCommonDialog_stub SceAppUtil_stub SceAppMgr_stub
  ScePower_stub SceRtc_stub SceAudio_stub SceKernelDmacMgr_stub
)

vita_create_self(eboot.bin VitaPlugTV UNSAFE)
add_dependencies(VitaPlugTV testcard)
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
  # pre-installed drivers (MAME data, tools/mame2driver): read from app0:drivers/
  FILE ${ROOT}/drivers/jakks_gkr.ini drivers/jakks_gkr.ini
  FILE ${ROOT}/drivers/jakks.ini drivers/jakks.ini
  FILE ${ROOT}/drivers/spg2xx_other.ini drivers/spg2xx_other.ini
  FILE ${ROOT}/drivers/spg110.ini drivers/spg110.ini
)
