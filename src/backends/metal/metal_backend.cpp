/**
 * @file metal_backend.cpp
 * @brief Metal 后端脚手架实现。
 *
 * 当前 macOS 上“看得见”的美颜由 OBS beautify.effect 完成；
 * 本后端负责工厂选择日志（Metal）并为后续 MPS/Core ML 留接口。
 */

#include "backends/metal/metal_backend.hpp"

#if defined(BEATIFY_WITH_METAL)

#include "api/beauty_pass.hpp"
#include "api/face_tracker.hpp"
#include "core/face_state.hpp"

namespace beatify::metal_backend {
namespace {

class NullFaceTracker final : public IFaceTracker {
public:
	std::vector<FaceLandmarks> process(IFrame &) override { return {}; }
};

class PassthroughPass final : public IBeautyPass {
public:
	PassId id() const override { return PassId::Passthrough; }
	void configure(const BeautyParams &) override {}
	void execute(IFrame &, IFrame &, const FaceState &) override {}
};

class MetalTexture final : public ITexture {
public:
	explicit MetalTexture(const TextureDesc &desc) : desc_(desc) {}
	int width() const override { return desc_.width; }
	int height() const override { return desc_.height; }
	PixelFormat format() const override { return desc_.format; }

private:
	TextureDesc desc_{};
};

class MetalBuffer final : public IBuffer {
public:
	explicit MetalBuffer(size_t size) : size_(size) {}
	size_t size_bytes() const override { return size_; }

private:
	size_t size_ = 0;
};

} // namespace

MetalDevice::MetalDevice(bool available) : available_(available) {}

BackendCapabilities MetalDevice::caps() const
{
	BackendCapabilities c;
	c.supports_zero_copy_obs = available_;
	c.preferred_detect_width = 640;
	c.device_name = available_ ? "Apple (Metal stub)" : "Apple (unavailable)";
	return c;
}

std::unique_ptr<ITexture> MetalDevice::create_texture(const TextureDesc &desc)
{
	return std::make_unique<MetalTexture>(desc);
}

std::unique_ptr<IBuffer> MetalDevice::create_buffer(size_t size_bytes)
{
	return std::make_unique<MetalBuffer>(size_bytes);
}

void MetalDevice::synchronize() {}

MetalComputeBackend::MetalComputeBackend(bool available) : device_(available) {}

std::unique_ptr<IFaceTracker> MetalComputeBackend::create_face_tracker()
{
	return std::make_unique<NullFaceTracker>();
}

std::unique_ptr<IBeautyPass> MetalComputeBackend::create_pass(PassId id)
{
	(void)id;
	return std::make_unique<PassthroughPass>();
}

bool MetalImporter::is_compatible_with_obs_graphics() const
{
#if defined(__APPLE__)
	return true; // 正式版应确认 OBS 使用 Metal 图形后端
#else
	return false;
#endif
}

std::shared_ptr<IFrame>
MetalImporter::import_obs_texture(const ObsTextureView &view)
{
	(void)view;
	// TODO: 从 gs_texture 取得 MTLTexture / IOSurface 并包装为 IFrame。
	return nullptr;
}

bool MetalImporter::export_to_obs_texture(const IFrame &, ObsTextureView &)
{
	return true;
}

std::unique_ptr<IComputeBackend> try_create_metal_backend()
{
#if defined(__APPLE__)
	return std::make_unique<MetalComputeBackend>(true);
#else
	return nullptr;
#endif
}

std::unique_ptr<IGraphicsImporter>
try_create_metal_importer(void *obs_graphics_context)
{
	(void)obs_graphics_context;
	auto importer = std::make_unique<MetalImporter>();
	if (!importer->is_compatible_with_obs_graphics())
		return nullptr;
	return importer;
}

} // namespace beatify::metal_backend

#endif // BEATIFY_WITH_METAL
