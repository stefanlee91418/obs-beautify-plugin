/**
 * @file beatify-filter.cpp
 * @brief OBS 滤镜：局部美颜 + Vision 五官 ROI 避让。
 */

#include "obs/beatify-filter.hpp"

#include "api/backend_factory.hpp"

#if defined(__APPLE__)
#include "backends/metal/vision_landmarks.hpp"
#include "backends/onnx/bisenet_parser.hpp"
#endif

#include <graphics/matrix4.h>
#include <graphics/vec4.h>

#include <algorithm>
#include <chrono>
#include <cmath>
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
	p.use_parsing = obs_data_get_bool(settings, "use_parsing");
	p.parsing_strength =
		static_cast<float>(obs_data_get_double(settings, "parsing_strength"));
	p.slim_face = static_cast<float>(obs_data_get_double(settings, "slim_face"));
	p.big_eye = static_cast<float>(obs_data_get_double(settings, "big_eye"));
	p.chin = static_cast<float>(obs_data_get_double(settings, "chin"));
	p.landmark_smooth =
		static_cast<float>(obs_data_get_double(settings, "landmark_smooth"));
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
	if (ctx->parsing_texture) {
		gs_texture_destroy(ctx->parsing_texture);
		ctx->parsing_texture = nullptr;
	}
	if (ctx->texrender) {
		gs_texrender_destroy(ctx->texrender);
		ctx->texrender = nullptr;
	}
	obs_leave_graphics();

	ctx->soften_param = nullptr;
	ctx->whiten_param = nullptr;
	ctx->blemish_param = nullptr;
	ctx->parsing_strength_param = nullptr;
	ctx->parsing_valid_param = nullptr;
	ctx->parsing_box_param = nullptr;
	ctx->parsing_mask_param = nullptr;
	ctx->contour_protect_param = nullptr;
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
	fill_part(roi.chin, face.chin);
	fill_part(roi.left_cheek, face.left_cheek);
	fill_part(roi.right_cheek, face.right_cheek);
}

void smooth_vec4(float *dst, const float *src, float a)
{
	for (int i = 0; i < 4; ++i)
		dst[i] = dst[i] * (1.f - a) + src[i] * a;
}

void smooth_roi_toward(LandmarkRoiUniforms &state, const LandmarkRoiUniforms &raw,
		       float smooth)
{
	// smooth∈[0,1]：越大越稳；映射成对新帧的采纳率 a
	const float a = std::clamp(1.f - smooth * 0.85f, 0.12f, 1.f);
	if (!raw.valid)
		return;
	if (!state.valid) {
		state = raw;
		return;
	}
	smooth_vec4(state.face_box, raw.face_box, a);
	smooth_vec4(state.left_eye, raw.left_eye, a);
	smooth_vec4(state.right_eye, raw.right_eye, a);
	smooth_vec4(state.mouth, raw.mouth, a);
	smooth_vec4(state.chin, raw.chin, a);
	smooth_vec4(state.left_cheek, raw.left_cheek, a);
	smooth_vec4(state.right_cheek, raw.right_cheek, a);
	state.valid = true;
}

void smooth_points(std::vector<Vec2> &state, const std::vector<Vec2> &raw,
		   float smooth)
{
	const float a = std::clamp(1.f - smooth * 0.85f, 0.12f, 1.f);
	if (raw.empty())
		return;
	if (state.size() != raw.size()) {
		state = raw;
		return;
	}
	for (size_t i = 0; i < raw.size(); ++i) {
		state[i].x = state[i].x * (1.f - a) + raw[i].x * a;
		state[i].y = state[i].y * (1.f - a) + raw[i].y * a;
	}
}

#if defined(__APPLE__)

beatify::onnx::BisenetParser &shared_bisenet()
{
	static beatify::onnx::BisenetParser parser;
	return parser;
}

bool ensure_bisenet_loaded()
{
	auto &parser = shared_bisenet();
	if (parser.ready())
		return true;

	char *path = obs_module_file("models/bisenet_resnet18.onnx");
	std::string model_path = path ? path : "";
	bfree(path);
	if (model_path.empty()) {
		blog(LOG_ERROR,
		     "[beatify] BiSeNet model not found in plugin bundle");
		return false;
	}

	std::string err;
	if (!parser.load(model_path, &err)) {
		blog(LOG_ERROR, "[beatify] BiSeNet load failed: %s (%s)",
		     err.c_str(), model_path.c_str());
		return false;
	}
	blog(LOG_INFO, "[beatify] BiSeNet ResNet18 loaded: %s",
	     model_path.c_str());
	return true;
}

void crop_face_bgra(const uint8_t *src, int sw, int sh, int stride,
		    const Rect2f &box, float pad, std::vector<uint8_t> &out,
		    int &ow, int &oh, float out_box[4])
{
	float x = box.x - box.w * pad;
	float y = box.y - box.h * pad;
	float w = box.w * (1.f + pad * 2.f);
	float h = box.h * (1.f + pad * 2.f);
	x = std::clamp(x, 0.f, 0.98f);
	y = std::clamp(y, 0.f, 0.98f);
	w = std::clamp(w, 0.02f, 1.f - x);
	h = std::clamp(h, 0.02f, 1.f - y);
	out_box[0] = x;
	out_box[1] = y;
	out_box[2] = w;
	out_box[3] = h;

	const int x0 = std::clamp(static_cast<int>(x * sw), 0, sw - 1);
	const int y0 = std::clamp(static_cast<int>(y * sh), 0, sh - 1);
	const int x1 = std::clamp(static_cast<int>((x + w) * sw), x0 + 1, sw);
	const int y1 = std::clamp(static_cast<int>((y + h) * sh), y0 + 1, sh);
	ow = x1 - x0;
	oh = y1 - y0;
	out.resize(static_cast<size_t>(ow) * oh * 4);
	for (int row = 0; row < oh; ++row) {
		memcpy(out.data() + static_cast<size_t>(row) * ow * 4,
		       src + (y0 + row) * stride + x0 * 4,
		       static_cast<size_t>(ow) * 4);
	}
}

bool point_in_poly(float x, float y, const std::vector<Vec2> &poly)
{
	const size_t n = poly.size();
	if (n < 3)
		return false;
	bool inside = false;
	for (size_t i = 0, j = n - 1; i < n; j = i++) {
		const float yi = poly[i].y, yj = poly[j].y;
		const float xi = poly[i].x, xj = poly[j].x;
		const bool cross = ((yi > y) != (yj > y)) &&
				   (x < (xj - xi) * (y - yi) /
						   ((yj - yi) + 1e-8f) +
					   xi);
		if (cross)
			inside = !inside;
	}
	return inside;
}

/** 绕质心外扩，给眼/唇留一点安全边。 */
std::vector<Vec2> inflate_poly(const std::vector<Vec2> &poly, float scale)
{
	if (poly.size() < 3)
		return poly;
	float cx = 0.f, cy = 0.f;
	for (const auto &p : poly) {
		cx += p.x;
		cy += p.y;
	}
	cx /= static_cast<float>(poly.size());
	cy /= static_cast<float>(poly.size());
	std::vector<Vec2> out;
	out.reserve(poly.size());
	for (const auto &p : poly)
		out.push_back({cx + (p.x - cx) * scale, cy + (p.y - cy) * scale});
	return out;
}

void to_local_poly(const std::vector<Vec2> &img_uv, const float box[4], int w,
		   int h, float inflate, std::vector<Vec2> &local)
{
	local.clear();
	if (img_uv.size() < 3 || box[2] < 1e-5f || box[3] < 1e-5f)
		return;
	auto inflated = inflate_poly(img_uv, inflate);
	local.reserve(inflated.size());
	for (const auto &p : inflated) {
		local.push_back({(p.x - box[0]) / box[2] * static_cast<float>(w),
				 (p.y - box[1]) / box[3] *
					 static_cast<float>(h)});
	}
}

/**
 * 把眼/眉/嘴轮廓烧进 BGRA 的 B 通道；轮廓内清掉 R/G，避免磨皮盖住五官。
 * 外圈 2px 羽化，减少锯齿硬边。
 */
void paint_feature_protect(std::vector<uint8_t> &bgra, int w, int h,
			   const float box[4], const FaceLandmarks &face)
{
	if (bgra.size() < static_cast<size_t>(w) * h * 4 || w < 8 || h < 8)
		return;

	std::vector<std::vector<Vec2>> polys;
	std::vector<Vec2> local;
	const struct {
		const std::vector<Vec2> *src;
		float inflate;
	} parts[] = {
		{&face.left_eye_contour, 1.14f},
		{&face.right_eye_contour, 1.14f},
		{&face.mouth_contour, 1.10f},
		{&face.left_brow_contour, 1.20f},
		{&face.right_brow_contour, 1.20f},
	};
	for (const auto &part : parts) {
		to_local_poly(*part.src, box, w, h, part.inflate, local);
		if (local.size() >= 3)
			polys.push_back(local);
	}
	if (polys.empty())
		return;

	std::vector<uint8_t> hard(static_cast<size_t>(w) * h, 0);
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			const float fx = static_cast<float>(x) + 0.5f;
			const float fy = static_cast<float>(y) + 0.5f;
			for (const auto &poly : polys) {
				if (point_in_poly(fx, fy, poly)) {
					hard[static_cast<size_t>(y) * w + x] =
						255;
					break;
				}
			}
		}
	}

	// 2px 最大邻域羽化
	for (int y = 0; y < h; ++y) {
		for (int x = 0; x < w; ++x) {
			uint8_t best = hard[static_cast<size_t>(y) * w + x];
			if (best < 255) {
				for (int dy = -2; dy <= 2; ++dy) {
					for (int dx = -2; dx <= 2; ++dx) {
						const int nx = x + dx;
						const int ny = y + dy;
						if (nx < 0 || ny < 0 || nx >= w ||
						    ny >= h)
							continue;
						if (!hard[static_cast<size_t>(ny) *
								  w +
							  nx])
							continue;
						const float dist =
							std::sqrt(static_cast<float>(
								dx * dx + dy * dy));
						const uint8_t soft = static_cast<
							uint8_t>(std::clamp(
							255.f * (1.f - dist / 2.5f),
							0.f, 255.f));
						best = std::max(best, soft);
					}
				}
			}
			if (best == 0)
				continue;
			uint8_t *p =
				bgra.data() +
				(static_cast<size_t>(y) * w + x) * 4;
			// GS_BGRA: B=protect G=whiten R=soften
			const float t = best / 255.f;
			p[0] = std::max(p[0], best);
			p[1] = static_cast<uint8_t>(p[1] * (1.f - t));
			p[2] = static_cast<uint8_t>(p[2] * (1.f - t));
			p[3] = 255;
		}
	}
}

void make_empty_parts_mask(std::vector<uint8_t> &bgra, int w, int h)
{
	bgra.assign(static_cast<size_t>(w) * h * 4, 0);
	for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i)
		bgra[i * 4 + 3] = 255;
}

void face_crop_size(const float box[4], int frame_w, int frame_h, int &ow,
		    int &oh)
{
	ow = std::clamp(static_cast<int>(box[2] * frame_w), 64, 384);
	oh = std::clamp(static_cast<int>(box[3] * frame_h), 64, 384);
	// 保持大致比例
	const float aspect = box[2] / std::max(box[3], 1e-5f);
	if (ow / static_cast<float>(oh) > aspect * 1.15f)
		ow = std::max(64, static_cast<int>(oh * aspect));
	else if (oh / static_cast<float>(ow) > (1.f / aspect) * 1.15f)
		oh = std::max(64, static_cast<int>(ow / aspect));
}

void launch_vision_job(FilterContext *ctx, std::vector<uint8_t> pixels, int w,
		       int h)
{
	ctx->vision_busy = true;
	const bool want_parsing = ctx->params.use_parsing;
	const float smooth = ctx->params.landmark_smooth;
	std::thread([ctx, buf = std::move(pixels), w, h, want_parsing,
		     smooth]() mutable {
		auto faces = beatify::vision::detect_landmarks_bgra(
			buf.data(), w, h, w * 4);

		if (!ctx->destroyed.load()) {
			FaceLandmarks best_face;
			bool have_best = false;
			LandmarkRoiUniforms raw_roi;
			std::vector<Vec2> raw_points;
			{
				std::lock_guard<std::mutex> lock(
					ctx->landmarks_mutex);
				ctx->landmarks = std::move(faces);

				const FaceLandmarks *best = nullptr;
				float best_area = 0.f;
				for (const auto &face : ctx->landmarks) {
					for (const auto &pt : face.points)
						raw_points.push_back(pt);
					const float area =
						face.bbox.w * face.bbox.h;
					if (area > best_area) {
						best_area = area;
						best = &face;
					}
				}

				if (best) {
					fill_roi_from_face(*best, raw_roi);
					best_face = *best;
					have_best = true;
					smooth_roi_toward(ctx->roi_uniforms,
							  raw_roi, smooth);
					smooth_points(ctx->debug_points,
						      raw_points, smooth);
				} else {
					ctx->roi_uniforms.valid = false;
					ctx->debug_points.clear();
				}

				blog(LOG_DEBUG,
				     "[beatify] Vision faces=%zu points=%zu",
				     ctx->landmarks.size(),
				     ctx->debug_points.size());
			}

			if (have_best) {
				float box[4] = {};
				std::vector<uint8_t> parts_bgra;
				int mw = 0, mh = 0;
				bool have_skin = false;

				if (want_parsing && ensure_bisenet_loaded()) {
					std::vector<uint8_t> crop;
					int cw = 0, ch = 0;
					crop_face_bgra(buf.data(), w, h, w * 4,
						       best_face.bbox, 0.22f,
						       crop, cw, ch, box);
					auto result =
						shared_bisenet().parse_parts_bgra(
							crop.data(), cw, ch,
							cw * 4);
					if (result.ok) {
						parts_bgra =
							std::move(result.bgra);
						mw = result.width;
						mh = result.height;
						have_skin = true;
					} else {
						blog(LOG_WARNING,
						     "[beatify] BiSeNet infer failed: %s",
						     result.error.c_str());
					}
				}

				if (!have_skin) {
					// 仅轮廓保护区：按脸框估算 crop box
					float x = best_face.bbox.x -
						  best_face.bbox.w * 0.22f;
					float y = best_face.bbox.y -
						  best_face.bbox.h * 0.22f;
					float bw = best_face.bbox.w * 1.44f;
					float bh = best_face.bbox.h * 1.44f;
					x = std::clamp(x, 0.f, 0.98f);
					y = std::clamp(y, 0.f, 0.98f);
					bw = std::clamp(bw, 0.02f, 1.f - x);
					bh = std::clamp(bh, 0.02f, 1.f - y);
					box[0] = x;
					box[1] = y;
					box[2] = bw;
					box[3] = bh;
					face_crop_size(box, w, h, mw, mh);
					make_empty_parts_mask(parts_bgra, mw, mh);
				}

				// 五官保护改走 Vision 轮廓，清掉 BiSeNet 粗块 B 通道
				for (size_t i = 0;
				     i + 3 < parts_bgra.size(); i += 4)
					parts_bgra[i] = 0;

				paint_feature_protect(parts_bgra, mw, mh, box,
						      best_face);
				const bool has_contour =
					best_face.left_eye_contour.size() >= 3 ||
					best_face.right_eye_contour.size() >= 3 ||
					best_face.mouth_contour.size() >= 3;

				std::lock_guard<std::mutex> plock(
					ctx->parsing_mutex);
				ctx->parsing_bgra = std::move(parts_bgra);
				ctx->parsing_w = mw;
				ctx->parsing_h = mh;
				ctx->parsing_box[0] = box[0];
				ctx->parsing_box[1] = box[1];
				ctx->parsing_box[2] = box[2];
				ctx->parsing_box[3] = box[3];
				ctx->parsing_has_frame = true;
				ctx->contour_protect_ready = has_contour;
				ctx->parsing_pending_upload = true;
			}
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
	const uint32_t max_w = ctx->params.use_parsing ? 768u : 640u;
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
	ctx->parsing_strength_param =
		gs_effect_get_param_by_name(ctx->effect, "parsing_strength");
	ctx->parsing_valid_param =
		gs_effect_get_param_by_name(ctx->effect, "parsing_valid");
	ctx->parsing_box_param =
		gs_effect_get_param_by_name(ctx->effect, "parsing_face_box");
	ctx->parsing_mask_param =
		gs_effect_get_param_by_name(ctx->effect, "parsing_mask");
	ctx->contour_protect_param =
		gs_effect_get_param_by_name(ctx->effect, "contour_protect_valid");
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
	ctx->chin_param = gs_effect_get_param_by_name(ctx->effect, "chin");
	ctx->chin_roi_param = gs_effect_get_param_by_name(ctx->effect, "chin_roi");
	ctx->left_cheek_param =
		gs_effect_get_param_by_name(ctx->effect, "left_cheek_roi");
	ctx->right_cheek_param =
		gs_effect_get_param_by_name(ctx->effect, "right_cheek_roi");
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

	blog(LOG_INFO, "[beatify] backend: %s (parsing + mesh warp)",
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
	obs_data_set_default_double(settings, "soften", 0.45);
	obs_data_set_default_double(settings, "whiten", 0.22);
	obs_data_set_default_double(settings, "blemish", 0.70);
	obs_data_set_default_bool(settings, "use_parsing", true);
	obs_data_set_default_double(settings, "parsing_strength", 0.90);
	obs_data_set_default_double(settings, "slim_face", 0.15);
	obs_data_set_default_double(settings, "big_eye", 0.20);
	obs_data_set_default_double(settings, "chin", 0.12);
	obs_data_set_default_double(settings, "landmark_smooth", 0.55);
	obs_data_set_default_double(settings, "detail_preserve", 0.58);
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
	obs_properties_add_bool(props, "use_parsing",
				obs_module_text("UseParsing"));
	obs_properties_add_float_slider(props, "parsing_strength",
					obs_module_text("ParsingStrength"), 0.0, 1.0,
					0.01);
	obs_properties_add_float_slider(props, "slim_face", obs_module_text("SlimFace"),
					0.0, 1.0, 0.01);
	obs_properties_add_float_slider(props, "big_eye", obs_module_text("BigEye"), 0.0,
					1.0, 0.01);
	obs_properties_add_float_slider(props, "chin", obs_module_text("Chin"), 0.0, 1.0,
					0.01);
	obs_properties_add_float_slider(props, "landmark_smooth",
					obs_module_text("LandmarkSmooth"), 0.0, 1.0,
					0.01);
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
	    !ctx->parsing_strength_param || !ctx->parsing_valid_param ||
	    !ctx->parsing_box_param || !ctx->parsing_mask_param ||
	    !ctx->contour_protect_param || !ctx->master_param ||
	    !ctx->detail_param || !ctx->skin_param ||
	    !ctx->face_param || !ctx->show_mask_param || !ctx->tex_width_param ||
	    !ctx->tex_height_param || !ctx->landmark_valid_param ||
	    !ctx->face_box_param || !ctx->left_eye_param || !ctx->right_eye_param ||
	    !ctx->mouth_param || !ctx->protect_features_param ||
	    !ctx->slim_face_param || !ctx->big_eye_param || !ctx->chin_param ||
	    !ctx->chin_roi_param || !ctx->left_cheek_param ||
	    !ctx->right_cheek_param) {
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

#if defined(__APPLE__)
	// 上传 BiSeNet 皮肤 mask
	{
		std::vector<uint8_t> upload;
		int mw = 0, mh = 0;
		float pbox[4] = {};
		bool do_upload = false;
		bool has_parsing = false;
		bool contour_ready = false;
		{
			std::lock_guard<std::mutex> lock(ctx->parsing_mutex);
			has_parsing = ctx->parsing_has_frame;
			contour_ready = ctx->contour_protect_ready;
			pbox[0] = ctx->parsing_box[0];
			pbox[1] = ctx->parsing_box[1];
			pbox[2] = ctx->parsing_box[2];
			pbox[3] = ctx->parsing_box[3];
			if (ctx->parsing_pending_upload &&
			    !ctx->parsing_bgra.empty()) {
				upload = ctx->parsing_bgra;
				mw = ctx->parsing_w;
				mh = ctx->parsing_h;
				ctx->parsing_pending_upload = false;
				do_upload = true;
			}
		}
		if (do_upload && mw > 0 && mh > 0) {
			if (!ctx->parsing_texture ||
			    gs_texture_get_width(ctx->parsing_texture) !=
				    static_cast<uint32_t>(mw) ||
			    gs_texture_get_height(ctx->parsing_texture) !=
				    static_cast<uint32_t>(mh)) {
				if (ctx->parsing_texture)
					gs_texture_destroy(ctx->parsing_texture);
				ctx->parsing_texture = gs_texture_create(
					mw, mh, GS_BGRA, 1, nullptr, GS_DYNAMIC);
			}
			if (ctx->parsing_texture) {
				gs_texture_set_image(ctx->parsing_texture,
						     upload.data(), mw * 4,
						     false);
			}
		}

		const bool tex_ok = has_parsing && ctx->parsing_texture;
		const float pstr =
			(ctx->params.use_parsing && tex_ok)
				? ctx->params.parsing_strength
				: 0.f;
		const float contour_v =
			(tex_ok && contour_ready) ? 1.f : 0.f;
		gs_effect_set_float(ctx->parsing_strength_param, pstr);
		gs_effect_set_float(ctx->parsing_valid_param,
				    pstr > 0.001f ? 1.f : 0.f);
		gs_effect_set_float(ctx->contour_protect_param, contour_v);
		set_vec4_param(ctx->parsing_box_param, pbox[0], pbox[1], pbox[2],
			       pbox[3]);
		if (ctx->parsing_texture)
			gs_effect_set_texture(ctx->parsing_mask_param,
					      ctx->parsing_texture);
	}
#else
	gs_effect_set_float(ctx->parsing_strength_param, 0.f);
	gs_effect_set_float(ctx->parsing_valid_param, 0.f);
	gs_effect_set_float(ctx->contour_protect_param, 0.f);
	set_vec4_param(ctx->parsing_box_param, 0.f, 0.f, 0.f, 0.f);
#endif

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
	gs_effect_set_float(ctx->chin_param, ctx->params.chin);
	set_vec4_param(ctx->face_box_param, roi.face_box[0], roi.face_box[1],
		       roi.face_box[2], roi.face_box[3]);
	set_vec4_param(ctx->left_eye_param, roi.left_eye[0], roi.left_eye[1],
		       roi.left_eye[2], roi.left_eye[3]);
	set_vec4_param(ctx->right_eye_param, roi.right_eye[0], roi.right_eye[1],
		       roi.right_eye[2], roi.right_eye[3]);
	set_vec4_param(ctx->mouth_param, roi.mouth[0], roi.mouth[1], roi.mouth[2],
		       roi.mouth[3]);
	set_vec4_param(ctx->chin_roi_param, roi.chin[0], roi.chin[1], roi.chin[2],
		       roi.chin[3]);
	set_vec4_param(ctx->left_cheek_param, roi.left_cheek[0], roi.left_cheek[1],
		       roi.left_cheek[2], roi.left_cheek[3]);
	set_vec4_param(ctx->right_cheek_param, roi.right_cheek[0],
		       roi.right_cheek[1], roi.right_cheek[2], roi.right_cheek[3]);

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
