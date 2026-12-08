add_library(d3dx STATIC d3dx_placeholder.cpp)
target_link_libraries(d3dx PRIVATE win_compat)
