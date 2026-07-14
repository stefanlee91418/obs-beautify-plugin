#pragma once

/**
 * @file frame.hpp
 * @brief 与硬件无关的视频帧句柄接口。
 *
 * IFrame 屏蔽底层是：
 *   - OBS gs_texture / D3D11 texture
 *   - CUDA array / surface
 *   - Metal texture
 *   - CPU 位图
 * BeautyPipeline 只对 IFrame 做 process，不关心内存在哪块芯片上。
 */

#include "api/types.hpp"

#include <memory>

namespace beatify {

class IDevice;

/**
 * @brief 后端无关的一帧图像。
 *
 * 可能是零拷贝别名（alias），也可能是深拷贝出的 staging。
 * clone_on() 用于跨设备或生成 ping-pong 中间缓冲。
 */
class IFrame {
public:
	virtual ~IFrame() = default;

	virtual int width() const = 0;
	virtual int height() const = 0;
	virtual PixelFormat format() const = 0;

	/**
	 * @brief 将本帧克隆/转换到指定设备。
	 * @return 同设备时可返回浅别名；跨设备失败时返回 nullptr。
	 */
	virtual std::shared_ptr<IFrame> clone_on(IDevice &device) = 0;
};

} // namespace beatify
