/**
 * @file beatify-filter.cpp
 * @brief OBS 滤镜：局部美颜 + Vision 五官 ROI 避让。
 */

#include "obs/beatify-filter.hpp"

#include "api/backend_factory.hpp"

#if defined(__APPLE__)
#include "backends/metal/vision_landmarks.hpp"
#endif

#include <graphics/matrix4.h>
#include <graphics/vec4.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <new>
#include <thread>
#include <utility>
#include <vector>

namespace beatify::obs_adapter {
namespace {

BeautyParams params_from_settings(obs_data_t *settings)
{
	BeautyParams p;
	p.enabled = obs_data_get_bool(settings, "enabled");
	p.master_strength =
		static_cast<float>(obs_data_get_double(settings, "master_strength"));
	p.soften = static_cast<float>(obs_data_get_double(settings, "soften"));
	p.whiten = static_cast<float>(obs_data_get_double(settings, "whiten"));
	p.blemish = static_cast<float>(obs_data_get_double(settings, "blemish"));
	p.slim_face = static_cast<float>(obs_data_get_double(settings, "slim_face"));
	p.big_eye = static_cast<float>(obs_data_get_double(settings, "big_eye"));
	p.detail_preserve =
		static_cast<float>(obs_data_get_double(settings, "detail_preserve"));
	p.skin_sensitivity =
		static_cast<float>(obs_data_get_double(settings, "skin_sensitivity"));
	p.face_priority =
		static_cast<float>(obs_data_get_double(settings, "face_priority"));
	p.show_mask = obs_data_get_bool(settings, "show_mask");
	p.show_landmarks = obs_data_get_bool(settings, "show_landmarks");
	p.protect_features = obs_data_get_bool(settings, "protect_features");
	p.performance_mode = obs_data_get_bool(settings, "performance_mode");
	p.detect_interval_frames =
		static_cast<int>(obs_data_get_int(settings, "detect_interval"));
	return p;
}

const char *filter_get_name(void *)
{
	return obs_module_text("BeatifyFilter");
}

void set_vec4_param(gs_eparam_t *param, float x, float y, float z, float w)
{
	if (!param)
		return;
	struct vec4 v;
	vec4_set(&v, x, y, z, w);
	gs_effect_set_vec4(param, &v);
}

void destroy_graphics_resources(FilterContext *ctx)
{
	if (!ctx)
		return;
	obs_enter_graphics();
	if (ctx->effect) {
		gs_effect_destroy(ctx->effect);
		ctx->effect = nullptr;
	}
	if (ctx->stagesurface) {
		gs_stagesurface_destroy(ctx->stagesurface);
		ctx->stagesurface = nullptr;
	}
	if (ctx->texrender) {
		gs_texrender_destroy(ctx->texrender);
		ctx->texrender = nullptr;
	}
	obs_leave_graphics();

	ctx->soften_param = nullptr;
	ctx->whiten_param = nullptr;
	ctx->blemish_param = nullptr;
	ctx->master_param = nullptr;
	ctx->detail_param = nullptr;
	ctx->skin_param = nullptr;
	ctx->face_param = nullptr;
	ctx->show_mask_param = nullptr;
	ctx->tex_width_param = nullptr;
	ctx->tex_height_param = nullptr;
	ctx->landmark_valid_param = nullptr;
	ctx->face_box_param = nullptr;
	ctx->left_eye_param = nullptr;
	ctx->right_eye_param = nullptr;
	ctx->mouth_param = nullptr;
	ctx->protect_features_param = nullptr;
	ctx->slim_face_param = nullptr;
	ctx->big_eye_param = nullptr;
	ctx->capture_w = 0;
	ctx->capture_h = 0;
}

void ensure_capture_targets(FilterContext *ctx, uint32_t w, uint32_t h)
{
	if (!ctx->texrender)
		ctx->texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);

	if (ctx->stagesurface && ctx->capture_w == w && ctx->capture_h == h)
		return;

	if (ctx->stagesurface) {
		gs_stagesurface_destroy(ctx->stagesurface);
		ctx->stagesurface = nullptr;
	}
	ctx->stagesurface = gs_stagesurface_create(w, h, GS_BGRA);
	ctx->capture_w = w;
	ctx->capture_h = h;
}

void fill_roi_from_face(const FaceLandmarks &face, LandmarkRoiUniforms &roi)
{
	roi.valid = face.bbox.w > 0.01f && face.bbox.h > 0.01f;
	roi.face_box[0] = face.bbox.x;
	roi.face_box[1] = face.bbox.y;
	roi.face_box[2] = face.bbox.w;
	roi.face_box[3] = face.bbox.h;

	auto fill_part = [](float *dst, const FacePartRoi &p) {
		if (p.valid) {
			dst[0] = p.center.x;
			dst[1] = p.center.y;
			dst[2] = p.radius.x;
			dst[3] = p.radius.y;
		} else {
			dst[0] = dst[1] = dst[2] = dst[3] = 0.f;
		}
	};
	fill_part(roi.left_eye, face.left_eye);
	fill_part(roi.right_eye, face.right_eye);
	fill_part(roi.mouth, face.mouth);
}

#if defined(__APPLE__)

void launch_vision_job(FilterContext *ctx, std::vector<uint8_t> pixels, int w,
		       int h)
{
	ctx->vision_busy = true;
	std::thread([ctx, buf = std::move(pixels), w, h]() mutable {
		auto faces = beatify::vision::detect_landmarks_bgra(
			buf.data(), w, h, w * 4);

		if (!ctx->destroyed.load()) {
			std::lock_guard<std::mutex> lock(ctx->landmarks_mutex);
			ctx->landmarks = std::move(faces);
			ctx->debug_points.clear();

			// 选最大脸作为主 ROI
			const FaceLandmarks *best = nullptr;
			float best_area = 0.f;
			for (const auto &face : ctx->landmarks) {
				for (const auto &pt : face.points)
					ctx->debug_points.push_back(pt);
				const float area = face.bbox.w * face.bbox.h;
				if (area > best_area) {
					best_area = area;
					best = &face;
				}
			}

			if (best)
				fill_roi_from_face(*best, ctx->roi_uniforms);
			else
				ctx->roi_uniforms.valid = false;

			blog(LOG_DEBUG,
			     "[beatify] Vision faces=%zu points=%zu parts=%d",
			     ctx->landmarks.size(), ctx->debug_points.size(),
			     best && best->has_parts ? 1 : 0);
		}
		ctx->vision_busy = false;
	}).detach();
}

void try_capture_for_vision(FilterContext *ctx, uint32_t src_w, uint32_t src_h)
{
	if (!ctx || ctx->vision_busy.load() || ctx->destroyed.load())
		return;

	uint32_t vw = src_w;
	uint32_t vh = src_h;
	const uint32_t max_w = 640;
	if (vw > max_w) {
		vh = static_cast<uint32_t>(static_cast<uint64_t>(vh) * max_w / vw);
		vw = max_w;
		if (vh < 1)
			vh = 1;
	}

	obs_source_t *target = obs_filter_get_target(ctx->source);
	if (!target)
		return;

	ensure_capture_targets(ctx, vw, vh);
	if (!ctx->texrender || !ctx->stagesurface)
		return;

	gs_texrender_reset(ctx->texrender);
	if (!gs_texrender_begin(ctx->texrender, vw, vh))
		return;

	struct vec4 clear_color;
	vec4_zero(&clear_color);
	gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
	gs_ortho(0.0f, static_cast<float>(src_w), 0.0f,
		 static_cast<float>(src_h), -100.0f, 100.0f);
	obs_source_video_render(target);
	gs_texrender_end(ctx->texrender);

	gs_stage_texture(ctx->stagesurface,
			 gs_texrender_get_texture(ctx->texrender));

	uint8_t *ptr = nullptr;
	uint32_t linesize = 0;
	if (!gs_stagesurface_map(ctx->stagesurface, &ptr, &linesize))
		return;

	std::vector<uint8_t> copy(static_cast<size_t>(vw) * vh * 4);
	for (uint32_t y = 0; y < vh; ++y) {
		memcpy(copy.data() + static_cast<size_t>(y) * vw * 4,
		       ptr + y * linesize, static_cast<size_t>(vw) * 4);
	}
	gs_stagesurface_unmap(ctx->stagesurface);

	launch_vision_job(ctx, std::move(copy), static_cast<int>(vw),
			  static_cast<int>(vh));
}

void draw_landmark_overlay(FilterContext *ctx, float width, float height)
{
	std::vector<Vec2> points;
	{
		std::lock_guard<std::mutex> lock(ctx->landmarks_mutex);
		points = ctx->debug_points;
	}
	if (points.empty())
		return;

	gs_effect_t *solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	if (!solid)
		return;

	gs_eparam_t *color_param = gs_effect_get_param_by_name(solid, "color");
	struct vec4 green;
	vec4_set(&green, 0.15f, 1.0f, 0.35f, 1.0f);
	gs_effect_set_vec4(color_param, &green);

	const float dot = std::max(3.f, std::min(width, height) * 0.0045f);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	gs_matrix_push();

	while (gs_effect_loop(solid, "Solid")) {
		for (const auto &p : points) {
			const float x = p.x * width - dot * 0.5f;
			const float y = p.y * height - dot * 0.5f;
			gs_matrix_push();
			gs_matrix_translate3f(x, y, 0.0f);
			gs_draw_sprite(nullptr, 0, static_cast<uint32_t>(dot),
				       static_cast<uint32_t>(dot));
			gs_matrix_pop();
		}
	}

	gs_matrix_pop();
	gs_blend_state_pop();
}

#endif // __APPLE__

void bind_effect_params(FilterContext *ctx)
{
	ctx->soften_param = gs_effect_get_param_by_name(ctx->effect, "soften");
	ctx->whiten_param = gs_effect_get_param_by_name(ctx->effect, "whiten");
	ctx->blemish_param = gs_effect_get_param_by_name(ctx->effect, "blemish");
	ctx->master_param =
		gs_effect_get_param_by_name(ctx->effect, "master_strength");
	ctx->detail_param =
		gs_effect_get_param_by_name(ctx->effect, "detail_preserve");
	ctx->skin_param =
		gs_effect_get_param_by_name(ctx->effect, "skin_sensitivity");
	ctx->face_param =
		gs_effect_get_param_by_name(ctx->effect, "face_priority");
	ctx->show_mask_param =
		gs_effect_get_param_by_name(ctx->effect, "show_mask");
	ctx->tex_width_param =
		gs_effect_get_param_by_name(ctx->effect, "texture_width");
	ctx->tex_height_param =
		gs_effect_get_param_by_name(ctx->effect, "texture_height");
	ctx->landmark_valid_param =
		gs_effect_get_param_by_name(ctx->effect, "landmark_valid");
	ctx->face_box_param =
		gs_effect_get_param_by_name(ctx->effect, "face_box");
	ctx->left_eye_param =
		gs_effect_get_param_by_name(ctx->effect, "left_eye_roi");
	ctx->right_eye_param =
		gs_effect_get_param_by_name(ctx->effect, "right_eye_roi");
	ctx->mouth_param = gs_effect_get_param_by_name(ctx->effect, "mouth_roi");
	ctx->protect_features_param =
		gs_effect_get_param_by_name(ctx->effect, "protect_features");
	ctx->slim_face_param = gs_effect_get_param_by_name(ctx->effect, "slim_face");
	ctx->big_eye_param = gs_effect_get_param_by_name(ctx->effect, "big_eye");
}

void *filter_create(obs_data_t *settings, obs_source_t *source)
{
	auto *ctx = new (std::nothrow) FilterContext();
	if (!ctx)
		return nullptr;

	ctx->source = source;
	ctx->params = params_from_settings(settings);

	BackendPrefs prefs;
	ctx->pipeline = std::make_unique<BeautyPipeline>(
		BackendFactory::create_preferred(prefs));
	ctx->pipeline->set_params(ctx->params);

	char *effect_path = obs_module_file("beautify.effect");
	obs_enter_graphics();
	ctx->effect = gs_effect_create_from_file(effect_path, nullptr);
	if (ctx->effect)
		bind_effect_params(ctx);
	ctx->texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
	obs_leave_graphics();
	bfree(effect_path);

	if (!ctx->effect) {
		blog(LOG_ERROR, "[beatify] failed to load beautify.effect");
		delete ctx;
		return nullptr;
	}

	blog(LOG_INFO, "[beatify] backend: %s (guided + frequency separation)",
	     ctx->pipeline->backend_summary());
	return ctx;
}

void filter_destroy(void *data)
{
	auto *ctx = static_cast<FilterContext *>(data);
	if (!ctx)
		return;

	ctx->destroyed = true;
	for (int i = 0; i < 50 && ctx->vision_busy.load(); ++i)
		std::this_thread::sleep_for(std::chrono::milliseconds(10));

	destroy_graphics_resources(ctx);
	delete ctx;
}

void filter_update(void *data, obs_data_t *settings)
{
	auto *ctx = static_cast<FilterContext *>(data);
	if (!ctx || !ctx->pipeline)
		return;
	ctx->params = params_from_settings(settings);
	ctx->pipeline->set_params(ctx->params);
}

void filter_defaults(obs_data_t *settings)
{
	obs_data_set_default_bool(settings, "enabled", true);
	obs_data_set_default_double(settings, "master_strength", 1.0);
	obs_data_set_default_double(settings, "soften", 0.60);
	obs_data_set_default_double(settings, "whiten", 0.40);
	obs_data_set_default_double(settings, "blemish", 0.70);
	obs_data_set_default_double(settings, "slim_face", 0.15);
	obs_data_set_default_double(settings, "big_eye", 0.20);
	obs_data_set_default_double(settings, "detail_preserve", 0.42);
	obs_data_set_default_double(settings, "skin_sensitivity", 0.55);
	obs_data_set_default_double(settings, "face_priority", 0.70);
	obs_data_set_default_bool(settings, "show_mask", false);
	obs_data_set_default_bool(settings, "show_landmarks", false);
	obs_data_set_default_bool(settings, "protect_features", true);
	obs_data_set_default_bool(settings, "performance_mode", true);
	obs_data_set_default_int(settings, "detect_interval", 5);
}

obs_properties_t *filter_properties(void *data)
{
	auto *props = obs_properties_create();

	obs_properties_add_bool(props, "enabled", obs_module_text("Enabled"));
	obs_properties_add_bool(props, "show_mask", obs_module_text("ShowMask"));
	obs_properties_add_bool(props, "show_landmarks",
				obs_module_text("ShowLandmarks"));
	obs_properties_add_bool(props, "protect_features",
				obs_module_text("ProtectFeatures"));
	obs_properties_add_float_slider(props, "master_strength",
					obs_module_text("MasterStrength"), 0.0, 1.0,
					0.01);
	obs_properties_add_float_slider(props, "soften", obs_module_text("Soften"), 0.0,
					1.0, 0.01);
	obs_properties_add_float_slider(props, "whiten", obs_module_text("Whiten"), 0.0,
					1.0, 0.01);
	obs_properties_add_float_slider(props, "blemish", obs_module_text("Blemish"), 0.0,
					1.0, 0.01);
	obs_properties_add_float_slider(props, "slim_face", obs_module_text("SlimFace"),
					0.0, 1.0, 0.01);
	obs_properties_add_float_slider(props, "big_eye", obs_module_text("BigEye"), 0.0,
					1.0, 0.01);
	obs_properties_add_float_slider(props, "detail_preserve",
					obs_module_text("DetailPreserve"), 0.0, 1.0,
					0.01);
	obs_properties_add_float_slider(props, "skin_sensitivity",
					obs_module_text("SkinSensitivity"), 0.0, 1.0,
					0.01);
	obs_properties_add_float_slider(props, "face_priority",
					obs_module_text("FacePriority"), 0.0, 1.0,
					0.01);
	obs_properties_add_bool(props, "performance_mode",
				obs_module_text("PerformanceMode"));
	obs_properties_add_int_slider(props, "detect_interval",
				      obs_module_text("DetectInterval"), 1, 15, 1);

	auto *ctx = static_cast<FilterContext *>(data);
	if (ctx && ctx->pipeline) {
		obs_properties_add_text(props, "backend_info",
					ctx->pipeline->backend_summary(),
					OBS_TEXT_INFO);
	}

	return props;
}

void filter_video_tick(void *data, float)
{
	auto *ctx = static_cast<FilterContext *>(data);
	// 启用美颜即跑 Vision（不依赖“显示关键点”），供 ROI 避让使用
	if (!ctx || !ctx->params.enabled)
		return;

	++ctx->tick_counter;
	const int interval = std::max(1, ctx->params.detect_interval_frames);
	if (ctx->tick_counter % interval != 0)
		return;
	if (ctx->vision_busy.load())
		return;

	ctx->capture_requested = true;
}

void filter_video_render(void *data, gs_effect_t *)
{
	auto *ctx = static_cast<FilterContext *>(data);
	if (!ctx || !ctx->effect || !ctx->source) {
		if (ctx && ctx->source)
			obs_source_skip_video_filter(ctx->source);
		return;
	}

	if (!ctx->params.enabled) {
		obs_source_skip_video_filter(ctx->source);
		return;
	}

	if (!ctx->soften_param || !ctx->whiten_param || !ctx->blemish_param ||
	    !ctx->master_param || !ctx->detail_param || !ctx->skin_param ||
	    !ctx->face_param || !ctx->show_mask_param || !ctx->tex_width_param ||
	    !ctx->tex_height_param || !ctx->landmark_valid_param ||
	    !ctx->face_box_param || !ctx->left_eye_param || !ctx->right_eye_param ||
	    !ctx->mouth_param || !ctx->protect_features_param ||
	    !ctx->slim_face_param || !ctx->big_eye_param) {
		blog(LOG_ERROR, "[beatify] effect params missing, skip frame");
		obs_source_skip_video_filter(ctx->source);
		return;
	}

	const enum gs_color_space preferred_spaces[] = {
		GS_CS_SRGB,
		GS_CS_SRGB_16F,
		GS_CS_709_EXTENDED,
	};

	obs_source_t *target = obs_filter_get_target(ctx->source);
	if (!target) {
		obs_source_skip_video_filter(ctx->source);
		return;
	}

	uint32_t bw = obs_source_get_base_width(target);
	uint32_t bh = obs_source_get_base_height(target);
	if (bw == 0 || bh == 0) {
		obs_source_skip_video_filter(ctx->source);
		return;
	}

#if defined(__APPLE__)
	if (ctx->capture_requested.exchange(false))
		try_capture_for_vision(ctx, bw, bh);
#endif

	const enum gs_color_space source_space = obs_source_get_color_space(
		target, OBS_COUNTOF(preferred_spaces), preferred_spaces);

	if (source_space == GS_CS_709_EXTENDED) {
		obs_source_skip_video_filter(ctx->source);
		return;
	}

	const enum gs_color_format format =
		gs_get_format_from_space(source_space);

	if (!obs_source_process_filter_begin_with_color_space(
		    ctx->source, format, source_space, OBS_ALLOW_DIRECT_RENDERING)) {
		return;
	}

	const float width = static_cast<float>(bw);
	const float height = static_cast<float>(bh);

	LandmarkRoiUniforms roi;
	{
		std::lock_guard<std::mutex> lock(ctx->landmarks_mutex);
		roi = ctx->roi_uniforms;
	}

	gs_effect_set_float(ctx->soften_param, ctx->params.soften);
	gs_effect_set_float(ctx->whiten_param, ctx->params.whiten);
	gs_effect_set_float(ctx->blemish_param, ctx->params.blemish);
	gs_effect_set_float(ctx->master_param, ctx->params.master_strength);
	gs_effect_set_float(ctx->detail_param, ctx->params.detail_preserve);
	gs_effect_set_float(ctx->skin_param, ctx->params.skin_sensitivity);
	gs_effect_set_float(ctx->face_param, ctx->params.face_priority);
	gs_effect_set_float(ctx->show_mask_param, ctx->params.show_mask ? 1.f : 0.f);
	gs_effect_set_float(ctx->tex_width_param, width);
	gs_effect_set_float(ctx->tex_height_param, height);
	gs_effect_set_float(ctx->landmark_valid_param, roi.valid ? 1.f : 0.f);
	gs_effect_set_float(ctx->protect_features_param,
			    ctx->params.protect_features ? 1.f : 0.f);
	gs_effect_set_float(ctx->slim_face_param, ctx->params.slim_face);
	gs_effect_set_float(ctx->big_eye_param, ctx->params.big_eye);
	set_vec4_param(ctx->face_box_param, roi.face_box[0], roi.face_box[1],
		       roi.face_box[2], roi.face_box[3]);
	set_vec4_param(ctx->left_eye_param, roi.left_eye[0], roi.left_eye[1],
		       roi.left_eye[2], roi.left_eye[3]);
	set_vec4_param(ctx->right_eye_param, roi.right_eye[0], roi.right_eye[1],
		       roi.right_eye[2], roi.right_eye[3]);
	set_vec4_param(ctx->mouth_param, roi.mouth[0], roi.mouth[1], roi.mouth[2],
		       roi.mouth[3]);

	gs_blend_state_push();
	gs_blend_function(GS_BLEND_ONE, GS_BLEND_INVSRCALPHA);
	obs_source_process_filter_end(ctx->source, ctx->effect, 0, 0);
	gs_blend_state_pop();

#if defined(__APPLE__)
	if (ctx->params.show_landmarks)
		draw_landmark_overlay(ctx, width, height);
#endif
}

enum gs_color_space filter_get_color_space(void *data, size_t count,
					   const enum gs_color_space *preferred_spaces)
{
	UNUSED_PARAMETER(count);
	UNUSED_PARAMETER(preferred_spaces);

	auto *ctx = static_cast<FilterContext *>(data);
	const enum gs_color_space potential_spaces[] = {
		GS_CS_SRGB,
		GS_CS_SRGB_16F,
		GS_CS_709_EXTENDED,
	};

	return obs_source_get_color_space(obs_filter_get_target(ctx->source),
					  OBS_COUNTOF(potential_spaces),
					  potential_spaces);
}

} // namespace

void register_filter()
{
	obs_source_info info = {};
	info.id = "beatify_filter";
	info.type = OBS_SOURCE_TYPE_FILTER;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB;
	info.get_name = filter_get_name;
	info.create = filter_create;
	info.destroy = filter_destroy;
	info.update = filter_update;
	info.get_defaults = filter_defaults;
	info.get_properties = filter_properties;
	info.video_tick = filter_video_tick;
	info.video_render = filter_video_render;
	info.video_get_color_space = filter_get_color_space;

	obs_register_source(&info);
}

} // namespace beatify::obs_adapter
