# Build:  export VITASDK=/usr/local/vitasdk ; mkdir build && cd build && cmake .. && make
# Needs the VitaSDK toolchain plus these vdpm packages: vitaGL vitashark mathneon sdl2
cmake_minimum_required(VERSION 3.10)
if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(DEFINED ENV{VITASDK})
    set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "toolchain file")
  else()
    message(FATAL_ERROR "Please define VITASDK to point to your SDK path!")
  endif()
endif()
project(Audition4 C)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(VITA_APP_NAME "Audition 4")
set(VITA_TITLEID  "ADOV00001")
set(VITA_VERSION  "00.10")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -O2 -ffast-math -mfpu=neon -march=armv7-a -Wall -Wno-misleading-indentation")
set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-q")   # extended memory mode

add_executable(a2v ../src/a2v.c ../src/stb_vorbis_impl.c)
target_include_directories(a2v PRIVATE ../src)
target_link_libraries(a2v
  SDL2 vitaGL vitashark SceShaccCgExt mathneon taihen_stub SceShaccCg_stub
  SceKernelDmacMgr_stub SceGxm_stub SceDisplay_stub SceCtrl_stub SceAudio_stub SceAudioIn_stub
  ScePower_stub SceSysmodule_stub SceCommonDialog_stub SceAppMgr_stub SceAppUtil_stub SceIme_stub
  SceTouch_stub SceHid_stub SceMotion_stub SceIofilemgr_stub SceLibKernel_stub stdc++ pthread m c)

vita_create_self(eboot.bin a2v UNSAFE)
vita_create_vpk(Audition4.vpk ${VITA_TITLEID} eboot.bin
  VERSION ${VITA_VERSION} NAME ${VITA_APP_NAME}
  FILE ../src/font.ttf font.ttf
  FILE ../src/victory.ogg victory.ogg
  FILE sce_sys/icon0.png sce_sys/icon0.png
  FILE sce_sys/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE sce_sys/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE sce_sys/livearea/contents/template.xml sce_sys/livearea/contents/template.xml)
