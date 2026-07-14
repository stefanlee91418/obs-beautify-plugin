/**
 * @file cpu_backend.cpp
 * @brief CPU 后端实现：位图帧拷贝、空人脸跟踪、Passthrough Pass。
 */

#include "backends/cpu/cpu_backend.hpp"

#include "api/beauty_pass.hpp"
#include "api/face_tracker.hpp"
#include "core/face_state.hpp"

#include <algorithm>
#include <cstring>

namespace beatify::cpu {
namespace {

/** 粗略按格式估算每像素字节数（未知格式按 4 字节兜底）。 */
size_t bytes_per_pixel(PixelFormat format)
{
	switch (format) {
	case PixelFormat::BGRA8:
	case PixelFormat::RGBA8:
		return 4;
	default:
		return 4;
	}
}

/** 脚手架：不做人脸检测，始终返回空列表。 */
class NullFaceTracker final : public IFaceTracker {
public:
	std::vector<FaceLandmarks> process(IFrame &) override { return {}; }
};

/** 直通 Pass：把源 CPU 帧像素复制到目标帧。 */
class PassthroughPass final : public IBeautyPass {
public:
	PassId id() const override { return PassId::Passthrough; }
	void configure(const BeautyParams &) override {}
	void execute(IFrame &in, IFrame &out, const FaceState &) override
	{
		auto *src = dynamic_cast<CpuFrame *>(&in);
		auto *dst = dynamic_cast<CpuFrame *>(&out);
		if (!src || !dst)
			return;
		if (src == dst)
			return;
		dst->pixels() = src->pixels();
	}
};

} // namespace

CpuFrame::CpuFrame(int width, int height, PixelFormat format)
	: width_(width),
	  height_(height),
	  format_(format),
	  pixels_(static_cast<size_t>(width) * static_cast<size_t>(height) *
		  bytes_per_pixel(format))
{
}

std::shared_ptr<IFrame> CpuFrame::clone_on(IDevice &device)
{
	// 只能克隆到 CPU 设备；跨到 CUDA/Metal 应由专门的 converter 完成。
	if (device.kind() != BackendKind::Cpu)
		return nullptr;

	auto copy = std::make_shared<CpuFrame>(width_, height_, format_);
	copy->pixels() = pixels_;
	return copy;
}

BackendCapabilities CpuDevice::caps() const
{
	BackendCapabilities c;
	c.device_name = "CPU";
	c.preferred_detect_width = 320; // CPU 检测建议更低分辨率
	c.supports_zero_copy_obs = false;
	return c;
}

std::unique_ptr<ITexture> CpuDevice::create_texture(const TextureDesc &desc)
{
	return std::make_unique<CpuTexture>(desc);
}

std::unique_ptr<IBuffer> CpuDevice::create_buffer(size_t size_bytes)
{
	return std::make_unique<CpuBuffer>(size_bytes);
}

std::unique_ptr<IFaceTracker> CpuComputeBackend::create_face_tracker()
{
	return std::make_unique<NullFaceTracker>();
}

std::unique_ptr<IBeautyPass> CpuComputeBackend::create_pass(PassId id)
{
	switch (id) {
	case PassId::Passthrough:
	default:
		// 尚未实现的 Pass 一律回退直通，保证管线可运行。
		return std::make_unique<PassthroughPass>();
	}
}

} // namespace beatify::cpu
