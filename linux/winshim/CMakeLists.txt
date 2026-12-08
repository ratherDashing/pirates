add_library(winshim STATIC winshim_placeholder.cpp)
target_link_libraries(winshim PRIVATE win_compat)
