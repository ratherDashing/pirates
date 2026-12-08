# The Miles Sound System calls the game makes, as a software mixer on an SDL3 audio stream. The game includes
# include/mss.h in place of RAD's.
add_library(miles STATIC src/miles.cpp src/decoder.cpp)
target_include_directories(miles PRIVATE include third_party)
target_link_libraries(miles PRIVATE win_compat)

# build/<dir>/miles/miles_test <game folder>: plays real sounds of the game through the mixer and checks the output.
add_executable(miles_test test/miles_test.cpp)
target_include_directories(miles_test PRIVATE include src ${DEPS}/include)
target_link_libraries(miles_test PRIVATE miles -L${DEPS}/lib -lSDL3 -lpthread -lm)
set_target_properties(miles_test PROPERTIES EXCLUDE_FROM_ALL TRUE)
