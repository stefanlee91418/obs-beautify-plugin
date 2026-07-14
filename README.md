# OBS Beatify Plugin

Realtime beautify filter for OBS with pluggable compute backends:

| Platform | Graphics | Compute | Fallback |
|----------|----------|---------|----------|
| Windows  | D3D11 only | CUDA (+ TensorRT later) | CPU |
| Linux    | OpenGL     | CUDA (+ TensorRT later) | CPU |
| macOS    | Metal      | Metal (+ Core ML later) | CPU |

## Layout

- `src/api` — hardware-agnostic interfaces
- `src/core` — `BeautyPipeline` / params / face state
- `src/backends/cuda` — shared NVIDIA compute (Win + Linux)
- `src/backends/nvidia_import/d3d11` — Windows D3D11↔CUDA importer
- `src/backends/nvidia_import/opengl` — Linux GL↔CUDA importer
- `src/backends/metal` — macOS Metal
- `src/backends/cpu` — always-on fallback
- `src/obs` — OBS filter adapter

## Build (core + smoke, no OBS SDK)

```bash
cmake -S . -B build -DBEATIFY_BUILD_CORE_ONLY=ON
cmake --build build
./build/beatify_backend_smoke
```

## Build (OBS plugin)

Requires OBS development packages / `libobs` CMake package:

```bash
cmake -S . -B build
cmake --build build
```

CMake auto-selects interop by platform (D3D11 on Windows, OpenGL on Linux, Metal on macOS).
