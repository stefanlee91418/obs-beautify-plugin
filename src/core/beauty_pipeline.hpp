#pragma once

/**
 * @file beauty_pipeline.hpp
 * @brief 与硬件无关的美颜管线编排器。
 *
 * 职责：
 *   1. 持有 ActiveBackend（compute + importer）
 *   2. 按 PassId 组装渲染图
 *   3. 控制人脸检测降频
 *   4. ping-pong 执行各 Pass
 *
 * OBS 适配层只负责把纹理变成 IFrame，再调用 process()。
 */

#include "api/backend_factory.hpp"
#include "api/beauty_pass.hpp"
#include "api/face_tracker.hpp"
#include "api/types.hpp"
#include "core/face_state.hpp"

#include <memory>
#include <vector>

namespace beatify {

class BeautyPipeline {
public:
	explicit BeautyPipeline(ActiveBackend backend);

	/** @brief 更新用户参数，并同步到已创建的各 Pass。 */
	void set_params(const BeautyParams &params);
	const BeautyParams &params() const { return params_; }

	const ActiveBackend &backend() const { return backend_; }
	/** @brief 例如 "Metal (Metal)"，供 OBS 属性面板只读显示。 */
	const char *backend_summary() const { return backend_.summary.c_str(); }

	/**
	 * @brief 处理一帧。
	 * @return false 表示资源/克隆失败；true 表示成功或已按开关跳过。
	 */
	bool process(IFrame &frame);

private:
	/** 按当前后端创建 Pass 列表（MVP 仅 Passthrough）。 */
	void ensure_passes();
	/** 按间隔更新 FaceState。 */
	void update_faces(IFrame &frame);

	ActiveBackend backend_;
	BeautyParams params_{};
	std::unique_ptr<IFaceTracker> tracker_;
	std::vector<std::unique_ptr<IBeautyPass>> passes_;
	FaceState face_state_{};
	std::shared_ptr<IFrame> staging_; ///< ping-pong 中间帧
};

} // namespace beatify
