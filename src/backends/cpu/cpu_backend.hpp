#pragma once

/**
 * @file cpu_backend.hpp
 * @brief CPU 计算后端：系统内存帧 + 空跟踪器 + Passthrough Pass。
 *
 * 定位：任意平台最终兜底，也便于无 GPU 环境下做算法正确性对照。
 * 后续可在此接 ONNX Runtime CPU EP / SIMD 磨皮实现。
 */

#include "api/compute_backend.hpp"
#include "api/device.hpp"
#include "api/frame.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace beatify::cpu {

/** @brief 驻留在 CPU 堆上的一帧 BGRA/RGBA 位图。 */
class CpuFrame final : public IFrame {
public:
	CpuFrame(int width, int height, PixelFormat format);

	int width() const override { return width_; }
	int height() const override { return height_; }
	PixelFormat format() const override { return format_; }
	std::shared_ptr<IFrame> clone_on(IDevice &device) override;

	std::vector<uint8_t> &pixels() { return pixels_; }
	const std::vector<uint8_t> &pixels() const { return pixels_; }

private:
	int width_ = 0;
	int height_ = 0;
	PixelFormat format_ = PixelFormat::BGRA8;
	std::vector<uint8_t> pixels_;
};

class CpuTexture final : public ITexture {
public:
	explicit CpuTexture(const TextureDesc &desc) : desc_(desc) {}
	int width() const override { return desc_.width; }
	int height() const override { return desc_.height; }
	PixelFormat format() const override { return desc_.format; }

private:
	TextureDesc desc_{};
};

class CpuBuffer final : public IBuffer {
public:
	explicit CpuBuffer(size_t size) : size_(size), data_(size) {}
	size_t size_bytes() const override { return size_; }

private:
	size_t size_ = 0;
	std::vector<uint8_t> data_;
};

/** @brief CPU「设备」：分配内存侧资源；synchronize 为空操作。 */
class CpuDevice final : public IDevice {
public:
	BackendKind kind() const override { return BackendKind::Cpu; }
	BackendCapabilities caps() const override;
	std::unique_ptr<ITexture> create_texture(const TextureDesc &desc) override;
	std::unique_ptr<IBuffer> create_buffer(size_t size_bytes) override;
	void synchronize() override {}
};

/** @brief 实现 IComputeBackend 的 CPU 版本。 */
class CpuComputeBackend final : public IComputeBackend {
public:
	BackendKind kind() const override { return BackendKind::Cpu; }
	IDevice &device() override { return device_; }
	std::unique_ptr<IFaceTracker> create_face_tracker() override;
	std::unique_ptr<IBeautyPass> create_pass(PassId id) override;

private:
	CpuDevice device_;
};

} // namespace beatify::cpu
