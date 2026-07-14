/**
 * @file vision_landmarks.mm
 * @brief Apple Vision 关键点：调试点 + 五官/脸颊/下巴控制点。
 */

#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#import <CoreVideo/CoreVideo.h>

#include "backends/metal/vision_landmarks.hpp"

#include <algorithm>
#include <cmath>

namespace beatify::vision {
namespace {

void append_region(VNFaceLandmarkRegion2D *region, CGRect faceBox,
		   std::vector<Vec2> &out)
{
	if (!region || region.pointCount == 0)
		return;
	const CGPoint *pts = region.normalizedPoints;
	if (!pts)
		return;
	for (NSUInteger i = 0; i < region.pointCount; ++i) {
		const float x = static_cast<float>(
			faceBox.origin.x + pts[i].x * faceBox.size.width);
		const float y_bl = static_cast<float>(
			faceBox.origin.y + pts[i].y * faceBox.size.height);
		out.push_back({x, 1.f - y_bl});
	}
}

std::vector<Vec2> region_points(VNFaceLandmarkRegion2D *region, CGRect faceBox)
{
	std::vector<Vec2> pts;
	append_region(region, faceBox, pts);
	return pts;
}

/** 从轮廓点估计下巴尖 + 左右脸颊。坐标系：左上原点归一化。 */
void fill_jaw_controls(const std::vector<Vec2> &contour, const Rect2f &bbox,
		       FaceLandmarks &lm)
{
	if (contour.size() < 3) {
		// 回退：用 bbox 估
		lm.chin.center = {bbox.x + bbox.w * 0.5f,
				  bbox.y + bbox.h * 0.92f};
		lm.chin.radius = {bbox.w * 0.18f, bbox.h * 0.16f};
		lm.chin.valid = true;
		lm.left_cheek.center = {bbox.x + bbox.w * 0.18f,
					bbox.y + bbox.h * 0.55f};
		lm.left_cheek.radius = {bbox.w * 0.14f, bbox.h * 0.16f};
		lm.left_cheek.valid = true;
		lm.right_cheek.center = {bbox.x + bbox.w * 0.82f,
					 bbox.y + bbox.h * 0.55f};
		lm.right_cheek.radius = {bbox.w * 0.14f, bbox.h * 0.16f};
		lm.right_cheek.valid = true;
		return;
	}

	// 下巴：y 最大（最靠下）
	Vec2 chin = contour[0];
	for (const auto &p : contour) {
		if (p.y > chin.y)
			chin = p;
	}
	lm.chin.center = chin;
	lm.chin.radius = {bbox.w * 0.20f, bbox.h * 0.18f};
	lm.chin.valid = true;

	const float mid_y0 = bbox.y + bbox.h * 0.42f;
	const float mid_y1 = bbox.y + bbox.h * 0.72f;
	Vec2 left = chin;
	Vec2 right = chin;
	left.x = 1.f;
	right.x = 0.f;
	bool has_l = false, has_r = false;
	for (const auto &p : contour) {
		if (p.y < mid_y0 || p.y > mid_y1)
			continue;
		if (p.x < left.x) {
			left = p;
			has_l = true;
		}
		if (p.x > right.x) {
			right = p;
			has_r = true;
		}
	}
	if (!has_l)
		left = {bbox.x + bbox.w * 0.18f, bbox.y + bbox.h * 0.55f};
	if (!has_r)
		right = {bbox.x + bbox.w * 0.82f, bbox.y + bbox.h * 0.55f};

	lm.left_cheek.center = left;
	lm.left_cheek.radius = {bbox.w * 0.15f, bbox.h * 0.17f};
	lm.left_cheek.valid = true;
	lm.right_cheek.center = right;
	lm.right_cheek.radius = {bbox.w * 0.15f, bbox.h * 0.17f};
	lm.right_cheek.valid = true;
}

} // namespace

std::vector<FaceLandmarks> detect_landmarks_bgra(const uint8_t *bgra, int width,
						 int height, int stride)
{
	std::vector<FaceLandmarks> result;
	if (!bgra || width <= 0 || height <= 0 || stride < width * 4)
		return result;

	@autoreleasepool {
		CVPixelBufferRef pixelBuffer = nullptr;
		const NSDictionary *attrs = @{
			(NSString *)kCVPixelBufferIOSurfacePropertiesKey : @{},
		};
		CVReturn cvRet = CVPixelBufferCreateWithBytes(
			kCFAllocatorDefault, width, height,
			kCVPixelFormatType_32BGRA, (void *)bgra, stride, nullptr,
			nullptr, (__bridge CFDictionaryRef)attrs, &pixelBuffer);
		if (cvRet != kCVReturnSuccess || !pixelBuffer)
			return result;

		VNImageRequestHandler *handler = [[VNImageRequestHandler alloc]
			initWithCVPixelBuffer:pixelBuffer
				     options:@{}];
		VNDetectFaceLandmarksRequest *request =
			[[VNDetectFaceLandmarksRequest alloc] init];

		NSError *error = nil;
		const BOOL ok =
			[handler performRequests:@[ request ] error:&error];
		CVPixelBufferRelease(pixelBuffer);
		if (!ok || error)
			return result;

		for (VNFaceObservation *face in request.results) {
			if (![face isKindOfClass:[VNFaceObservation class]])
				continue;

			FaceLandmarks lm;
			const CGRect box = face.boundingBox;
			lm.bbox.x = static_cast<float>(box.origin.x);
			lm.bbox.y = static_cast<float>(1.0 - box.origin.y -
						       box.size.height);
			lm.bbox.w = static_cast<float>(box.size.width);
			lm.bbox.h = static_cast<float>(box.size.height);
			lm.score = face.confidence;

			VNFaceLandmarks2D *landmarks = face.landmarks;
			if (!landmarks)
				continue;

			if (landmarks.allPoints)
				append_region(landmarks.allPoints, box, lm.points);

			auto left_eye = region_points(landmarks.leftEye, box);
			auto right_eye = region_points(landmarks.rightEye, box);
			auto mouth = region_points(landmarks.outerLips, box);
			if (mouth.empty())
				mouth = region_points(landmarks.innerLips, box);
			auto left_brow = region_points(landmarks.leftEyebrow, box);
			auto right_brow =
				region_points(landmarks.rightEyebrow, box);
			auto contour = region_points(landmarks.faceContour, box);

			lm.left_eye_contour = left_eye;
			lm.right_eye_contour = right_eye;
			lm.mouth_contour = mouth;
			lm.left_brow_contour = left_brow;
			lm.right_brow_contour = right_brow;

			// Warp 仍用轻量椭圆；保护区改走轮廓 mask
			lm.left_eye = make_part_roi(left_eye, 1.12f, 0.012f);
			lm.right_eye = make_part_roi(right_eye, 1.12f, 0.012f);
			lm.mouth = make_part_roi(mouth, 1.10f, 0.014f);
			if (lm.mouth.valid)
				lm.mouth.radius.y *= 1.05f;

			fill_jaw_controls(contour, lm.bbox, lm);

			lm.has_parts = lm.left_eye.valid || lm.right_eye.valid ||
				       lm.mouth.valid || lm.chin.valid;

			if (lm.points.empty()) {
				append_region(landmarks.faceContour, box, lm.points);
				append_region(landmarks.leftEye, box, lm.points);
				append_region(landmarks.rightEye, box, lm.points);
				append_region(landmarks.outerLips, box, lm.points);
			}

			if (!lm.points.empty() || lm.score > 0.f || lm.has_parts)
				result.push_back(std::move(lm));
		}
	}
	return result;
}

} // namespace beatify::vision
