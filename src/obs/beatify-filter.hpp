#pragma once

/**
 * @file beatify-filter.hpp
 * @brief OBS 滤镜：美颜 effect + Vision 关键点 / 五官 ROI。
 */

#include "api/face_tracker.hpp"
#include "api/types.hpp"
#include "core/beauty_pipeline.hpp"

#include <graphics/graphics.h>
#include <obs-module.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

namespace beatify::obs_adapter {

/** 传给 shader 的 Vision ROI 快照（渲染线程只读拷贝）。 */
struct LandmarkRoiUniforms {
	bool valid = false;
	float face_box[4] = {0.2f, 0.1f, 0.6f, 0.7f}; // x,y,w,h
	float left_eye[4] = {0.f, 0.f, 0.f, 0.f};     // cx,cy,rx,ry
	float right_eye[4] = {0.f, 0.f, 0.f, 0.f};
	float mouth[4] = {0.f, 0.f, 0.f, 0.f};
};

struct FilterContext {
	obs_source_t *source = nullptr;
	std::unique_ptr<BeautyPipeline> pipeline;
	BeautyParams params{};

	gs_effect_t *effect = nullptr;
	gs_eparam_t *soften_param = nullptr;
	gs_eparam_t *whiten_param = nullptr;
	gs_eparam_t *blemish_param = nullptr;
	gs_eparam_t *master_param = nullptr;
	gs_eparam_t *detail_param = nullptr;
	gs_eparam_t *skin_param = nullptr;
	gs_eparam_t *face_param = nullptr;
	gs_eparam_t *show_mask_param = nullptr;
	gs_eparam_t *tex_width_param = nullptr;
	gs_eparam_t *tex_height_param = nullptr;

	gs_eparam_t *landmark_valid_param = nullptr;
	gs_eparam_t *face_box_param = nullptr;
	gs_eparam_t *left_eye_param = nullptr;
	gs_eparam_t *right_eye_param = nullptr;
	gs_eparam_t *mouth_param = nullptr;
	gs_eparam_t *protect_features_param = nullptr;
	gs_eparam_t *slim_face_param = nullptr;
	gs_eparam_t *big_eye_param = nullptr;

	gs_texrender_t *texrender = nullptr;
	gs_stagesurf_t *stagesurface = nullptr;
	uint32_t capture_w = 0;
	uint32_t capture_h = 0;

	std::atomic<bool> capture_requested{false};
	std::atomic<bool> vision_busy{false};
	std::atomic<bool> destroyed{false};
	int tick_counter = 0;

	std::mutex landmarks_mutex;
	std::vector<FaceLandmarks> landmarks;
	std::vector<Vec2> debug_points;
	LandmarkRoiUniforms roi_uniforms;
};

void register_filter();

} // namespace beatify::obs_adapter
