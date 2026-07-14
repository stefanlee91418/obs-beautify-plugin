#pragma once

/**
 * @file gpen_enhancer.hpp
 * @brief GPEN-BFR-256 ONNX 人脸修复（模型档对比用）。
 *
 * 输入/输出：BGRA8 人脸 ROI → 256×256 修复结果（BGRA）。
 * 归一化约定与常见 GPEN ONNX 一致：RGB float NCHW，[-1, 1]。
 */

#include <cstdint>
#include <string>
#include <vector>

namespace beatify::onnx {

struct GpenResult {
	bool ok = false;
	int width = 0;
	int height = 0;
	std::vector<uint8_t> bgra; ///< size = width*height*4
	std::string error;
};

class GpenEnhancer {
public:
	GpenEnhancer();
	~GpenEnhancer();

	GpenEnhancer(const GpenEnhancer &) = delete;
	GpenEnhancer &operator=(const GpenEnhancer &) = delete;

	/** 加载模型；可重复调用（已加载则成功返回）。 */
	bool load(const std::string &model_path, std::string *error = nullptr);

	bool ready() const { return ready_; }

	/**
	 * @param bgra 源人脸裁剪（任意尺寸 BGRA）
	 * @param width/height/stride 源图尺寸（stride 字节）
	 */
	GpenResult enhance_bgra(const uint8_t *bgra, int width, int height,
				int stride) const;

private:
	struct Impl;
	Impl *impl_ = nullptr;
	bool ready_ = false;
};

/** 在常见路径查找 GPEN-BFR-256.onnx。 */
std::string find_gpen_model_path();

} // namespace beatify::onnx
