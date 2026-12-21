cmake_minimum_required(VERSION 3.16)
project(PlutoSDR LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
add_subdirectory(third_party/glfw)

find_package(SoapySDR REQUIRED)
find_package(OpenGL REQUIRED)
find_package(PNG QUIET)
find_package(JPEG QUIET)

add_executable(pluto_sdr
    src/main.cpp
    src/app_state.cpp
    src/dsp.cpp
    src/pcm_player.cpp
    src/sdr_worker.cpp
    src/gui.cpp
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_glfw.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
    third_party/implot/implot.cpp
    third_party/implot/implot_items.cpp
)

set_source_files_properties(src/dsp.cpp src/sdr_worker.cpp PROPERTIES COMPILE_OPTIONS "-O2")

target_include_directories(pluto_sdr PRIVATE
    src
    third_party/imgui
    third_party/imgui/backends
    third_party/implot
    third_party/glfw/include
)

target_link_libraries(pluto_sdr PRIVATE
    ${SoapySDR_LIBRARIES}
    glfw
    OpenGL::GL
    m
    ${CMAKE_DL_LIBS}
)

if(PNG_FOUND)
    target_compile_definitions(pluto_sdr PRIVATE HAS_LIBPNG=1)
    target_include_directories(pluto_sdr PRIVATE ${PNG_INCLUDE_DIRS})
    target_link_libraries(pluto_sdr PRIVATE ${PNG_LIBRARIES})
endif()

if(JPEG_FOUND)
    target_compile_definitions(pluto_sdr PRIVATE HAS_LIBJPEG=1)
    target_include_directories(pluto_sdr PRIVATE ${JPEG_INCLUDE_DIRS})
    target_link_libraries(pluto_sdr PRIVATE ${JPEG_LIBRARIES})
endif()
