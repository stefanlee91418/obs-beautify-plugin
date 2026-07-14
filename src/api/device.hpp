#pragma once

/**
 * @file device.hpp
 * @brief 计算设备抽象：分配纹理/缓冲、同步队列。
 *
 * 对应 CUDA device、Metal device、或 CPU“伪设备”。
 * Domain 层通过 IDevice 拿能力信息与资源，不直接调用 cudaMalloc 等。
 */

#include "api/types.hpp"

#include <memory>

namespace beatify {

/** @brief 设备侧纹理资源（实现可持有 CUDA array / MTLTexture 等）。 */
class ITexture {
public:
	virtual ~ITexture() = default;
	virtual int width() const = 0;
	virtual int height() const = 0;
	virtual PixelFormat format() const = 0;
};

/** @brief 设备侧线性缓冲（关键点、网格、常量参数等）。 */
class IBuffer {
public:
	virtual ~IBuffer() = default;
	virtual size_t size_bytes() const = 0;
};

/**
 * @brief 一台可用的计算设备。
 *
 * synchronize() 在一帧结束时调用，确保 GPU 命令完成后再交给 OBS 采样。
 */
class IDevice {
public:
	virtual ~IDevice() = default;

	virtual BackendKind kind() const = 0;
	virtual BackendCapabilities caps() const = 0;
	virtual std::unique_ptr<ITexture> create_texture(const TextureDesc &desc) = 0;
	virtual std::unique_ptr<IBuffer> create_buffer(size_t size_bytes) = 0;
	virtual void synchronize() = 0;
};

} // namespace beatify
