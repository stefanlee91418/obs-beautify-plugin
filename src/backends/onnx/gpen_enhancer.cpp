/**
 * @file gpen_enhancer.cpp
 * @brief GPEN-BFR-256 ONNX 推理（CoreML EP优先，失败回落 CPU）。
 */

#include "backends/onnx/gpen_enhancer.hpp"

#include <onnxruntime_cxx_api.h>

#ifdef __APPLE__
#include <coreml_provider_factory.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

namespace beatify::onnx {
namespace {

constexpr int kSize = 256;

inline int clampi(int v, int lo, int hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

void sample_bgra(const uint8_t *src, int sw, int sh, int stride, float x,
		 float y, float &r, float &g, float &b)
{
	const float fx = std::clamp(x, 0.f, static_cast<float>(sw - 1));
	const float fy = std::clamp(y, 0.f, static_cast<float>(sh - 1));
	const int x0 = static_cast<int>(fx);
	const int y0 = static_cast<int>(fy);
	const int x1 = clampi(x0 + 1, 0, sw - 1);
	const int y1 = clampi(y0 + 1, 0, sh - 1);
	const float tx = fx - static_cast<float>(x0);
	const float ty = fy - static_cast<float>(y0);

	auto pix = [&](int px, int py) -> const uint8_t * {
		return src + py * stride + px * 4;
	};

	const uint8_t *p00 = pix(x0, y0);
	const uint8_t *p10 = pix(x1, y0);
	const uint8_t *p01 = pix(x0, y1);
	const uint8_t *p11 = pix(x1, y1);

	auto lerp4 = [&](int c) {
		const float a = p00[c] * (1.f - tx) + p10[c] * tx;
		const float b2 = p01[c] * (1.f - tx) + p11[c] * tx;
		return a * (1.f - ty) + b2 * ty;
	};

	b = lerp4(0);
	g = lerp4(1);
	r = lerp4(2);
}

void bgra_to_nchw_minus1_1(const uint8_t *src, int sw, int sh, int stride,
			   float *dst)
{
	const float sx = static_cast<float>(sw) / static_cast<float>(kSize);
	const float sy = static_cast<float>(sh) / static_cast<float>(kSize);
	float *plane_r = dst;
	float *plane_g = dst + kSize * kSize;
	float *plane_b = dst + 2 * kSize * kSize;

	for (int y = 0; y < kSize; ++y) {
		for (int x = 0; x < kSize; ++x) {
			float r, g, b;
			sample_bgra(src, sw, sh, stride,
				    (static_cast<float>(x) + 0.5f) * sx - 0.5f,
				    (static_cast<float>(y) + 0.5f) * sy - 0.5f, r,
				    g, b);
			const int i = y * kSize + x;
			plane_r[i] = r / 255.f * 2.f - 1.f;
			plane_g[i] = g / 255.f * 2.f - 1.f;
			plane_b[i] = b / 255.f * 2.f - 1.f;
		}
	}
}

void nchw_to_bgra(const float *src, std::vector<uint8_t> &out)
{
	out.resize(static_cast<size_t>(kSize) * kSize * 4);
	const float *plane_r = src;
	const float *plane_g = src + kSize * kSize;
	const float *plane_b = src + 2 * kSize * kSize;

	for (int y = 0; y < kSize; ++y) {
		for (int x = 0; x < kSize; ++x) {
			const int i = y * kSize + x;
			auto to_u8 = [](float v) {
				v = (v + 1.f) * 0.5f * 255.f;
				v = std::clamp(v, 0.f, 255.f);
				return static_cast<uint8_t>(v + 0.5f);
			};
			uint8_t *p = out.data() + static_cast<size_t>(i) * 4;
			p[0] = to_u8(plane_b[i]);
			p[1] = to_u8(plane_g[i]);
			p[2] = to_u8(plane_r[i]);
			p[3] = 255;
		}
	}
}

} // namespace

struct GpenEnhancer::Impl {
	Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "beatify_gpen"};
	Ort::SessionOptions options;
	std::unique_ptr<Ort::Session> session;
	std::string input_name;
	std::string output_name;
	mutable std::mutex mutex;
};

GpenEnhancer::GpenEnhancer() : impl_(new Impl) {}

GpenEnhancer::~GpenEnhancer()
{
	delete impl_;
	impl_ = nullptr;
}

bool GpenEnhancer::load(const std::string &model_path, std::string *error)
{
	if (!impl_)
		return false;
	if (ready_)
		return true;

	std::lock_guard<std::mutex> lock(impl_->mutex);
	if (ready_)
		return true;

	try {
		impl_->options.SetGraphOptimizationLevel(
			GraphOptimizationLevel::ORT_ENABLE_ALL);
		impl_->options.SetIntraOpNumThreads(2);

#ifdef __APPLE__
		Ort::ThrowOnError(OrtSessionOptionsAppendExecutionProvider_CoreML(
			impl_->options, 0));
#endif

		impl_->session = std::make_unique<Ort::Session>(
			impl_->env, model_path.c_str(), impl_->options);

		Ort::AllocatorWithDefaultOptions allocator;
		{
			auto name = impl_->session->GetInputNameAllocated(0, allocator);
			impl_->input_name = name.get();
		}
		{
			auto name = impl_->session->GetOutputNameAllocated(0, allocator);
			impl_->output_name = name.get();
		}

		// warmup
		std::vector<float> zeros(static_cast<size_t>(3 * kSize * kSize),
					 0.f);
		const int64_t shape[4] = {1, 3, kSize, kSize};
		Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(
			OrtArenaAllocator, OrtMemTypeDefault);
		Ort::Value input = Ort::Value::CreateTensor<float>(
			mem, zeros.data(), zeros.size(), shape, 4);
		const char *in_names[] = {impl_->input_name.c_str()};
		const char *out_names[] = {impl_->output_name.c_str()};
		auto outputs = impl_->session->Run(
			Ort::RunOptions{nullptr}, in_names, &input, 1, out_names,
			1);
		(void)outputs;

		ready_ = true;
		return true;
	} catch (const Ort::Exception &ex) {
		if (error)
			*error = ex.what();
		ready_ = false;
		impl_->session.reset();
		return false;
	} catch (const std::exception &ex) {
		if (error)
			*error = ex.what();
		ready_ = false;
		impl_->session.reset();
		return false;
	}
}

GpenResult GpenEnhancer::enhance_bgra(const uint8_t *bgra, int width, int height,
				      int stride) const
{
	GpenResult out;
	if (!ready_ || !impl_ || !impl_->session || !bgra || width < 8 ||
	    height < 8 || stride < width * 4) {
		out.error = "GPEN not ready or bad input";
		return out;
	}

	try {
		std::vector<float> input_buf(static_cast<size_t>(3 * kSize * kSize));
		bgra_to_nchw_minus1_1(bgra, width, height, stride,
				     input_buf.data());

		const int64_t shape[4] = {1, 3, kSize, kSize};
		Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(
			OrtArenaAllocator, OrtMemTypeDefault);
		Ort::Value input = Ort::Value::CreateTensor<float>(
			mem, input_buf.data(), input_buf.size(), shape, 4);

		const char *in_names[] = {impl_->input_name.c_str()};
		const char *out_names[] = {impl_->output_name.c_str()};

		std::lock_guard<std::mutex> lock(impl_->mutex);
		auto outputs = impl_->session->Run(Ort::RunOptions{nullptr},
						   in_names, &input, 1,
						   out_names, 1);
		float *data = outputs[0].GetTensorMutableData<float>();
		nchw_to_bgra(data, out.bgra);
		out.width = kSize;
		out.height = kSize;
		out.ok = true;
	} catch (const Ort::Exception &ex) {
		out.error = ex.what();
	} catch (const std::exception &ex) {
		out.error = ex.what();
	}
	return out;
}

std::string find_gpen_model_path()
{
	const char *candidates[] = {
		"models/GPEN-BFR-256.onnx",
		"../Resources/models/GPEN-BFR-256.onnx",
		"data/models/GPEN-BFR-256.onnx",
	};
	for (const char *rel : candidates) {
		// 由调用方优先用 obs_module_file；此处仅返回相对名作兜底提示
		(void)rel;
	}
	return "models/GPEN-BFR-256.onnx";
}

} // namespace beatify::onnx
