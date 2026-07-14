#pragma once

/**
 * @file bisenet_parser.hpp
 * @brief BiSeNet 人脸解析 → 分区 mask（BGRA 打包）。
 *
 * BGRA：
 *   R = 磨皮/祛瑕用皮肤（skin+nose）
 *   G = 美白用皮肤（skin+nose，不含唇牙）
 *   B = 保护带（眼/眉/唇/嘴）
 *   A = 255
 */

#include <cstdint>
#include <string>
#include <vector>

namespace beatify::onnx {

struct PartMaskResult {
	bool ok = false;
	int width = 0;
	int height = 0;
	std::vector<uint8_t> bgra;
	std::string error;
};

class BisenetParser {
public:
	BisenetParser();
	~BisenetParser();

	BisenetParser(const BisenetParser &) = delete;
	BisenetParser &operator=(const BisenetParser &) = delete;

	bool load(const std::string &model_path, std::string *error = nullptr);
	bool ready() const { return ready_; }

	PartMaskResult parse_parts_bgra(const uint8_t *bgra, int width, int height,
					int stride) const;

private:
	struct Impl;
	Impl *impl_ = nullptr;
	bool ready_ = false;
};

} // namespace beatify::onnx
