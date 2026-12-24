cmake_minimum_required(VERSION 3.25)
project(MGARecomp LANGUAGES C CXX)

set(MGA_GEN_DIR "${CMAKE_SOURCE_DIR}/build/mga/gen" CACHE PATH
    "Directory written by tools/mga/gen.py")
set(PSP_RECOMP_DIR "${CMAKE_SOURCE_DIR}/external/psp-recomp" CACHE PATH
    "PSP recompiler/runtime fork")

option(MGA_RUNTIME_ONLY "Compile the runtime without generated game code" OFF)
option(MGA_ENABLE_INSTRUCTION_TRACE "Keep instruction trace hooks" OFF)
option(MGA_GENERATED_MIN_SIZE
       "Compile generated game code with -Oz (about 40% smaller)" ON)
if(MGA_GENERATED_MIN_SIZE)
  set(MGA_GENERATED_OPT_MSVC "/O1;/clang:-Oz")
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set(MGA_GENERATED_OPT_GNU "-Oz")
  else()
    set(MGA_GENERATED_OPT_GNU "-Os")
  endif()
else()
  set(MGA_GENERATED_OPT_MSVC "/O1")
  set(MGA_GENERATED_OPT_GNU "-O1")
endif()
set(MGA_HARDWARE_DEFAULT ON)
if(MGA_RUNTIME_ONLY)
  set(MGA_HARDWARE_DEFAULT OFF)
endif()
set(MGA_D3D12_DEFAULT OFF)
if(WIN32)
  set(MGA_D3D12_DEFAULT ${MGA_HARDWARE_DEFAULT})
endif()
option(MGA_ENABLE_D3D12
       "Build the SDL3/D3D12 renderer" ${MGA_D3D12_DEFAULT})
option(MGA_ENABLE_VULKAN
       "Build the SDL3/Vulkan renderer" ${MGA_HARDWARE_DEFAULT})
option(MGA_ENABLE_SANITIZERS
       "Enable ASan/UBSan on runtime code only (not generated C)" OFF)
unset(MGA_D3D12_DEFAULT)
unset(MGA_HARDWARE_DEFAULT)
option(MGA_FETCH_SDL3
       "Download the pinned SDL3 development package when it is not installed"
       ON)
option(MGA_ENABLE_IMGUI
       "Build the Dear ImGui F1 in-game settings overlay (Vulkan)"
       ON)
option(MGA_FETCH_IMGUI
       "Download pinned Dear ImGui when MGA_IMGUI_DIR is not set"
       ON)
set(MGA_IMGUI_DIR "" CACHE PATH "Optional local Dear ImGui source directory")

if(MGA_RUNTIME_ONLY AND (MGA_ENABLE_D3D12 OR MGA_ENABLE_VULKAN))
  message(FATAL_ERROR
    "MGA_RUNTIME_ONLY requires MGA_ENABLE_D3D12=OFF and "
    "MGA_ENABLE_VULKAN=OFF")
endif()
if(MGA_ENABLE_D3D12 AND NOT WIN32)
  message(FATAL_ERROR "The SDL3/D3D12 renderer requires Windows")
endif()
set(MGA_NEED_SDL3 OFF)
if(MGA_ENABLE_D3D12 OR MGA_ENABLE_VULKAN)
  set(MGA_NEED_SDL3 ON)
elseif(NOT WIN32 AND NOT MGA_RUNTIME_ONLY)
  set(MGA_NEED_SDL3 ON)
endif()
if(MGA_ENABLE_D3D12 OR MGA_ENABLE_VULKAN)
  if(NOT EXISTS "${PSP_RECOMP_DIR}/src/rt/texture_scaler.cpp" OR
     NOT EXISTS "${PSP_RECOMP_DIR}/third_party/xbrz/xbrz.cpp")
    message(FATAL_ERROR
      "Hardware rendering requires psp-recomp commit 138c2b8 or newer")
  endif()
endif()
if(MGA_NEED_SDL3)
  if(WIN32)
    find_package(SDL3 CONFIG QUIET COMPONENTS SDL3-shared)
    if(NOT SDL3_FOUND)
      if(NOT MGA_FETCH_SDL3)
        message(FATAL_ERROR
          "SDL3 was not found. Set SDL3_DIR or enable MGA_FETCH_SDL3.")
      endif()
      include(FetchContent)
      FetchContent_Declare(mga_sdl3
        URL
          "https://github.com/libsdl-org/SDL/releases/download/release-3.2.20/SDL3-devel-3.2.20-VC.zip"
        URL_HASH
          "SHA256=33968846724F8B68D58AD0B42274E00E845FB4B35C0AC88CEDBE023A755116D4"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
      FetchContent_GetProperties(mga_sdl3)
      if(NOT mga_sdl3_POPULATED)
        if(POLICY CMP0169)
          cmake_policy(PUSH)
          cmake_policy(SET CMP0169 OLD)
        endif()
        FetchContent_Populate(mga_sdl3)
        if(POLICY CMP0169)
          cmake_policy(POP)
        endif()
      endif()
      find_path(MGA_SDL3_CONFIG_DIR SDL3Config.cmake
        PATHS
          "${mga_sdl3_SOURCE_DIR}/cmake"
          "${mga_sdl3_SOURCE_DIR}/SDL3-3.2.20/cmake"
        NO_DEFAULT_PATH)
      if(NOT MGA_SDL3_CONFIG_DIR)
        message(FATAL_ERROR
          "The pinned SDL3 package did not contain SDL3Config.cmake")
      endif()
      set(SDL3_DIR "${MGA_SDL3_CONFIG_DIR}" CACHE PATH
          "Directory containing SDL3Config.cmake" FORCE)
      find_package(SDL3 CONFIG REQUIRED COMPONENTS SDL3-shared)
    endif()
  else()
    find_package(SDL3 CONFIG QUIET)
    if(NOT SDL3_FOUND)
      if(NOT MGA_FETCH_SDL3)
        message(FATAL_ERROR
          "SDL3 was not found. Install libsdl3-dev, set SDL3_DIR, or enable MGA_FETCH_SDL3.")
      endif()
      include(FetchContent)
      set(SDL_SHARED ON CACHE BOOL "" FORCE)
      set(SDL_STATIC OFF CACHE BOOL "" FORCE)
      set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
      set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
      set(SDL_TESTS OFF CACHE BOOL "" FORCE)
      set(SDL_X11_XTEST OFF CACHE BOOL "" FORCE)
      FetchContent_Declare(mga_sdl3
        URL
          "https://github.com/libsdl-org/SDL/releases/download/release-3.4.20/SDL3-3.4.20.tar.gz"
        URL_HASH
          "SHA256=f3bb06f55bed9557227a700af2ea62e49497ebdf58037732a731a5fb3ef8581f"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
      FetchContent_MakeAvailable(mga_sdl3)
    endif()
  endif()
endif()
if(NOT WIN32)
  find_package(Threads REQUIRED)
endif()
if(MGA_ENABLE_VULKAN)
  if(WIN32 AND NOT DEFINED Vulkan_ROOT AND "$ENV{VULKAN_SDK}" STREQUAL "")
    file(GLOB MGA_VULKAN_SDKS LIST_DIRECTORIES TRUE "C:/VulkanSDK/*")
    list(SORT MGA_VULKAN_SDKS COMPARE NATURAL ORDER DESCENDING)
    foreach(MGA_VULKAN_SDK IN LISTS MGA_VULKAN_SDKS)
      if(EXISTS "${MGA_VULKAN_SDK}/Include/vulkan/vulkan.h")
        set(Vulkan_ROOT "${MGA_VULKAN_SDK}")
        message(STATUS "Using Vulkan SDK ${Vulkan_ROOT}")
        break()
      endif()
    endforeach()
  endif()
  find_package(Vulkan REQUIRED)
endif()
if(NOT MGA_RUNTIME_ONLY AND CMAKE_C_COMPILER_ID STREQUAL "MSVC")
  message(FATAL_ERROR "Generated GNU C requires clang-cl, not MSVC cl")
endif()
if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
  get_filename_component(MGA_CLANG_BIN_DIR "${CMAKE_C_COMPILER}" DIRECTORY)
  set(MGA_LLVM_LIB "${MGA_CLANG_BIN_DIR}/llvm-lib.exe")
  if(NOT EXISTS "${MGA_LLVM_LIB}")
    message(FATAL_ERROR "llvm-lib.exe was not found beside clang-cl")
  endif()
  set(CMAKE_AR "${MGA_LLVM_LIB}")
  set(MGA_FP_FLAGS /fp:precise /clang:-ffp-contract=off
                   /clang:-fno-strict-aliasing)
  set(MGA_GEN_FLAGS ${MGA_FP_FLAGS})
else()
  set(MGA_FP_FLAGS -ffp-contract=off -fno-strict-aliasing)
  set(MGA_GEN_FLAGS -ffp-contract=off -fno-strict-aliasing -fwrapv)
endif()
if(MGA_ENABLE_SANITIZERS AND NOT CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
  set(MGA_SANITIZER_FLAGS -fsanitize=address,undefined -fno-omit-frame-pointer)
else()
  set(MGA_SANITIZER_FLAGS)
endif()

if(NOT MGA_RUNTIME_ONLY)
  file(GLOB MGA_GEN_SRCS CONFIGURE_DEPENDS
       "${MGA_GEN_DIR}/mga_recomp_[0-9][0-9][0-9].c")
  set(MGA_REGISTER_SRC "${MGA_GEN_DIR}/mga_recomp_register.c")
  if(NOT EXISTS "${MGA_REGISTER_SRC}" OR NOT MGA_GEN_SRCS)
    message(FATAL_ERROR
      "No generated code in ${MGA_GEN_DIR}. Run extraction and generation first.")
  endif()
  list(APPEND MGA_GEN_SRCS "${MGA_REGISTER_SRC}")
  list(LENGTH MGA_GEN_SRCS MGA_GEN_COUNT)
  message(STATUS "MGA generated translation units: ${MGA_GEN_COUNT}")

  add_library(mga_game STATIC ${MGA_GEN_SRCS})
  target_include_directories(mga_game PRIVATE
    "${PSP_RECOMP_DIR}/src/rt" "${MGA_GEN_DIR}")
  target_compile_definitions(mga_game PRIVATE
    "SR_ENABLE_INSTRUCTION_TRACE=$<BOOL:${MGA_ENABLE_INSTRUCTION_TRACE}>")
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_game PRIVATE /W3 ${MGA_GEN_FLAGS}
      "$<$<CONFIG:Release>:${MGA_GENERATED_OPT_MSVC}>")
  else()
    target_compile_options(mga_game PRIVATE -Wall -Wno-unused-label
      ${MGA_GEN_FLAGS} "$<$<CONFIG:Release>:${MGA_GENERATED_OPT_GNU}>")
  endif()

  function(mga_add_native_module target module_id prefix)
    set(module_dir
      "${CMAKE_SOURCE_DIR}/build/mga/modules/${module_id}")
    file(GLOB module_sources CONFIGURE_DEPENDS
      "${module_dir}/${prefix}_[0-9][0-9][0-9].c")
    set(module_register "${module_dir}/${prefix}_register.c")
    if(NOT EXISTS "${module_register}" OR NOT module_sources)
      message(FATAL_ERROR
        "No generated ${module_id} code in ${module_dir}. "
        "Run tools/mga/gen.py.")
    endif()
    list(APPEND module_sources "${module_register}")
    add_library(${target} STATIC ${module_sources})
    target_include_directories(${target} PRIVATE
      "${PSP_RECOMP_DIR}/src/rt" "${module_dir}")
    target_compile_definitions(${target} PRIVATE
      "SR_ENABLE_INSTRUCTION_TRACE=$<BOOL:${MGA_ENABLE_INSTRUCTION_TRACE}>")
    if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
      target_compile_options(${target} PRIVATE /W3 ${MGA_GEN_FLAGS}
        "$<$<CONFIG:Release>:${MGA_GENERATED_OPT_MSVC}>")
    else()
      target_compile_options(${target} PRIVATE -Wall -Wno-unused-label
        ${MGA_GEN_FLAGS} "$<$<CONFIG:Release>:${MGA_GENERATED_OPT_GNU}>")
    endif()
  endfunction()

  mga_add_native_module(mga_kjfs kjfs mga_kjfs)
  mga_add_native_module(mga_zlib zlib mga_zlib)
  mga_add_native_module(mga_sound sound mga_sound)
  mga_add_native_module(mga_kjnet_com kjnet_com mga_kjnet_com)
  mga_add_native_module(mga_kjnet_com_hi kjnet_com_hi mga_kjnet_com_hi)
  mga_add_native_module(mga_kjnet_lobby kjnet_lobby mga_kjnet_lobby)
  mga_add_native_module(mga_kjnet_lobby_hi kjnet_lobby_hi mga_kjnet_lobby_hi)
  mga_add_native_module(
    mga_stage_init stage_init mga_stage_init)
  mga_add_native_module(
    mga_stage_title stage_title mga_stage_title)
  mga_add_native_module(
    mga_stage_prologue stage_prologue mga_stage_prologue)
  mga_add_native_module(
    mga_stage_st00 stage_st00 mga_stage_st00)
  mga_add_native_module(
    mga_stage_st01 stage_st01 mga_stage_st01)
  mga_add_native_module(
    mga_stage_pic_story_st00 stage_pic_story_st00 mga_stage_pic_story_st00)
  mga_add_native_module(
    mga_stage_intermission stage_intermission mga_stage_intermission)
  mga_add_native_module(
    mga_stage_a01 stage_a01 mga_stage_a01)
  mga_add_native_module(
    mga_stage_a01_hi stage_a01_hi mga_stage_a01_hi)
  mga_add_native_module(
    mga_stage_a02 stage_a02 mga_stage_a02)
  mga_add_native_module(
    mga_stage_a02_hi stage_a02_hi mga_stage_a02_hi)
  mga_add_native_module(
    mga_stage_a03 stage_a03 mga_stage_a03)
  mga_add_native_module(
    mga_stage_a03_hi stage_a03_hi mga_stage_a03_hi)
  mga_add_native_module(
    mga_stage_com stage_com mga_stage_com)
  mga_add_native_module(
    mga_stage_com_hi stage_com_hi mga_stage_com_hi)
  mga_add_native_module(
    mga_stage_ending stage_ending mga_stage_ending)
  mga_add_native_module(
    mga_stage_ending_hi stage_ending_hi mga_stage_ending_hi)
  mga_add_native_module(
    mga_stage_epilogue stage_epilogue mga_stage_epilogue)
  mga_add_native_module(
    mga_stage_epilogue_hi stage_epilogue_hi mga_stage_epilogue_hi)
  mga_add_native_module(
    mga_stage_lastsave stage_lastsave mga_stage_lastsave)
  mga_add_native_module(
    mga_stage_lastsave_hi stage_lastsave_hi mga_stage_lastsave_hi)
  mga_add_native_module(
    mga_stage_lobby stage_lobby mga_stage_lobby)
  mga_add_native_module(
    mga_stage_lobby_hi stage_lobby_hi mga_stage_lobby_hi)
  mga_add_native_module(
    mga_stage_st02a stage_st02a mga_stage_st02a)
  mga_add_native_module(
    mga_stage_st02b stage_st02b mga_stage_st02b)
  mga_add_native_module(
    mga_stage_st03f1 stage_st03f1 mga_stage_st03f1)
  mga_add_native_module(
    mga_stage_st03f2 stage_st03f2 mga_stage_st03f2)
  mga_add_native_module(
    mga_stage_st04 stage_st04 mga_stage_st04)
  mga_add_native_module(
    mga_stage_st05_demo stage_st05_demo mga_stage_st05_demo)
  mga_add_native_module(
    mga_stage_st05_demo_hi stage_st05_demo_hi mga_stage_st05_demo_hi)
  mga_add_native_module(
    mga_stage_st05b stage_st05b mga_stage_st05b)
  mga_add_native_module(
    mga_stage_st05f1 stage_st05f1 mga_stage_st05f1)
  mga_add_native_module(
    mga_stage_st05f2 stage_st05f2 mga_stage_st05f2)
  mga_add_native_module(
    mga_stage_st06 stage_st06 mga_stage_st06)
  mga_add_native_module(
    mga_stage_st07f1 stage_st07f1 mga_stage_st07f1)
  mga_add_native_module(
    mga_stage_st07fb1 stage_st07fb1 mga_stage_st07fb1)
  mga_add_native_module(
    mga_stage_st08 stage_st08 mga_stage_st08)
  mga_add_native_module(
    mga_stage_st09f1 stage_st09f1 mga_stage_st09f1)
  mga_add_native_module(
    mga_stage_st09f1_demo stage_st09f1_demo mga_stage_st09f1_demo)
  mga_add_native_module(
    mga_stage_st09f1_demo_hi stage_st09f1_demo_hi mga_stage_st09f1_demo_hi)
  mga_add_native_module(
    mga_stage_st09f2 stage_st09f2 mga_stage_st09f2)
  mga_add_native_module(
    mga_stage_st09f3 stage_st09f3 mga_stage_st09f3)
  mga_add_native_module(
    mga_stage_st09f4 stage_st09f4 mga_stage_st09f4)
  mga_add_native_module(
    mga_stage_st09f5 stage_st09f5 mga_stage_st09f5)
  mga_add_native_module(
    mga_stage_st09f6 stage_st09f6 mga_stage_st09f6)
  mga_add_native_module(
    mga_stage_st09f6_demo stage_st09f6_demo mga_stage_st09f6_demo)
  mga_add_native_module(
    mga_stage_st09f6_demo_hi stage_st09f6_demo_hi mga_stage_st09f6_demo_hi)
  mga_add_native_module(
    mga_stage_st10 stage_st10 mga_stage_st10)
  mga_add_native_module(
    mga_stage_st11f1 stage_st11f1 mga_stage_st11f1)
  mga_add_native_module(
    mga_stage_st11f2 stage_st11f2 mga_stage_st11f2)
  mga_add_native_module(
    mga_stage_st11f3 stage_st11f3 mga_stage_st11f3)
  mga_add_native_module(
    mga_stage_st11f4 stage_st11f4 mga_stage_st11f4)
  mga_add_native_module(
    mga_stage_st11f5 stage_st11f5 mga_stage_st11f5)
  mga_add_native_module(
    mga_stage_st11f6 stage_st11f6 mga_stage_st11f6)
  mga_add_native_module(
    mga_stage_suspsave stage_suspsave mga_stage_suspsave)
  mga_add_native_module(
    mga_stage_suspsave_hi stage_suspsave_hi mga_stage_suspsave_hi)
endif()

set(RT "${PSP_RECOMP_DIR}/src/rt")
set(AT3 "${PSP_RECOMP_DIR}/third_party/at3_standalone")
set(MGA_AT3_SRCS
  ${AT3}/atrac.cpp
  ${AT3}/atrac3.cpp
  ${AT3}/atrac3plus.cpp
  ${AT3}/atrac3plusdec.cpp
  ${AT3}/atrac3plusdsp.cpp
  ${AT3}/get_bits.cpp
  ${AT3}/compat.cpp
  ${AT3}/fft.cpp
  ${AT3}/mem.cpp
  ${RT}/atrac_decode.cpp)
add_library(mga_at3 STATIC ${MGA_AT3_SRCS})
target_include_directories(mga_at3 PRIVATE "${AT3}" "${RT}")
target_compile_features(mga_at3 PRIVATE cxx_std_17)
target_compile_options(mga_at3 PRIVATE ${MGA_FP_FLAGS})

set(SAVEDATA_CRYPTO "${PSP_RECOMP_DIR}/third_party/ppsspp_savedata")
add_library(mga_savedata_crypto STATIC
  ${SAVEDATA_CRYPTO}/AES.c
  ${SAVEDATA_CRYPTO}/SHA1.c
  ${SAVEDATA_CRYPTO}/bn.c
  ${SAVEDATA_CRYPTO}/ec.c
  ${SAVEDATA_CRYPTO}/kirk_engine.c
  ${SAVEDATA_CRYPTO}/chnnlsv.cpp
  ${RT}/savedata_crypto.cpp)
target_include_directories(mga_savedata_crypto PRIVATE
  "${SAVEDATA_CRYPTO}" "${RT}")
target_compile_features(mga_savedata_crypto PRIVATE cxx_std_17)
if(MSVC)
  target_compile_options(mga_savedata_crypto PRIVATE /W1)
else()
  target_compile_options(mga_savedata_crypto PRIVATE
    -Wno-unused-parameter -Wno-unused-const-variable)
endif()

set(MGA_RUNTIME_SRCS
  ${RT}/recomp.c
  ${RT}/checkpoint.c
  ${RT}/dispatch_table.c
  ${RT}/fpu_mode.c
  ${RT}/fps_counter.c
  ${RT}/platform.c
  ${RT}/perf_stats.c
  ${RT}/display_state.c
  ${RT}/host_lifecycle.c
  ${RT}/interp_runtime.cpp
  ${PSP_RECOMP_DIR}/src/ref/interp.cpp
  ${RT}/module.c
  ${RT}/vfpu_interp.c
  ${RT}/vfpu_asin.c
  ${RT}/hle.c
  ${RT}/memstick_state.c
  ${RT}/net.c
  ${RT}/kmem.c
  ${RT}/intr.c
  ${RT}/gelist.c
  ${RT}/callback.c
  ${RT}/sched.c
  ${RT}/iso.c
  ${RT}/mpeg.c
  ${RT}/pgf.c
  ${RT}/settings_path.c
  ${RT}/log_file.c
  ${RT}/crash_report.c
  ${RT}/diagnostics.c
  ${RT}/graphics_config.c
  ${RT}/graphics_auto.c
  ${RT}/post_chain.c
  ${RT}/settings_overlay_state.c
  ${RT}/input_config.c
  ${RT}/input_bind.c
  ${RT}/button_icons.c
  ${RT}/input_script.c
  ${RT}/pointer_input.c
  ${RT}/speed_control.c
  ${RT}/audio_compress.c
  ${RT}/frame_skip.c
  ${RT}/kzl_twinstick.c
  ${RT}/startup_check.c
  ${RT}/audio_mixer.c
  ${RT}/sas_reverb.c
  ${RT}/savedata.c
  ${RT}/save_host.c
  ${RT}/save_picker.c
  ${RT}/save_store.c
  ${RT}/ge.c
  ${RT}/texrep.c
  ${RT}/texrep_loader.c
  ${RT}/ui_layout.c
  ${RT}/widescreen.c)
if(WIN32)
  list(APPEND MGA_RUNTIME_SRCS
    ${RT}/gui.c
    ${RT}/gpu_sdl3vk/present_layout.c
    ${RT}/graphics_settings.c
    ${RT}/input_settings.c
    ${RT}/save_dialog_win.c
    ${RT}/audio_xaudio2.cpp
    ${RT}/h264_mf.c
    ${RT}/h264_psmf.c
    ${RT}/osk_win.c)
else()
  list(APPEND MGA_RUNTIME_SRCS
    ${RT}/settings_portable.c
    ${RT}/h264_stub.c
    ${RT}/osk_posix.c)
  if(MGA_ENABLE_VULKAN)
    list(APPEND MGA_RUNTIME_SRCS ${RT}/gui_sdl.c)
  else()
    list(APPEND MGA_RUNTIME_SRCS ${RT}/gui_stub.c)
  endif()
  if(MGA_NEED_SDL3)
    list(APPEND MGA_RUNTIME_SRCS ${RT}/audio_sdl.c)
  endif()
endif()
if(MGA_ENABLE_D3D12)
  list(APPEND MGA_RUNTIME_SRCS
    ${RT}/gpu_d3d12/device.cpp
    ${RT}/gpu_d3d12/framebuffer.cpp
    ${RT}/gpu_d3d12/framebuffer_key.cpp
    ${RT}/gpu_d3d12/pipeline.cpp
    ${RT}/gpu_d3d12/pipeline_key.cpp
    ${RT}/gpu_d3d12/present.cpp
    ${RT}/gpu_d3d12/present_layout.cpp
    ${RT}/gpu_d3d12/shader_state.cpp
    ${RT}/gpu_d3d12/smaa.cpp
    ${RT}/gpu_d3d12/texture.cpp
    ${RT}/gpu_d3d12/texture_key.cpp
    ${RT}/gpu_d3d12/vertex.cpp)
endif()
if(MGA_ENABLE_VULKAN)
  list(APPEND MGA_RUNTIME_SRCS
    ${RT}/gpu_sdl3vk/sdl3vk.c
    ${RT}/gpu_sdl3vk/ge_gpu.c
    ${RT}/gpu_sdl3vk/pipeline_cache_vk.c
    ${RT}/gpu_sdl3vk/post_vk.c
    ${RT}/gpu_sdl3vk/shader_state.c
    ${RT}/gpu_sdl3vk/smaa_vk.c)
  if(NOT WIN32) # the list for Windows has it
    list(APPEND MGA_RUNTIME_SRCS ${RT}/gpu_sdl3vk/present_layout.c)
  endif()
endif()
if(MGA_ENABLE_D3D12 OR MGA_ENABLE_VULKAN)
  list(APPEND MGA_RUNTIME_SRCS
    ${RT}/texture_scaler.cpp
    ${PSP_RECOMP_DIR}/third_party/xbrz/xbrz.cpp)
endif()

set(MGA_TEXREP_INCLUDES
  "${PSP_RECOMP_DIR}/third_party/xxhash"
  "${PSP_RECOMP_DIR}/third_party/stb")
set(MGA_HAVE_LIBKTX OFF)
find_package(Ktx CONFIG QUIET)
if(Ktx_FOUND)
  set(MGA_HAVE_LIBKTX ON)
  set(MGA_LIBKTX_TARGET KTX::ktx)
else()
  find_package(PkgConfig QUIET)
  if(PkgConfig_FOUND)
    pkg_check_modules(KTX QUIET ktx)
    if(KTX_FOUND)
      set(MGA_HAVE_LIBKTX ON)
    endif()
  endif()
endif()

# What a bug report calls this build: the commits of both repositories. Asked again after each
# commit; only diagnostics.c is compiled anew.
find_package(Git QUIET)
set(MGA_BUILD_VERSION "")
if(GIT_FOUND)
  foreach(source_dir IN ITEMS "${CMAKE_CURRENT_SOURCE_DIR}" "${PSP_RECOMP_DIR}")
    execute_process(
      COMMAND ${GIT_EXECUTABLE} describe --always --dirty --exclude=*
      WORKING_DIRECTORY "${source_dir}"
      OUTPUT_VARIABLE source_version OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    execute_process(
      COMMAND ${GIT_EXECUTABLE} rev-parse --path-format=absolute --git-path logs/HEAD
      WORKING_DIRECTORY "${source_dir}"
      OUTPUT_VARIABLE source_log OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    string(APPEND MGA_BUILD_VERSION "${source_version} ")
    if(EXISTS "${source_log}")
      set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source_log}")
    endif()
  endforeach()
endif()
string(STRIP "${MGA_BUILD_VERSION}" MGA_BUILD_VERSION)
if(NOT MGA_BUILD_VERSION)
  set(MGA_BUILD_VERSION "unknown")
endif()
set_source_files_properties("${RT}/diagnostics.c" PROPERTIES
  COMPILE_DEFINITIONS "SR_BUILD_VERSION=\"${MGA_BUILD_VERSION}\"")

if(MGA_RUNTIME_ONLY)
  add_library(mga_runtime_compile STATIC ${MGA_RUNTIME_SRCS})
  add_dependencies(mga_runtime_compile mga_at3 mga_savedata_crypto)
  target_include_directories(mga_runtime_compile PRIVATE
    "${RT}" ${MGA_TEXREP_INCLUDES})
  target_compile_definitions(mga_runtime_compile PRIVATE
    _CRT_SECURE_NO_WARNINGS
    SR_GAME_TITLE="Metal Gear Acid"
    SR_SAVE_GAME_ID="ULUS10006"
    SR_SAVE_LEGACY_KEY="002"
    SR_ENABLE_KZL_TWIN_STICK=0)
  if(MGA_HAVE_LIBKTX)
    target_compile_definitions(mga_runtime_compile PRIVATE SR_HAVE_LIBKTX=1)
    if(KTX_INCLUDE_DIRS)
      target_include_directories(mga_runtime_compile PRIVATE ${KTX_INCLUDE_DIRS})
    endif()
  endif()
  if(NOT WIN32)
    target_compile_definitions(mga_runtime_compile PRIVATE
      SR_APPLICATION_DATA_NAME="mga-remaster")
  endif()
  target_compile_features(mga_runtime_compile PRIVATE cxx_std_17)
  target_compile_options(mga_runtime_compile PRIVATE
    ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
  if(MGA_ENABLE_VULKAN)
    target_compile_definitions(mga_runtime_compile PRIVATE
      SR_SDL3VK SR_SDL3VK_SMAA)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_runtime_compile PRIVATE
      /clang:-Wno-macro-redefined)
  endif()
endif()

if(NOT MGA_RUNTIME_ONLY) # the game itself; its contents are not indented
add_executable(mga_driver
  ${RT}/driver.c
  tools/mga/module_policy.c
  tools/mga/ui_widgets.c
  tools/mga/button_prompts.c
  tools/mga/mouse_control.c
  tools/mga/mouse_control_host.c
  tools/mga/turn_speed.c
  tools/mga/turn_speed_host.c
  tools/mga/pacing.c
  tools/mga/pacing_host.c
  ${MGA_RUNTIME_SRCS})
target_include_directories(mga_driver PRIVATE
  "${RT}" ${MGA_TEXREP_INCLUDES})
if(MGA_HAVE_LIBKTX)
  target_compile_definitions(mga_driver PRIVATE SR_HAVE_LIBKTX=1)
  if(MGA_LIBKTX_TARGET)
    target_link_libraries(mga_driver PRIVATE ${MGA_LIBKTX_TARGET})
  else()
    target_include_directories(mga_driver PRIVATE ${KTX_INCLUDE_DIRS})
    target_link_libraries(mga_driver PRIVATE ${KTX_LIBRARIES})
  endif()
endif()
target_compile_features(mga_driver PRIVATE cxx_std_17)
target_compile_options(mga_driver PRIVATE
  ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
if(MGA_SANITIZER_FLAGS)
  target_link_options(mga_driver PRIVATE ${MGA_SANITIZER_FLAGS})
endif()
target_compile_definitions(mga_driver PRIVATE
  _CRT_SECURE_NO_WARNINGS
  SR_GAME_TITLE="Metal Gear Acid"
  SR_SAVE_GAME_ID="ULUS10006"
  SR_SAVE_LEGACY_KEY="002"
  SR_CONFIG_BOOT_IMAGE="mga_image.bin"
  SR_CONFIG_BOOT_BASE=0x08804000u
  SR_CONFIG_BOOT_ENTRY=0x0880432cu
  SR_EXPECTED_ISO_SIZE=201392128
  SR_EXPECTED_ISO_SHA1="d29eaba896be28c2575ead246bdaa3a9712929d4"
  SR_BOOT_ARG="disc0:/PSP_GAME/SYSDIR/EBOOT.BIN"
  SR_BOOT_NEXT_UID=0x114u
  SR_MODULE_START_UID=0x113u
  SR_MODULE_START_PRIORITY=0x20u
  SR_MODULE_START_STACK_SIZE=0x40000u
  SR_MODULE_START_ATTR=0u
  SR_MODULE_POLICY_INIT=sr_mga_register_module_policy
  SR_INITIAL_GE_LIST_ID=0
  SR_ENABLE_KZL_TWIN_STICK=0)
if(NOT WIN32)
  target_compile_definitions(mga_driver PRIVATE
    SR_APPLICATION_DATA_NAME="mga-remaster")
endif()
if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
  target_compile_options(mga_driver PRIVATE /clang:-Wno-macro-redefined)
endif()
target_link_libraries(mga_driver PRIVATE
  mga_game mga_kjfs mga_zlib mga_sound
  mga_kjnet_com mga_kjnet_com_hi mga_kjnet_lobby mga_kjnet_lobby_hi
  mga_stage_init mga_stage_title
  mga_stage_prologue mga_stage_st00 mga_stage_st01
  mga_stage_pic_story_st00 mga_stage_intermission
  mga_stage_a01 mga_stage_a02 mga_stage_a03
  mga_stage_com mga_stage_ending mga_stage_epilogue
  mga_stage_lastsave mga_stage_lobby mga_stage_st02a
  mga_stage_st02b mga_stage_st03f1 mga_stage_st03f2
  mga_stage_st04 mga_stage_st05_demo mga_stage_st05b
  mga_stage_st05f1 mga_stage_st05f2 mga_stage_st06
  mga_stage_st07f1 mga_stage_st07fb1 mga_stage_st08
  mga_stage_st09f1 mga_stage_st09f1_demo mga_stage_st09f2
  mga_stage_st09f3 mga_stage_st09f4 mga_stage_st09f5
  mga_stage_st09f6 mga_stage_st09f6_demo mga_stage_st10
  mga_stage_st11f1 mga_stage_st11f2 mga_stage_st11f3
  mga_stage_st11f4 mga_stage_st11f5 mga_stage_st11f6
  mga_stage_suspsave
  mga_stage_a01_hi
  mga_stage_a02_hi
  mga_stage_a03_hi
  mga_stage_com_hi
  mga_stage_lobby_hi
  mga_stage_ending_hi
  mga_stage_epilogue_hi
  mga_stage_lastsave_hi
  mga_stage_suspsave_hi
  mga_stage_st05_demo_hi
  mga_stage_st09f1_demo_hi
  mga_stage_st09f6_demo_hi
  mga_at3 mga_savedata_crypto)
if(WIN32)
  target_link_libraries(mga_driver PRIVATE
    mfplat mfuuid gdi32 user32 dinput8 dxguid ole32 winmm xaudio2 bcrypt)
else()
  target_link_libraries(mga_driver PRIVATE
    Threads::Threads m ${CMAKE_DL_LIBS})
  set_target_properties(mga_driver PROPERTIES
    BUILD_RPATH "\$ORIGIN"
    INSTALL_RPATH "\$ORIGIN")
endif()
if(MGA_ENABLE_D3D12)
  target_compile_definitions(mga_driver PRIVATE SR_D3D12)
  target_link_libraries(mga_driver PRIVATE SDL3::SDL3 d3d12 dxgi)
endif()
if(MGA_ENABLE_VULKAN)
  target_compile_definitions(mga_driver PRIVATE SR_SDL3VK SR_SDL3VK_SMAA)
  target_link_libraries(mga_driver PRIVATE SDL3::SDL3 Vulkan::Vulkan)
  if(MGA_ENABLE_IMGUI AND NOT MGA_RUNTIME_ONLY)
    set(MGA_IMGUI_SRC "")
    if(MGA_IMGUI_DIR AND EXISTS "${MGA_IMGUI_DIR}/imgui.cpp")
      set(MGA_IMGUI_SRC "${MGA_IMGUI_DIR}")
    elseif(MGA_FETCH_IMGUI)
      include(FetchContent)
      FetchContent_Declare(mga_imgui
        URL
          "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.9b.tar.gz"
        URL_HASH
          "SHA256=8e1bbc76c71d74fef2fb85db7e7ca8eba13d6a86623c54992b60162db554ffdb"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
      FetchContent_MakeAvailable(mga_imgui)
      set(MGA_IMGUI_SRC "${mga_imgui_SOURCE_DIR}")
    endif()
    if(MGA_IMGUI_SRC AND EXISTS "${MGA_IMGUI_SRC}/imgui.cpp")
      add_library(mga_imgui STATIC
        "${MGA_IMGUI_SRC}/imgui.cpp"
        "${MGA_IMGUI_SRC}/imgui_draw.cpp"
        "${MGA_IMGUI_SRC}/imgui_tables.cpp"
        "${MGA_IMGUI_SRC}/imgui_widgets.cpp"
        "${MGA_IMGUI_SRC}/backends/imgui_impl_sdl3.cpp"
        "${MGA_IMGUI_SRC}/backends/imgui_impl_vulkan.cpp")
      target_include_directories(mga_imgui PUBLIC
        "${MGA_IMGUI_SRC}"
        "${MGA_IMGUI_SRC}/backends")
      target_compile_features(mga_imgui PUBLIC cxx_std_17)
      target_link_libraries(mga_imgui PUBLIC SDL3::SDL3 Vulkan::Vulkan)
      if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
        target_compile_options(mga_imgui PRIVATE /W0 ${MGA_FP_FLAGS})
      else()
        target_compile_options(mga_imgui PRIVATE -w ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
      endif()
      target_sources(mga_driver PRIVATE ${RT}/gpu_sdl3vk/imgui_vk.cpp)
      target_compile_definitions(mga_driver PRIVATE SR_SDL3VK_IMGUI=1)
      target_link_libraries(mga_driver PRIVATE mga_imgui)
      message(STATUS "MGA Dear ImGui overlay enabled (${MGA_IMGUI_SRC})")
    else()
      message(WARNING
        "MGA_ENABLE_IMGUI is ON but Dear ImGui sources were not found; "
        "building without F1 overlay")
    endif()
  endif()
elseif(MGA_NEED_SDL3)
  target_link_libraries(mga_driver PRIVATE SDL3::SDL3)
endif()
if(MGA_NEED_SDL3 AND TARGET SDL3::SDL3-shared)
  add_custom_command(TARGET mga_driver POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:SDL3::SDL3-shared>
            $<TARGET_FILE_DIR:mga_driver>)
endif()
set_target_properties(mga_driver PROPERTIES OUTPUT_NAME mga)
add_custom_command(TARGET mga_driver POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${MGA_GEN_DIR}/mga_image.bin"
          "$<TARGET_FILE_DIR:mga_driver>/mga_image.bin"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${PSP_RECOMP_DIR}/assets"
          "$<TARGET_FILE_DIR:mga_driver>/assets"
  COMMAND ${CMAKE_COMMAND} -E copy_directory
          "${PSP_RECOMP_DIR}/font"
          "$<TARGET_FILE_DIR:mga_driver>/font"
  COMMAND ${CMAKE_COMMAND} -E make_directory
          "$<TARGET_FILE_DIR:mga_driver>/config"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/config/widescreen_patches.toml"
          "$<TARGET_FILE_DIR:mga_driver>/config/widescreen_patches.toml"
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
          "${CMAKE_CURRENT_SOURCE_DIR}/config/ui_layout.toml"
          "$<TARGET_FILE_DIR:mga_driver>/config/ui_layout.toml")
endif() # NOT MGA_RUNTIME_ONLY

if(MGA_ENABLE_VULKAN AND NOT MGA_RUNTIME_ONLY)
  # The Vulkan SDK for Windows does not have to be on PATH.
  find_program(MGA_GLSLANG_VALIDATOR glslangValidator
    HINTS "${Vulkan_ROOT}/Bin" "$ENV{VULKAN_SDK}/Bin")
  if(MGA_GLSLANG_VALIDATOR)
    file(GLOB MGA_POST_GLSL_FILES CONFIGURE_DEPENDS
      "${CMAKE_CURRENT_SOURCE_DIR}/shaders/post/*.glsl")
    set(MGA_POST_SPV_FILES "")
    foreach(glsl_file IN LISTS MGA_POST_GLSL_FILES)
      get_filename_component(glsl_stem "${glsl_file}" NAME_WE)
      set(spv_file "${CMAKE_CURRENT_BINARY_DIR}/shaders/post/${glsl_stem}.spv")
      add_custom_command(
        OUTPUT "${spv_file}"
        COMMAND ${CMAKE_COMMAND} -E make_directory
                "${CMAKE_CURRENT_BINARY_DIR}/shaders/post"
        COMMAND "${MGA_GLSLANG_VALIDATOR}" -V --target-env vulkan1.0
                -S frag -o "${spv_file}" "${glsl_file}"
        DEPENDS "${glsl_file}"
        COMMENT "Compiling post shader ${glsl_stem}.glsl")
      list(APPEND MGA_POST_SPV_FILES "${spv_file}")
    endforeach()
    if(MGA_POST_SPV_FILES)
      add_custom_target(mga_post_shaders DEPENDS ${MGA_POST_SPV_FILES})
      add_dependencies(mga_driver mga_post_shaders)
    endif()
  endif()
endif()

include(CTest)
if(BUILD_TESTING)
  add_executable(mga_module_loader_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/module_loader_test.c
    ${SAVEDATA_CRYPTO}/SHA1.c)
  target_include_directories(mga_module_loader_tests PRIVATE "${RT}")
  target_compile_definitions(mga_module_loader_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_module_loader_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_module_loader_tests PRIVATE
      /W3 /clang:-Wno-macro-redefined)
  else()
    target_compile_options(mga_module_loader_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_module_loader COMMAND mga_module_loader_tests)

  add_executable(mga_dispatch_table_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/dispatch_table_test.c
    ${RT}/dispatch_table.c)
  target_include_directories(mga_dispatch_table_tests PRIVATE "${RT}")
  target_compile_definitions(mga_dispatch_table_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_dispatch_table_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_dispatch_table_tests PRIVATE /W3)
  else()
    target_compile_options(mga_dispatch_table_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_dispatch_table COMMAND mga_dispatch_table_tests)

  add_executable(mga_fps_counter_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/fps_counter_test.c
    ${RT}/fps_counter.c)
  target_include_directories(mga_fps_counter_tests PRIVATE "${RT}")
  target_compile_options(mga_fps_counter_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_fps_counter_tests PRIVATE /W3)
  else()
    target_compile_options(mga_fps_counter_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_fps_counter COMMAND mga_fps_counter_tests)

  add_executable(mga_memstick_state_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/memstick_state_test.c
    ${RT}/memstick_state.c)
  target_include_directories(mga_memstick_state_tests PRIVATE "${RT}")
  target_compile_definitions(mga_memstick_state_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_memstick_state_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_memstick_state_tests PRIVATE /W3)
  else()
    target_compile_options(mga_memstick_state_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_memstick_state COMMAND mga_memstick_state_tests)

  add_executable(mga_input_config_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/input_config_test.c
    ${RT}/input_config.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_input_config_tests PRIVATE "${RT}")
  target_compile_definitions(mga_input_config_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS
    SR_ENABLE_KZL_TWIN_STICK=1)
  target_compile_options(mga_input_config_tests PRIVATE ${MGA_FP_FLAGS})
  if(NOT WIN32)
    target_link_libraries(mga_input_config_tests PRIVATE m)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_input_config_tests PRIVATE /W3)
  else()
    target_compile_options(mga_input_config_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_input_config COMMAND mga_input_config_tests)

  add_executable(mga_input_bind_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/input_bind_test.c
    ${RT}/input_bind.c
    ${RT}/input_config.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  add_executable(mga_diagnostics_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/diagnostics_test.c
    ${RT}/diagnostics.c
    ${RT}/log_file.c
    ${RT}/save_host.c
    ${RT}/save_store.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_diagnostics_tests PRIVATE
    "${PSP_RECOMP_DIR}/third_party/stb")
  add_executable(mga_button_icons_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/button_icons_test.c
    ${RT}/button_icons.c
    ${RT}/input_bind.c
    ${RT}/input_config.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_button_icons_tests PRIVATE
    "${PSP_RECOMP_DIR}/third_party/xxhash")
  foreach(test_name IN ITEMS input_bind diagnostics button_icons)
    set(test_target mga_${test_name}_tests)
    target_include_directories(${test_target} PRIVATE "${RT}")
    target_compile_definitions(${test_target} PRIVATE _CRT_SECURE_NO_WARNINGS)
    target_compile_options(${test_target} PRIVATE ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
    if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
      target_compile_options(${test_target} PRIVATE /W3)
    else()
      target_compile_options(${test_target} PRIVATE -Wall -Wextra)
    endif()
    if(NOT WIN32)
      find_package(Threads REQUIRED)
      target_link_libraries(${test_target} PRIVATE m Threads::Threads)
    endif()
    if(MGA_SANITIZER_FLAGS)
      target_link_options(${test_target} PRIVATE ${MGA_SANITIZER_FLAGS})
    endif()
    add_test(NAME mga_${test_name} COMMAND ${test_target})
  endforeach()

  add_executable(mga_graphics_config_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/graphics_config_test.c
    ${RT}/graphics_config.c
    ${RT}/graphics_auto.c
    ${RT}/post_chain.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_graphics_config_tests PRIVATE "${RT}")
  target_compile_definitions(mga_graphics_config_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_graphics_config_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_graphics_config_tests PRIVATE /W3)
  else()
    target_compile_options(mga_graphics_config_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_graphics_config COMMAND mga_graphics_config_tests)

  add_executable(mga_post_chain_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/post_chain_test.c
    ${RT}/post_chain.c)
  target_include_directories(mga_post_chain_tests PRIVATE "${RT}")
  target_compile_definitions(mga_post_chain_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_post_chain_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_post_chain_tests PRIVATE /W3)
  else()
    target_compile_options(mga_post_chain_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_post_chain COMMAND mga_post_chain_tests)

  add_executable(mga_save_store_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/save_store_test.c
    ${RT}/save_host.c
    ${RT}/save_picker.c
    ${RT}/save_store.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_save_store_tests PRIVATE "${RT}")
  target_compile_definitions(mga_save_store_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS SR_SAVE_GAME_ID="TEST00001")
  target_compile_options(mga_save_store_tests PRIVATE
    ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_save_store_tests PRIVATE /W3)
  else()
    target_compile_options(mga_save_store_tests PRIVATE -Wall -Wextra)
  endif()
  if(MGA_SANITIZER_FLAGS)
    target_link_options(mga_save_store_tests PRIVATE ${MGA_SANITIZER_FLAGS})
  endif()
  add_test(NAME mga_save_store COMMAND mga_save_store_tests)

  add_executable(mga_settings_overlay_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/settings_overlay_test.c
    ${RT}/settings_overlay_state.c
    ${RT}/graphics_config.c
    ${RT}/graphics_auto.c
    ${RT}/post_chain.c
    ${RT}/gpu_sdl3vk/present_layout.c
    ${RT}/settings_path.c
    ${RT}/platform.c)
  target_include_directories(mga_settings_overlay_tests PRIVATE
    "${RT}" "${RT}/gpu_sdl3vk")
  target_compile_definitions(mga_settings_overlay_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_settings_overlay_tests PRIVATE ${MGA_FP_FLAGS})
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_settings_overlay_tests PRIVATE /W3)
  else()
    target_compile_options(mga_settings_overlay_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_settings_overlay COMMAND mga_settings_overlay_tests)

  add_executable(mga_widescreen_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/widescreen_test.c
    ${RT}/widescreen.c
    ${RT}/platform.c)
  target_include_directories(mga_widescreen_tests PRIVATE "${RT}")
  target_compile_definitions(mga_widescreen_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_widescreen_tests PRIVATE ${MGA_FP_FLAGS})
  if(NOT WIN32)
    target_link_libraries(mga_widescreen_tests PRIVATE m)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_widescreen_tests PRIVATE /W3)
  else()
    target_compile_options(mga_widescreen_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_widescreen COMMAND mga_widescreen_tests)

  add_executable(mga_ui_layout_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/ui_layout_test.c
    ${RT}/ui_layout.c
    ${RT}/widescreen.c
    ${RT}/platform.c)
  target_include_directories(mga_ui_layout_tests PRIVATE "${RT}")
  target_compile_definitions(mga_ui_layout_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_ui_layout_tests PRIVATE ${MGA_FP_FLAGS})
  if(NOT WIN32)
    target_link_libraries(mga_ui_layout_tests PRIVATE m)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_ui_layout_tests PRIVATE /W3)
  else()
    target_compile_options(mga_ui_layout_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_ui_layout COMMAND mga_ui_layout_tests)

  add_executable(mga_mouse_control_tests EXCLUDE_FROM_ALL
    tools/tests/mga_mouse_control_test.c
    tools/mga/mouse_control.c
    ${RT}/pointer_input.c)
  target_include_directories(mga_mouse_control_tests PRIVATE "${RT}" tools/mga)
  target_compile_definitions(mga_mouse_control_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_mouse_control_tests PRIVATE
    ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
  if(MGA_SANITIZER_FLAGS)
    target_link_options(mga_mouse_control_tests PRIVATE ${MGA_SANITIZER_FLAGS})
  endif()
  if(NOT WIN32)
    target_link_libraries(mga_mouse_control_tests PRIVATE m)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_mouse_control_tests PRIVATE /W3)
  else()
    target_compile_options(mga_mouse_control_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_mouse_control COMMAND mga_mouse_control_tests)

  add_executable(mga_turn_speed_tests EXCLUDE_FROM_ALL
    tools/tests/mga_turn_speed_test.c
    tools/mga/turn_speed.c
    ${RT}/speed_control.c
    ${RT}/audio_compress.c
    ${RT}/frame_skip.c)
  target_include_directories(mga_turn_speed_tests PRIVATE "${RT}" tools/mga)
  target_compile_definitions(mga_turn_speed_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_turn_speed_tests PRIVATE
    ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
  if(MGA_SANITIZER_FLAGS)
    target_link_options(mga_turn_speed_tests PRIVATE ${MGA_SANITIZER_FLAGS})
  endif()
  if(NOT WIN32)
    target_link_libraries(mga_turn_speed_tests PRIVATE m)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_turn_speed_tests PRIVATE /W3)
  else()
    target_compile_options(mga_turn_speed_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_turn_speed COMMAND mga_turn_speed_tests)

  add_executable(mga_pacing_tests EXCLUDE_FROM_ALL
    tools/tests/mga_pacing_test.c
    tools/mga/pacing.c)
  target_include_directories(mga_pacing_tests PRIVATE tools/mga)
  target_compile_options(mga_pacing_tests PRIVATE
    ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
  if(MGA_SANITIZER_FLAGS)
    target_link_options(mga_pacing_tests PRIVATE ${MGA_SANITIZER_FLAGS})
  endif()
  if(NOT WIN32)
    target_link_libraries(mga_pacing_tests PRIVATE m)
  endif()
  add_test(NAME mga_pacing COMMAND mga_pacing_tests)

  if(MGA_ENABLE_D3D12 OR MGA_ENABLE_VULKAN)
    add_executable(mga_texture_scaler_tests EXCLUDE_FROM_ALL
      ${PSP_RECOMP_DIR}/tools/tests/texture_scaler_test.cpp
      ${RT}/texture_scaler.cpp
      ${PSP_RECOMP_DIR}/third_party/xbrz/xbrz.cpp)
    target_include_directories(mga_texture_scaler_tests PRIVATE "${RT}")
    target_compile_features(mga_texture_scaler_tests PRIVATE cxx_std_17)
    target_compile_options(mga_texture_scaler_tests PRIVATE ${MGA_FP_FLAGS})
    add_test(NAME mga_texture_scaler COMMAND mga_texture_scaler_tests)

    # Shader state choice, presentation layout and the regions copied for draws that read the target.
    add_executable(mga_vulkan_state_tests EXCLUDE_FROM_ALL
      ${PSP_RECOMP_DIR}/tools/tests/vulkan_shader_state_test.c
      ${RT}/gpu_sdl3vk/present_layout.c
      ${RT}/gpu_sdl3vk/shader_state.c)
    target_include_directories(mga_vulkan_state_tests PRIVATE "${RT}")
    target_compile_options(mga_vulkan_state_tests PRIVATE
      ${MGA_FP_FLAGS} ${MGA_SANITIZER_FLAGS})
    if(MGA_SANITIZER_FLAGS)
      target_link_options(mga_vulkan_state_tests PRIVATE ${MGA_SANITIZER_FLAGS})
    endif()
    if(NOT WIN32)
      target_link_libraries(mga_vulkan_state_tests PRIVATE m)
    endif()
    add_test(NAME mga_vulkan_state COMMAND mga_vulkan_state_tests)
  endif()

  add_executable(mga_interp_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/interp_fallback_test.cpp
    ${RT}/recomp.c
    ${RT}/checkpoint.c
    ${RT}/ui_layout.c
    ${RT}/speed_control.c
    ${RT}/frame_skip.c
    ${RT}/widescreen.c
    ${SAVEDATA_CRYPTO}/SHA1.c
    ${RT}/dispatch_table.c
    ${RT}/fpu_mode.c
    ${RT}/interp_runtime.cpp
    ${PSP_RECOMP_DIR}/src/ref/interp.cpp
    ${RT}/vfpu_interp.c
    ${RT}/vfpu_asin.c
    ${RT}/log_file.c
    ${RT}/settings_path.c
    ${RT}/platform.c
    ${RT}/perf_stats.c)
  target_include_directories(mga_interp_tests PRIVATE
    "${RT}" "${PSP_RECOMP_DIR}/src/ref")
  target_compile_definitions(mga_interp_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_features(mga_interp_tests PRIVATE cxx_std_17)
  target_compile_options(mga_interp_tests PRIVATE ${MGA_FP_FLAGS})
  if(NOT WIN32)
    target_link_libraries(mga_interp_tests PRIVATE m Threads::Threads)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_interp_tests PRIVATE
      /W3 /clang:-Wno-macro-redefined)
  else()
    target_compile_options(mga_interp_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_interpreter_fallback COMMAND mga_interp_tests)

  add_executable(mga_texrep_tests EXCLUDE_FROM_ALL
    ${PSP_RECOMP_DIR}/tools/tests/texrep_test.c
    ${RT}/texrep.c
    ${RT}/texrep_loader.c
    ${RT}/platform.c)
  target_include_directories(mga_texrep_tests PRIVATE
    "${RT}" ${MGA_TEXREP_INCLUDES})
  target_compile_definitions(mga_texrep_tests PRIVATE
    _CRT_SECURE_NO_WARNINGS)
  target_compile_options(mga_texrep_tests PRIVATE ${MGA_FP_FLAGS})
  if(MGA_HAVE_LIBKTX)
    target_compile_definitions(mga_texrep_tests PRIVATE SR_HAVE_LIBKTX=1)
    if(MGA_LIBKTX_TARGET)
      target_link_libraries(mga_texrep_tests PRIVATE ${MGA_LIBKTX_TARGET})
    else()
      target_include_directories(mga_texrep_tests PRIVATE ${KTX_INCLUDE_DIRS})
      target_link_libraries(mga_texrep_tests PRIVATE ${KTX_LIBRARIES})
    endif()
  endif()
  if(NOT WIN32)
    target_link_libraries(mga_texrep_tests PRIVATE m Threads::Threads)
  endif()
  if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
    target_compile_options(mga_texrep_tests PRIVATE /W3)
  else()
    target_compile_options(mga_texrep_tests PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME mga_texrep COMMAND mga_texrep_tests)

  if(NOT WIN32)
    add_executable(mga_fiber_tests EXCLUDE_FROM_ALL
      ${PSP_RECOMP_DIR}/tools/tests/fiber_test.c
      ${RT}/platform.c)
    target_include_directories(mga_fiber_tests PRIVATE "${RT}")
    target_compile_options(mga_fiber_tests PRIVATE ${MGA_FP_FLAGS} -Wall -Wextra)
    add_test(NAME mga_fiber COMMAND mga_fiber_tests)
  endif()

  if(MGA_ENABLE_D3D12)
    add_executable(mga_d3d12_vertex_tests EXCLUDE_FROM_ALL
      ${PSP_RECOMP_DIR}/tools/tests/d3d12_vertex_test.cpp
      ${RT}/gpu_d3d12/vertex.cpp
      ${RT}/gpu_d3d12/framebuffer_key.cpp
      ${RT}/gpu_d3d12/pipeline_key.cpp
      ${RT}/gpu_d3d12/shader_state.cpp
      ${RT}/gpu_d3d12/present_layout.cpp
      ${RT}/gpu_d3d12/texture_key.cpp)
    target_include_directories(mga_d3d12_vertex_tests PRIVATE "${RT}")
    target_compile_definitions(mga_d3d12_vertex_tests PRIVATE
      _CRT_SECURE_NO_WARNINGS)
    target_compile_features(mga_d3d12_vertex_tests PRIVATE cxx_std_17)
    target_compile_options(mga_d3d12_vertex_tests PRIVATE ${MGA_FP_FLAGS})
    if(CMAKE_C_SIMULATE_ID STREQUAL "MSVC")
      target_compile_options(mga_d3d12_vertex_tests PRIVATE /W3)
    else()
      target_compile_options(mga_d3d12_vertex_tests PRIVATE -Wall -Wextra)
    endif()
    add_test(NAME mga_d3d12_vertex COMMAND mga_d3d12_vertex_tests)
  endif()
endif()
