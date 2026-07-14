/**
 * @file vision_landmarks.mm
 * @brief Apple Vision 关键点：输出调试点 + 五官 ROI。
 */

#import <Foundation/Foundation.h>
#import <Vision/Vision.h>
#import <CoreVideo/CoreVideo.h>

#include "backends/metal/vision_landmarks.hpp"

#include <algorithm>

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
			(NSString *)
			kCVPixelBufferIOSurfacePropertiesKey : @{},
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

			// 调试用全点
			if (landmarks.allPoints)
				append_region(landmarks.allPoints, box, lm.points);

			// 五官分区（相对 bbox → 整图像素坐标后估 ROI）
			auto left_eye = region_points(landmarks.leftEye, box);
			auto right_eye = region_points(landmarks.rightEye, box);
			auto mouth = region_points(landmarks.outerLips, box);
			if (mouth.empty())
				mouth = region_points(landmarks.innerLips, box);

			// pad 略紧：保护五官但不掏空大半张脸，否则磨皮/美白几乎看不见
			lm.left_eye = make_part_roi(left_eye, 1.25f, 0.014f);
			lm.right_eye = make_part_roi(right_eye, 1.25f, 0.014f);
			lm.mouth = make_part_roi(mouth, 1.20f, 0.016f);
			if (lm.mouth.valid)
				lm.mouth.radius.y *= 1.08f;

			lm.has_parts = lm.left_eye.valid || lm.right_eye.valid ||
				       lm.mouth.valid;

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
