#pragma once

/**
 * @file d3d11_cuda_importer.hpp
 * @brief Windows：OBS D3D11 纹理 ↔ CUDA Graphics Interop。
 *
 * 数据链：
 *   gs_texture → ID3D11Texture2D*
 *     → cudaGraphicsD3D11RegisterResource
 *     → map → CUDA array/surface → 美颜 kernel → unmap
 *
 * 项目定案：Windows 只保 D3D11，不做 OpenGL 互操作。
 */

#include "api/graphics_importer.hpp"

#include <memory>

#if defined(BEATIFY_WITH_D3D11_INTEROP)

namespace beatify::nvidia_import {

class D3D11CudaImporter final : public IGraphicsImporter {
public:
	GraphicsImporterKind kind() const override
	{
		return GraphicsImporterKind::D3D11Cuda;
	}

	bool is_compatible_with_obs_graphics() const override;

	std::shared_ptr<IFrame> import_obs_texture(const ObsTextureView &view) override;
	bool export_to_obs_texture(const IFrame &frame, ObsTextureView &view) override;
};

/** @brief 若当前平台/OBS 图形为 D3D11 则创建导入器，否则返回 nullptr。 */
std::unique_ptr<IGraphicsImporter> try_create_d3d11_cuda_importer(void *obs_graphics_context);

} // namespace beatify::nvidia_import

#endif // BEATIFY_WITH_D3D11_INTEROP
