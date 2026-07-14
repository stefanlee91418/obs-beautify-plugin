cmake_minimum_required(VERSION 3.16)

project(obs-beatify VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(BeatifyOptions)

set(BEATIFY_CORE_SOURCES
  src/core/beauty_pipeline.cpp
  src/backends/factory.cpp
  src/backends/cpu/cpu_backend.cpp
  src/backends/cpu/cpu_importer.cpp
)

set(BEATIFY_CORE_HEADERS
  src/api/types.hpp
  src/api/frame.hpp
  src/api/device.hpp
  src/api/compute_backend.hpp
  src/api/graphics_importer.hpp
  src/api/face_tracker.hpp
  src/api/beauty_pass.hpp
  src/api/backend_factory.hpp
  src/core/face_state.hpp
  src/core/beauty_pipeline.hpp
)

if(BEATIFY_WITH_CUDA)
  list(APPEND BEATIFY_CORE_SOURCES src/backends/cuda/cuda_backend.cpp)
endif()

if(BEATIFY_WITH_D3D11_INTEROP)
  list(APPEND BEATIFY_CORE_SOURCES
    src/backends/nvidia_import/d3d11/d3d11_cuda_importer.cpp)
endif()

if(BEATIFY_WITH_GL_INTEROP)
  list(APPEND BEATIFY_CORE_SOURCES
    src/backends/nvidia_import/opengl/gl_cuda_importer.cpp)
endif()

if(BEATIFY_WITH_METAL)
  list(APPEND BEATIFY_CORE_SOURCES src/backends/metal/metal_backend.cpp)
endif()

add_library(beatify_core STATIC ${BEATIFY_CORE_SOURCES} ${BEATIFY_CORE_HEADERS})
add_library(beatify::core ALIAS beatify_core)

target_include_directories(beatify_core
  PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

target_compile_definitions(beatify_core
  PUBLIC
    $<$<BOOL:${BEATIFY_WITH_CPU}>:BEATIFY_WITH_CPU=1>
    $<$<BOOL:${BEATIFY_WITH_CUDA}>:BEATIFY_WITH_CUDA=1>
    $<$<BOOL:${BEATIFY_WITH_METAL}>:BEATIFY_WITH_METAL=1>
    $<$<BOOL:${BEATIFY_WITH_D3D11_INTEROP}>:BEATIFY_WITH_D3D11_INTEROP=1>
    $<$<BOOL:${BEATIFY_WITH_GL_INTEROP}>:BEATIFY_WITH_GL_INTEROP=1>
)

if(MSVC)
  target_compile_options(beatify_core PRIVATE /W4)
else()
  target_compile_options(beatify_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

# Optional smoke test that does not need OBS (always useful on CI / macOS).
add_executable(beatify_backend_smoke
  src/tools/backend_smoke.cpp
)
target_link_libraries(beatify_backend_smoke PRIVATE beatify::core)

if(BEATIFY_BUILD_OBS_PLUGIN AND NOT BEATIFY_BUILD_CORE_ONLY)
  find_package(libobs QUIET)
  if(NOT libobs_FOUND)
    find_package(ObsPluginHelpers QUIET)
  endif()

  if(TARGET OBS::libobs OR TARGET libobs)
    add_library(obs-beatify MODULE
      src/plugin-main.cpp
      src/obs/beatify-filter.cpp
    )
    target_link_libraries(obs-beatify PRIVATE beatify::core)

    if(TARGET OBS::libobs)
      target_link_libraries(obs-beatify PRIVATE OBS::libobs)
    else()
      target_link_libraries(obs-beatify PRIVATE libobs)
    endif()

    target_include_directories(obs-beatify PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src")

    set_target_properties(obs-beatify PROPERTIES
      PREFIX ""
      OUTPUT_NAME "obs-beatify"
    )

    install(TARGETS obs-beatify
      LIBRARY DESTINATION obs-plugins
      RUNTIME DESTINATION obs-plugins
    )
    install(DIRECTORY data/ DESTINATION data/obs-plugins/obs-beatify)
  else()
    message(WARNING
      "libobs not found — building beatify_core + smoke test only. "
      "Install OBS SDK or pass -DBEATIFY_BUILD_CORE_ONLY=ON to silence this.")
  endif()
endif()
