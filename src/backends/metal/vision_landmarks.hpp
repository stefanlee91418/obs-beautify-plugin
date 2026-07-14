#pragma once

/**
 * @file vision_landmarks.hpp
 * @brief macOS Vision 人脸关键点检测（CPU BGRA 输入）。
 *
 * 点坐标约定：归一化到整幅图像，原点在左上角（与 OBS UV 一致）。
 * Vision 原始坐标原点在左下，转换在 .mm 内完成。
 */

#include "api/face_tracker.hpp"

#include <cstdint>
#include <vector>

namespace beatify::vision {

/**
 * @param bgra   BGRA8 行主序像素
 * @param width  图像宽
 * @param height 图像高
 * @param stride 行字节数（通常 width*4）
 * @return 0..N 张人脸；每张含 bbox + 全部关键点（allPoints）
 */
std::vector<FaceLandmarks> detect_landmarks_bgra(const uint8_t *bgra, int width,
						 int height, int stride);

} // namespace beatify::vision
