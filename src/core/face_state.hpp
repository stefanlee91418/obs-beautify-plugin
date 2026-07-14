#pragma once

/**
 * @file face_state.hpp
 * @brief 管线在相邻帧之间缓存的人脸状态。
 *
 * 完整检测可能只每隔 N 帧跑一次；中间帧复用上一帧 faces，
 * 并用 tracked_from_cache 标记，便于 Warp 做平滑或衰减。
 */

#include "api/face_tracker.hpp"
#include "api/types.hpp"

#include <vector>

namespace beatify {

/** @brief 当前处理时刻的人脸快照。 */
struct FaceState {
	std::vector<FaceLandmarks> faces; ///< 本帧可见人脸（可能为空）
	int frame_index = 0;              ///< 管线内部帧计数
	bool tracked_from_cache = false;  ///< true=未重新检测，复用缓存
};

} // namespace beatify
