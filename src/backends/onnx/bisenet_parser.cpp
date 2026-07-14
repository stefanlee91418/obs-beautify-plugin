/**
 * @file bisenet_parser.cpp
 * @brief BiSeNet → 分区 BGRA mask。
 */

#include "backends/onnx/bisenet_parser.hpp"

#include <onnxruntime_cxx_api.h>

#ifdef __APPLE__
#include <coreml_provider_factory.h>
#endif

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <vector>

namespace beatify::onnx {
namespace {

constexpr int kSize = 512;

constexpr int kSkin = 1;
constexpr int kLBrow = 2;
constexpr int kRBrow = 3;
constexpr int kLEye = 4;
constexpr int kREye = 5;
constexpr int kNose = 10;
constexpr int kMouth = 11;
constexpr int kULip = 12;
constexpr int kLLip = 13;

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
	auto ch = [&](int c) {
		const float a = p00[c] * (1.f - tx) + p10[c] * tx;
		const float b2 = p01[c] * (1.f - tx) + p11[c] * tx;
		return a * (1.f - ty) + b2 * ty;
	};
	b = ch(0);
	g = ch(1);
	r = ch(2);
}

void preprocess_imagenet(const uint8_t *bgra, int w, int h, int stride,
			 float *dst)
{
	static const float mean[3] = {0.485f, 0.456f, 0.406f};
	static const float stdv[3] = {0.229f, 0.224f, 0.225f};
	const float sx = static_cast<float>(w) / static_cast<float>(kSize);
	const float sy = static_cast<float>(h) / static_cast<float>(kSize);
	float *pr = dst;
	float *pg = dst + kSize * kSize;
	float *pb = dst + 2 * kSize * kSize;

	for (int y = 0; y < kSize; ++y) {
		for (int x = 0; x < kSize; ++x) {
			float r, g, b;
			sample_bgra(bgra, w, h, stride,
				    (x + 0.5f) * sx - 0.5f,
				    (y + 0.5f) * sy - 0.5f, r, g, b);
			r /= 255.f;
			g /= 255.f;
			b /= 255.f;
			const int i = y * kSize + x;
			pr[i] = (r - mean[0]) / stdv[0];
			pg[i] = (g - mean[1]) / stdv[1];
			pb[i] = (b - mean[2]) / stdv[2];
		}
	}
}

void logits_to_parts_bgra(const float *data, const std::vector<int64_t> &shape,
			  std::vector<uint8_t> &bgra, int &out_w, int &out_h)
{
	int C = 19, H = kSize, W = kSize;
	if (shape.size() == 4) {
		C = static_cast<int>(shape[1]);
		H = static_cast<int>(shape[2]);
		W = static_cast<int>(shape[3]);
	} else if (shape.size() == 3) {
		C = static_cast<int>(shape[0]);
		H = static_cast<int>(shape[1]);
		W = static_cast<int>(shape[2]);
	}
	out_w = W;
	out_h = H;
	bgra.assign(static_cast<size_t>(W) * H * 4, 0);
	const int plane = H * W;

	for (int y = 0; y < H; ++y) {
		for (int x = 0; x < W; ++x) {
			const int idx = y * W + x;
			int best = 0;
			float best_v = data[idx];
			for (int c = 1; c < C; ++c) {
				const float v = data[c * plane + idx];
				if (v > best_v) {
					best_v = v;
					best = c;
				}
			}

			uint8_t soften = 0;
			uint8_t whiten = 0;
			uint8_t protect = 0;
			if (best == kSkin || best == kNose) {
				soften = 255;
				whiten = 255;
			}
			if (best == kLEye || best == kREye || best == kLBrow ||
			    best == kRBrow || best == kMouth || best == kULip ||
			    best == kLLip) {
				protect = 255;
				soften = 0;
				whiten = 0;
			}

			uint8_t *p = bgra.data() + static_cast<size_t>(idx) * 4;
			// GS_BGRA: Sample().r←byte2, .g←byte1, .b←byte0
			p[0] = protect; // B
			p[1] = whiten;  // G
			p[2] = soften;  // R
			p[3] = 255;
		}
	}
}

void resize_bgra_nearest(const std::vector<uint8_t> &src, int sw, int sh,
			 std::vector<uint8_t> &dst, int dw, int dh)
{
	dst.resize(static_cast<size_t>(dw) * dh * 4);
	for (int y = 0; y < dh; ++y) {
		const int sy = std::min(sh - 1, y * sh / dh);
		for (int x = 0; x < dw; ++x) {
			const int sx = std::min(sw - 1, x * sw / dw);
			const uint8_t *s =
				src.data() +
				(static_cast<size_t>(sy) * sw + sx) * 4;
			uint8_t *d = dst.data() +
				     (static_cast<size_t>(y) * dw + x) * 4;
			d[0] = s[0];
			d[1] = s[1];
			d[2] = s[2];
			d[3] = s[3];
		}
	}
}

} // namespace

struct BisenetParser::Impl {
	Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "beatify_bisenet"};
	Ort::SessionOptions options;
	std::unique_ptr<Ort::Session> session;
	std::string input_name;
	std::string output_name;
	mutable std::mutex mutex;
};

BisenetParser::BisenetParser() : impl_(new Impl) {}
BisenetParser::~BisenetParser()
{
	delete impl_;
	impl_ = nullptr;
}

bool BisenetParser::load(const std::string &model_path, std::string *error)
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
		impl_->input_name =
			impl_->session->GetInputNameAllocated(0, allocator).get();
		impl_->output_name =
			impl_->session->GetOutputNameAllocated(0, allocator).get();

		std::vector<float> zeros(static_cast<size_t>(3 * kSize * kSize),
					 0.f);
		const int64_t shape[4] = {1, 3, kSize, kSize};
		Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(
			OrtArenaAllocator, OrtMemTypeDefault);
		Ort::Value input = Ort::Value::CreateTensor<float>(
			mem, zeros.data(), zeros.size(), shape, 4);
		const char *ins[] = {impl_->input_name.c_str()};
		const char *outs[] = {impl_->output_name.c_str()};
		(void)impl_->session->Run(Ort::RunOptions{nullptr}, ins, &input,
					  1, outs, 1);
		ready_ = true;
		return true;
	} catch (const Ort::Exception &ex) {
		if (error)
			*error = ex.what();
		impl_->session.reset();
		ready_ = false;
		return false;
	} catch (const std::exception &ex) {
		if (error)
			*error = ex.what();
		impl_->session.reset();
		ready_ = false;
		return false;
	}
}

PartMaskResult BisenetParser::parse_parts_bgra(const uint8_t *bgra, int width,
					       int height, int stride) const
{
	PartMaskResult out;
	if (!ready_ || !impl_ || !impl_->session || !bgra || width < 8 ||
	    height < 8 || stride < width * 4) {
		out.error = "BiSeNet not ready or bad input";
		return out;
	}
	try {
		std::vector<float> input_buf(static_cast<size_t>(3 * kSize * kSize));
		preprocess_imagenet(bgra, width, height, stride, input_buf.data());
		const int64_t shape[4] = {1, 3, kSize, kSize};
		Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(
			OrtArenaAllocator, OrtMemTypeDefault);
		Ort::Value input = Ort::Value::CreateTensor<float>(
			mem, input_buf.data(), input_buf.size(), shape, 4);
		const char *ins[] = {impl_->input_name.c_str()};
		const char *outs[] = {impl_->output_name.c_str()};

		std::vector<uint8_t> raw;
		int mw = kSize, mh = kSize;
		{
			std::lock_guard<std::mutex> lock(impl_->mutex);
			auto outputs = impl_->session->Run(
				Ort::RunOptions{nullptr}, ins, &input, 1, outs, 1);
			float *data = outputs[0].GetTensorMutableData<float>();
			auto dims = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
			logits_to_parts_bgra(data, dims, raw, mw, mh);
		}
		resize_bgra_nearest(raw, mw, mh, out.bgra, width, height);
		out.width = width;
		out.height = height;
		out.ok = true;
	} catch (const Ort::Exception &ex) {
		out.error = ex.what();
	} catch (const std::exception &ex) {
		out.error = ex.what();
	}
	return out;
}

} // namespace beatify::onnx
