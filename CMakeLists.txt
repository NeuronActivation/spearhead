cmake_minimum_required(VERSION 3.27)
project(spearhead)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

add_subdirectory(external/spear/engine spear_engine)

file(GLOB_RECURSE GAME_SOURCES CONFIGURE_DEPENDS "src/*.cc")
add_executable(spearhead ${GAME_SOURCES})
target_link_libraries(spearhead PRIVATE spear)
target_compile_definitions(spearhead PRIVATE GAME_ASSETS="${CMAKE_CURRENT_SOURCE_DIR}/assets")
