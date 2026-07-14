/**
 * @file gl_cuda_importer.cpp
 * @brief OpenGL↔CUDA 导入器脚手架（Linux）。
 */

#include "backends/nvidia_import/opengl/gl_cuda_importer.hpp"

#if defined(BEATIFY_WITH_GL_INTEROP)

namespace beatify::nvidia_import {

bool GLCudaImporter::is_compatible_with_obs_graphics() const
{
	// 正式检查：gs_get_device_type() == GS_DEVICE_OPENGL
#if defined(__linux__)
	return true;
#else
	return false;
#endif
}

std::shared_ptr<IFrame>
GLCudaImporter::import_obs_texture(const ObsTextureView &view)
{
	(void)view;
	// TODO：
	// 1) gs_texture_get_obj → GLuint
	// 2) cudaGraphicsGLRegisterImage
	// 3) map → CudaFrame
	return nullptr;
}

bool GLCudaImporter::export_to_obs_texture(const IFrame &, ObsTextureView &)
{
	return true;
}

std::unique_ptr<IGraphicsImporter>
try_create_gl_cuda_importer(void *obs_graphics_context)
{
	(void)obs_graphics_context;
	auto importer = std::make_unique<GLCudaImporter>();
	if (!importer->is_compatible_with_obs_graphics())
		return nullptr;
	return importer;
}

} // namespace beatify::nvidia_import

#endif // BEATIFY_WITH_GL_INTEROP
