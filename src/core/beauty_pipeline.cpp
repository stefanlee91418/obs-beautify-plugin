/**
 * @file beauty_pipeline.cpp
 * @brief BeautyPipeline 实现：检测降频 + Pass 链式执行。
 */

#include "core/beauty_pipeline.hpp"

#include <algorithm>
#include <utility>

namespace beatify {

BeautyPipeline::BeautyPipeline(ActiveBackend backend)
	: backend_(std::move(backend))
{
	// 后端就绪后立刻创建跟踪器与 Pass 图，避免首帧卡顿在懒加载上。
	if (backend_.compute) {
		tracker_ = backend_.compute->create_face_tracker();
		ensure_passes();
	}
}

void BeautyPipeline::set_params(const BeautyParams &params)
{
	params_ = params;
	// 参数变更时推送到每个 Pass（映射 sigma / 混合权重等）。
	for (auto &pass : passes_) {
		if (pass)
			pass->configure(params_);
	}
}

void BeautyPipeline::ensure_passes()
{
	passes_.clear();
	if (!backend_.compute)
		return;

	// MVP：仅直通。后续按序插入 SkinMask → Soften → Whiten → Warp → Composite。
	passes_.push_back(backend_.compute->create_pass(PassId::Passthrough));
	for (auto &pass : passes_) {
		if (pass)
			pass->configure(params_);
	}
}

void BeautyPipeline::update_faces(IFrame &frame)
{
	face_state_.frame_index++;

	if (!tracker_ || !params_.enabled) {
		face_state_.faces.clear();
		return;
	}

	// 性能模式：每隔 detect_interval_frames 跑一次完整检测；
	// 质量模式：每帧检测。中间帧复用上一帧关键点（后续可换卡尔曼/光流）。
	const int interval =
		params_.performance_mode
			? std::max(1, params_.detect_interval_frames)
			: 1;

	if (face_state_.frame_index % interval != 0 && !face_state_.faces.empty()) {
		face_state_.tracked_from_cache = true;
		return;
	}

	face_state_.faces = tracker_->process(frame);
	face_state_.tracked_from_cache = false;
}

bool BeautyPipeline::process(IFrame &frame)
{
	if (!params_.enabled || !backend_.compute || passes_.empty())
		return true;

	update_faces(frame);

	// 首次需要 staging 作为 ping-pong 的另一端。
	if (!staging_)
		staging_ = frame.clone_on(backend_.compute->device());

	IFrame *in = &frame;
	IFrame *out = staging_.get();
	if (!out)
		return false;

	// 每个 Pass 读 in 写 out，然后交换指针，形成链式处理。
	for (auto &pass : passes_) {
		if (!pass)
			continue;
		pass->execute(*in, *out, face_state_);
		std::swap(in, out);
	}

	// 若最终结果停在 staging，需要拷回主帧。
	// 当前 Passthrough 脚手架尚未完成真正的 device→device 回写，保留钩子。
	if (in != &frame) {
		auto brought = in->clone_on(backend_.compute->device());
		if (!brought)
			return false;
		(void)brought;
	}

	backend_.compute->device().synchronize();
	return true;
}

} // namespace beatify
