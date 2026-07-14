#pragma once

/**
 * @file metal_backend.hpp
 * @brief macOS Metal 计算后端 + Metal 图形导入器。
 *
 * 与 CUDA 对称：本文件同时提供 IComputeBackend 与 IGraphicsImporter，
 * 因为 Metal 设备与纹理导入天然同一 graphics stack。
 * 仅在 BEATIFY_WITH_METAL（通常为 APPLE）时编译。
 */

#include "api/compute_backend.hpp"
#include "api/device.hpp"
#include "api/graphics_importer.hpp"

#include <memory>

#if defined(BEATIFY_WITH_METAL)

namespace beatify::metal_backend {

class MetalDevice final : public IDevice {
public:
	explicit MetalDevice(bool available);

	BackendKind kind() const override { return BackendKind::Metal; }
	BackendCapabilities caps() const override;
	std::unique_ptr<ITexture> create_texture(const TextureDesc &desc) override;
	std::unique_ptr<IBuffer> create_buffer(size_t size_bytes) override;
	void synchronize() override;

	bool available() const { return available_; }

private:
	bool available_ = false;
};

class MetalComputeBackend final : public IComputeBackend {
public:
	explicit MetalComputeBackend(bool available);

	BackendKind kind() const override { return BackendKind::Metal; }
	IDevice &device() override { return device_; }
	std::unique_ptr<IFaceTracker> create_face_tracker() override;
	std::unique_ptr<IBeautyPass> create_pass(PassId id) override;

private:
	MetalDevice device_;
};

/** @brief OBS Metal 纹理导入（脚手架）。 */
class MetalImporter final : public IGraphicsImporter {
public:
	GraphicsImporterKind kind() const override
	{
		return GraphicsImporterKind::Metal;
	}
	bool is_compatible_with_obs_graphics() const override;
	std::shared_ptr<IFrame> import_obs_texture(const ObsTextureView &view) override;
	bool export_to_obs_texture(const IFrame &frame, ObsTextureView &view) override;
};

std::unique_ptr<IComputeBackend> try_create_metal_backend();
std::unique_ptr<IGraphicsImporter> try_create_metal_importer(void *obs_graphics_context);

} // namespace beatify::metal_backend

#endif // BEATIFY_WITH_METAL
