# The native Linux build of the modern game: the same src/ and engine as the Windows x64 build, with
#   linux/winshim   the Win32 calls the game and the engine make, on SDL3 and POSIX
#   linux/d3dx      D3DX 9 (Wine's implementation, built natively; HLSL through vkd3d-shader)
#   linux/miles     the Miles calls the game makes, on an SDL3 audio stream
#   linux/bink      the Bink calls the game makes, on FFmpeg's Bink decoder
# Direct3D 9 is DXVK built natively (libdxvk_d3d9.so). Built inside linux/docker's image: see linux/build.sh.
cmake_minimum_required(VERSION 3.25)
project(pirates64 C CXX)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(DEPS /opt/deps CACHE PATH "where SDL3, DXVK, vkd3d and FFmpeg are installed")
set(WINE_INCLUDE /usr/include/wine/wine/windows CACHE PATH "Wine's Windows SDK headers")

include(${CMAKE_CURRENT_SOURCE_DIR}/sources.cmake)
list(TRANSFORM GAMEBRYO_INCLUDE_DIRS PREPEND ${ROOT}/)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_EXTENSIONS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

# Source paths in the binary (__FILE__, debug information) relative to the repository, not the machine it was built on.
add_compile_options(-ffile-prefix-map=${ROOT}/=)

option(PIRATES_ASAN "Build with AddressSanitizer" OFF)
if(PIRATES_ASAN)
  add_compile_options(-fsanitize=address -fsanitize-recover=address -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address)
endif()

# What every translation unit of the game and the engine gets: Windows' types and keywords.
add_library(win_compat INTERFACE)
target_include_directories(win_compat INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/compat/include
  ${ROOT}/build/casefix)
target_include_directories(win_compat SYSTEM INTERFACE
  ${WINE_INCLUDE}
  ${DEPS}/include)
target_compile_definitions(win_compat INTERFACE
  WIN32 _WINDOWS _DX9 NDEBUG PIRATES_LINUX
  WINE_UNICODE_NATIVE "__vectorcall=")
target_compile_options(win_compat INTERFACE
  -include ${CMAKE_CURRENT_SOURCE_DIR}/compat/pirates_linux.h
  -fdeclspec -fshort-wchar -fno-strict-aliasing -fwrapv
  -mavx2 -mfma -ffast-math -fno-finite-math-only)

function(engine_library name)
  string(TOUPPER ${name} upper)
  set(sources ${${upper}_SOURCES})
  list(TRANSFORM sources PREPEND ${ROOT}/)
  add_library(${name} STATIC ${sources})
  target_include_directories(${name} PRIVATE ${GAMEBRYO_INCLUDE_DIRS})
  target_compile_definitions(${name} PRIVATE ${${upper}_DEFINES} _LIB)
  target_compile_options(${name} PRIVATE -fno-rtti -fno-exceptions -fdelayed-template-parsing -std=gnu++17 -Wno-everything)
  target_link_libraries(${name} PRIVATE win_compat)
endfunction()

set(ENGINE_LIBS NiSystem NiMain NiAnimation NiCollision NiParticle NiOldParticle NiDX9Renderer
    NSBShaderLib NiBinaryShaderLib NiD3DXEffectShaderLib)
foreach(lib ${ENGINE_LIBS})
  engine_library(${lib})
endforeach()

add_subdirectory(winshim)
# -DPIRATES_WITHOUT=miles;bink leaves libraries out (empty stand-ins), to compile the rest while one is in pieces.
foreach(part d3dx miles bink)
  if(part IN_LIST PIRATES_WITHOUT)
    add_library(${part} INTERFACE)
  else()
    add_subdirectory(${part})
  endif()
endforeach()

# build_version.h, as tools/modern/stamp_version.ps1 writes it for the Windows build.
execute_process(COMMAND git -C ${ROOT} rev-parse --short HEAD OUTPUT_VARIABLE BUILD_COMMIT
                OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(NOT BUILD_COMMIT)
  set(BUILD_COMMIT nogit)
endif()
string(TIMESTAMP BUILD_DATE "%Y%m%d")
file(CONFIGURE OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/generated/build_version.h CONTENT
"#ifndef PIRATES_BUILD_VERSION_H
#define PIRATES_BUILD_VERSION_H
#define PIRATES_BUILD_DATE \"${BUILD_DATE}\"
#define PIRATES_BUILD_COMMIT \"${BUILD_COMMIT}\"
#define PIRATES_BUILD_ID \"${BUILD_DATE}-${BUILD_COMMIT}-linux\"
#define PIRATES_EXE_NAME \"pirates64\"
#define PIRATES_PRODUCT_NAME \"Sid Meier's Pirates! (64-bit rebuild, Linux)\"
#define PIRATES_VERSION_NUMBERS 1,0,2,0
#define PIRATES_VERSION_TEXT \"1, 0, 2, 0, (${BUILD_DATE}-${BUILD_COMMIT}-linux)\"
#endif
")

list(TRANSFORM GAME_SOURCES PREPEND ${ROOT}/)
# The window, events and input on SDL: Linux only, so not in the Visual Studio project the list comes from.
add_executable(pirates64 ${GAME_SOURCES} ${ROOT}/src/platform/SdlHost.cpp)
target_include_directories(pirates64 PRIVATE ${ROOT}/src ${CMAKE_CURRENT_BINARY_DIR}/generated
  ${GAMEBRYO_INCLUDE_DIRS} ${CMAKE_CURRENT_SOURCE_DIR}/miles/include ${CMAKE_CURRENT_SOURCE_DIR}/bink/include)
target_compile_definitions(pirates64 PRIVATE PIRATES_BUGFIX PIRATES_MODERN)
target_compile_options(pirates64 PRIVATE -fno-rtti -fexceptions -Wno-everything -Werror=non-pod-varargs)
target_link_libraries(pirates64 PRIVATE win_compat
  -Wl,--start-group ${ENGINE_LIBS} winshim d3dx miles bink -Wl,--end-group
  -L${DEPS}/lib -lSDL3 -ldxvk_d3d9 -lpthread -ldl -lm
  -static-libstdc++ -static-libgcc)
set_target_properties(pirates64 PROPERTIES BUILD_RPATH "\$ORIGIN/lib" INSTALL_RPATH "\$ORIGIN/lib")
