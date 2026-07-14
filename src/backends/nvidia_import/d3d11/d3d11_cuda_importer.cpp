/**
 * @file d3d11_cuda_importer.cpp
 * @brief D3D11↔CUDA 导入器脚手架。
 */

#include "backends/nvidia_import/d3d11/d3d11_cuda_importer.hpp"

#if defined(BEATIFY_WITH_D3D11_INTEROP)

namespace beatify::nvidia_import {

bool D3D11CudaImporter::is_compatible_with_obs_graphics() const
{
	// 正式检查：gs_get_device_type() == GS_DEVICE_DIRECT3D_11
#if defined(_WIN32)
	return true;
#else
	return false;
#endif
}

std::shared_ptr<IFrame>
D3D11CudaImporter::import_obs_texture(const ObsTextureView &view)
{
	(void)view;
	// TODO 完整步骤：
	// 1) gs_texture_get_obj → ID3D11Texture2D*
	// 2) cudaGraphicsD3D11RegisterResource
	// 3) cudaGraphicsMapResources → 包装为 CudaFrame
	return nullptr;
}

bool D3D11CudaImporter::export_to_obs_texture(const IFrame &, ObsTextureView &)
{
	return true;
}

std::unique_ptr<IGraphicsImporter>
try_create_d3d11_cuda_importer(void *obs_graphics_context)
{
	(void)obs_graphics_context;
	auto importer = std::make_unique<D3D11CudaImporter>();
	if (!importer->is_compatible_with_obs_graphics())
		return nullptr;
	return importer;
}

} // namespace beatify::nvidia_import

#endif // BEATIFY_WITH_D3D11_INTEROP
