# Beatify CMake feature options + platform defaults.
# Windows: CUDA + D3D11 interop
# Linux:   CUDA + OpenGL interop
# macOS:   Metal
# All:     CPU fallback (always on)

if(WIN32)
  set(_beatify_default_cuda ON)
  set(_beatify_default_metal OFF)
  set(_beatify_default_d3d11 ON)
  set(_beatify_default_gl OFF)
elseif(APPLE)
  set(_beatify_default_cuda OFF)
  set(_beatify_default_metal ON)
  set(_beatify_default_d3d11 OFF)
  set(_beatify_default_gl OFF)
elseif(UNIX)
  set(_beatify_default_cuda ON)
  set(_beatify_default_metal OFF)
  set(_beatify_default_d3d11 OFF)
  set(_beatify_default_gl ON)
else()
  set(_beatify_default_cuda OFF)
  set(_beatify_default_metal OFF)
  set(_beatify_default_d3d11 OFF)
  set(_beatify_default_gl OFF)
endif()

option(BEATIFY_WITH_CPU "Enable CPU compute backend" ON)
option(BEATIFY_WITH_CUDA "Enable NVIDIA CUDA compute backend" ${_beatify_default_cuda})
option(BEATIFY_WITH_METAL "Enable Apple Metal compute backend" ${_beatify_default_metal})
option(BEATIFY_WITH_D3D11_INTEROP "Enable D3D11↔CUDA importer (Windows)" ${_beatify_default_d3d11})
option(BEATIFY_WITH_GL_INTEROP "Enable OpenGL↔CUDA importer (Linux)" ${_beatify_default_gl})
option(BEATIFY_BUILD_OBS_PLUGIN "Build OBS plugin module (requires libobs)" ON)
option(BEATIFY_BUILD_CORE_ONLY "Build core+backends without requiring OBS" OFF)

# Keep fallback always available
if(NOT BEATIFY_WITH_CPU)
  message(WARNING "CPU backend forced ON (required fallback)")
  set(BEATIFY_WITH_CPU ON CACHE BOOL "" FORCE)
endif()

message(STATUS "Beatify CPU=${BEATIFY_WITH_CPU} CUDA=${BEATIFY_WITH_CUDA} Metal=${BEATIFY_WITH_METAL}")
message(STATUS "Beatify D3D11_INTEROP=${BEATIFY_WITH_D3D11_INTEROP} GL_INTEROP=${BEATIFY_WITH_GL_INTEROP}")
