# D3DX 9 for the native build: Wine's d3dx9 (effects, shaders, textures, math) and its shader
# assembler, compiled as an ordinary static library. HLSL goes through libvkd3d-shader.
#   wine/   vendored Wine sources (see wine/README), changed as little as practical ("PIRATES:" comments)
#   port/   what replaces Win32 and the missing pieces: file access, BMP decoding, d3dcompiler's entry
#           points on vkd3d-shader, the effect (.fx) compiler
#   test/   d3dx_test
# Link line for a program using it:  libd3dx.a -lpthread -lm  (libvkd3d-shader is inside libd3dx.a),
# plus PiratesFopen() from winshim (linux/compat/pirates_crt.h) and the IDirect3D* objects passed in.
find_package(FLEX REQUIRED)
find_package(BISON REQUIRED)

set(D3DX_WINE ${CMAKE_CURRENT_SOURCE_DIR}/wine)
set(D3DX_GEN ${CMAKE_CURRENT_BINARY_DIR}/generated)
file(MAKE_DIRECTORY ${D3DX_GEN})

# The asmshader_ prefix comes from the .y and .l files themselves.
bison_target(d3dx_asmshader_parser ${D3DX_WINE}/d3dcompiler_43/asmshader.y ${D3DX_GEN}/asmshader.tab.c
  DEFINES_FILE ${D3DX_GEN}/asmshader.tab.h)
flex_target(d3dx_asmshader_lexer ${D3DX_WINE}/d3dcompiler_43/asmshader.l ${D3DX_GEN}/asmshader.yy.c)
add_flex_bison_dependency(d3dx_asmshader_lexer d3dx_asmshader_parser)

set(D3DX_SOURCES
  ${D3DX_WINE}/d3dx9_36/core.c
  ${D3DX_WINE}/d3dx9_36/d3dx_helpers.c
  ${D3DX_WINE}/d3dx9_36/effect.c
  ${D3DX_WINE}/d3dx9_36/math.c
  ${D3DX_WINE}/d3dx9_36/preshader.c
  ${D3DX_WINE}/d3dx9_36/shader.c
  ${D3DX_WINE}/d3dx9_36/surface.c
  ${D3DX_WINE}/d3dx9_36/texture.c
  ${D3DX_WINE}/d3dx9_36/util.c
  ${D3DX_WINE}/d3dx9_36/volume.c
  ${D3DX_WINE}/d3dcompiler_43/asmparser.c
  ${D3DX_WINE}/d3dcompiler_43/bytecodewriter.c
  ${D3DX_WINE}/d3dcompiler_43/compiler.c
  ${D3DX_WINE}/d3dcompiler_43/utils.c
  ${BISON_d3dx_asmshader_parser_OUTPUTS}
  ${FLEX_d3dx_asmshader_lexer_OUTPUTS}
  port/d3dx_port.c
  port/d3dcompiler.c
  port/fx_compiler.c
  port/image_bmp.c
  port/guids.c)

# libvkd3d-shader goes into libd3dx.a itself, as one object. The archive in the build image holds GCC
# LTO objects, which the game's linker (clang driving ld without GCC's plugin) cannot read, so GCC
# links it into a single native relocatable object first ("gcc -r"; also fine if the archive were not
# LTO). Everything but the vkd3d_shader_* API is then made local: the rest are generic names
# (list, string buffer and byte code helpers) that should not meet other libraries' symbols.
set(D3DX_VKD3D_OBJECT ${D3DX_GEN}/vkd3d_shader.o)
add_custom_command(OUTPUT ${D3DX_VKD3D_OBJECT}
  COMMAND gcc -r -nostdlib -O2 -fPIC -flinker-output=nolto-rel
          -Wl,--whole-archive ${DEPS}/lib/libvkd3d-shader.a -Wl,--no-whole-archive -o ${D3DX_VKD3D_OBJECT}.tmp.o
  COMMAND objcopy --wildcard --keep-global-symbol=vkd3d_shader_* ${D3DX_VKD3D_OBJECT}.tmp.o ${D3DX_VKD3D_OBJECT}
  COMMAND ${CMAKE_COMMAND} -E rm -f ${D3DX_VKD3D_OBJECT}.tmp.o
  DEPENDS ${DEPS}/lib/libvkd3d-shader.a
  COMMENT "Linking libvkd3d-shader into one object"
  VERBATIM)
set_source_files_properties(${D3DX_VKD3D_OBJECT} PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)

add_library(d3dx STATIC ${D3DX_SOURCES} ${D3DX_VKD3D_OBJECT})
# win_compat turns -ffast-math on for the game. Wine's code (NaN handling in the preshader interpreter,
# float conversions in the pixel format code) is written for IEEE semantics. A per-source option is
# used because it lands after the usage requirements on the command line; a target option would not.
set_source_files_properties(${D3DX_SOURCES} PROPERTIES COMPILE_OPTIONS "-fno-fast-math")
set_target_properties(d3dx PROPERTIES C_STANDARD 17 C_EXTENSIONS ON)
# Private include directories come before win_compat's: wine/include has this build's wine/debug.h and
# the list/rbtree headers that the Wine 9.0 SDK package does not ship where "wine/..." finds them.
target_include_directories(d3dx BEFORE PRIVATE
  ${D3DX_WINE}/include
  ${D3DX_WINE}/d3dx9_36
  ${D3DX_WINE}/d3dcompiler_43
  ${CMAKE_CURRENT_SOURCE_DIR}/port
  ${D3DX_GEN})
target_include_directories(d3dx SYSTEM PRIVATE ${DEPS}/include/vkd3d)
# The d3dx9_43 flavour of Wine's shared d3dx9 source.
target_compile_definitions(d3dx PRIVATE D3DX_SDK_VERSION=43 D3D_COMPILER_VERSION=43 __WINESRC__ _GNU_SOURCE)
target_compile_options(d3dx PRIVATE "SHELL:-include ${CMAKE_CURRENT_SOURCE_DIR}/port/d3dx_port.h"
  -w)
target_link_libraries(d3dx PRIVATE win_compat)
target_link_libraries(d3dx INTERFACE pthread m)

add_subdirectory(test)
