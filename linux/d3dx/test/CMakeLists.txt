# d3dx_test <game folder> [--images <folder>]... [--device] [--verbose]: see d3dx_test.cpp.
# Compiled like the game's own code (win_compat), so that it calls the library through the same headers
# and ABI as the engine does, with winshim for the file paths and the printf dialect.
add_executable(d3dx_test d3dx_test.cpp)
target_compile_options(d3dx_test PRIVATE -fno-rtti -fno-fast-math)
target_link_libraries(d3dx_test PRIVATE win_compat -Wl,--start-group d3dx winshim -Wl,--end-group -L${DEPS}/lib -lSDL3 -ldxvk_d3d9 -lpthread -ldl -lm)
set_target_properties(d3dx_test PROPERTIES BUILD_RPATH "${DEPS}/lib")
