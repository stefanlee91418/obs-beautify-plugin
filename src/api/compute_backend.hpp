#pragma once

/**
 * @file compute_backend.hpp
 * @brief 计算后端工厂接口：创建人脸跟踪器与各类 Beauty Pass。
 *
 * IComputeBackend 绑定某一种加速器家族（CUDA / Metal / CPU）。
 * 与 IGraphicsImporter 配对后组成 ActiveBackend。
 */

#include "api/beauty_pass.hpp"
#include "api/device.hpp"
#include "api/face_tracker.hpp"
#include "api/types.hpp"

#include <memory>

namespace beatify {

/**
 * @brief 某一加速器上的算法能力入口。
 *
 * 典型生命周期：BackendFactory 创建 → BeautyPipeline 持有 →
 * 用 create_pass / create_face_tracker 组建渲染图。
 */
class IComputeBackend {
public:
	virtual ~IComputeBackend() = default;

	virtual BackendKind kind() const = 0;
	virtual IDevice &device() = 0;

	/** @brief 创建该后端上的人脸检测/跟踪实现。 */
	virtual std::unique_ptr<IFaceTracker> create_face_tracker() = 0;

	/**
	 * @brief 按语义 ID 创建 Pass。
	 * 未知 ID 时可回退到 Passthrough，避免管线崩溃。
	 */
	virtual std::unique_ptr<IBeautyPass> create_pass(PassId id) = 0;
};

} // namespace beatify
