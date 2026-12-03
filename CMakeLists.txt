cmake_minimum_required(VERSION 4.0.0)

project(HHH C CXX)

if(NOT EMSCRIPTEN)
	message(FATAL_ERROR "This project only supports Emscripten")
endif()

add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/SDL SYSTEM EXCLUDE_FROM_ALL)
add_subdirectory(${CMAKE_CURRENT_LIST_DIR}/magic_enum SYSTEM EXCLUDE_FROM_ALL)

add_executable(core WIN32 ${CMAKE_CURRENT_LIST_DIR}/core.cpp)
target_compile_features(core PRIVATE cxx_std_26)

set_target_properties(core PROPERTIES SUFFIX ".html")
target_link_options(core PRIVATE -sSINGLE_FILE=1 -sSINGLE_FILE_BINARY_ENCODE=1)

set(HHH_SHELL_FILE "${CMAKE_CURRENT_LIST_DIR}/core.html.in")
target_link_options(core PRIVATE --shell-file ${HHH_SHELL_FILE})
set_property(TARGET core APPEND PROPERTY LINK_DEPENDS ${HHH_SHELL_FILE})

target_link_libraries(core PRIVATE SDL3::SDL3-static magic_enum::magic_enum embind)
