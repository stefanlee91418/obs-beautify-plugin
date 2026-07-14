#pragma once

/**
 * @file gl_cuda_importer.hpp
 * @brief Linux：OBS OpenGL 纹理 ↔ CUDA Graphics Interop。
 *
 * 数据链：
 *   gs_texture → GLuint
 *     → cudaGraphicsGLRegisterImage
 *     → map → CUDA array → 美颜 kernel（与 Windows 共用 backends/cuda）
 *
 * 若 OBS 将来默认 Vulkan，当前策略是降级 CPU，避免半吊子 Vulkan-CUDA。
 */

#include "api/graphics_importer.hpp"

#include <memory>

#if defined(BEATIFY_WITH_GL_INTEROP)

namespace beatify::nvidia_import {

class GLCudaImporter final : public IGraphicsImporter {
public:
	GraphicsImporterKind kind() const override
	{
		return GraphicsImporterKind::OpenGLCuda;
	}

	bool is_compatible_with_obs_graphics() const override;

	std::shared_ptr<IFrame> import_obs_texture(const ObsTextureView &view) override;
	bool export_to_obs_texture(const IFrame &frame, ObsTextureView &view) override;
};

std::unique_ptr<IGraphicsImporter> try_create_gl_cuda_importer(void *obs_graphics_context);

} // namespace beatify::nvidia_import

#endif // BEATIFY_WITH_GL_INTEROP
