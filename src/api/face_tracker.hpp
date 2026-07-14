#pragma once

/**
 * @file face_tracker.hpp
 * @brief 人脸检测 / 关键点跟踪抽象。
 *
 * 坐标约定：归一化 [0,1]，原点在图像左上角（与 OBS UV 一致）。
 */

#include "api/frame.hpp"
#include "api/types.hpp"

#include <vector>

namespace beatify {

/** @brief 五官局部椭圆 ROI（中心 + 半轴，归一化）。 */
struct FacePartRoi {
	Vec2 center{0.5f, 0.5f};
	Vec2 radius{0.f, 0.f};
	bool valid = false;
};

/** @brief 单张人脸的检测结果。 */
struct FaceLandmarks {
	std::vector<Vec2> points; ///< 全部关键点（调试叠加）
	Rect2f bbox;              ///< 人脸包围盒
	float score = 0.f;

	FacePartRoi left_eye;
	FacePartRoi right_eye;
	FacePartRoi mouth;
	FacePartRoi chin;       ///< 下巴尖控制点
	FacePartRoi left_cheek; ///< 左脸颊
	FacePartRoi right_cheek;
	bool has_parts = false;

	/** Vision 五官轮廓（图像 UV），用于贴合保护区栅格化。 */
	std::vector<Vec2> left_eye_contour;
	std::vector<Vec2> right_eye_contour;
	std::vector<Vec2> mouth_contour;
	std::vector<Vec2> left_brow_contour;
	std::vector<Vec2> right_brow_contour;
};

/**
 * @brief 从一组点估算椭圆 ROI。
 * @param pad 相对外扩倍率（>1 更保守地盖住五官）
 */
inline FacePartRoi make_part_roi(const std::vector<Vec2> &pts, float pad = 1.35f,
				 float min_r = 0.012f)
{
	FacePartRoi roi;
	if (pts.empty())
		return roi;

	float min_x = pts[0].x, max_x = pts[0].x;
	float min_y = pts[0].y, max_y = pts[0].y;
	for (const auto &p : pts) {
		min_x = p.x < min_x ? p.x : min_x;
		max_x = p.x > max_x ? p.x : max_x;
		min_y = p.y < min_y ? p.y : min_y;
		max_y = p.y > max_y ? p.y : max_y;
	}

	roi.center.x = 0.5f * (min_x + max_x);
	roi.center.y = 0.5f * (min_y + max_y);
	roi.radius.x = 0.5f * (max_x - min_x) * pad;
	roi.radius.y = 0.5f * (max_y - min_y) * pad;
	if (roi.radius.x < min_r)
		roi.radius.x = min_r;
	if (roi.radius.y < min_r)
		roi.radius.y = min_r;
	roi.valid = true;
	return roi;
}

class IFaceTracker {
public:
	virtual ~IFaceTracker() = default;
	virtual std::vector<FaceLandmarks> process(IFrame &frame) = 0;
};

} // namespace beatify
