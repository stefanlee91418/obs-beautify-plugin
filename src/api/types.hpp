#pragma once

/**
 * @file types.hpp
 * @brief 美颜插件跨平台公共类型定义（与具体 GPU/API 无关）。
 *
 * 本文件是整个抽象层的“词典”：后续 IDevice / BeautyPipeline / BackendFactory
 * 都只依赖这里的枚举与结构体，从而避免业务代码里散落 #ifdef CUDA / Metal。
 */

#include <cstddef>
#include <cstdint>
#include <string>

namespace beatify {

/**
 * @brief 计算后端种类（算法与内核跑在哪里）。
 *
 * 优先级约定（见 BackendFactory）：
 *   NvidiaCuda > Metal > Cpu
 */
enum class BackendKind {
	NvidiaCuda, ///< Windows/Linux：CUDA +（后续）TensorRT
	Metal,      ///< macOS：Metal / MPS / Core ML
	Cpu,        ///< 任意平台兜底：纯 CPU（可用 ORT 等）
};

/**
 * @brief 图形互导入器种类（如何把 OBS 纹理交给计算后端）。
 *
 * 计算后端与导入器是正交的两维：例如同一套 CUDA kernels，
 * Windows 用 D3D11 导入，Linux 用 OpenGL 导入。
 */
enum class GraphicsImporterKind {
	D3D11Cuda,   ///< Windows：OBS D3D11 纹理 ↔ CUDA Graphics Interop
	OpenGLCuda,  ///< Linux：OBS OpenGL 纹理 ↔ CUDA Graphics Interop
	Metal,       ///< macOS：OBS Metal 纹理 / IOSurface
	CpuDownload, ///< 把 GPU 纹理下载到系统内存（最慢，但总能用）
};

/** @brief 插件内部统一使用的像素格式（OBS 侧常见为 BGRA）。 */
enum class PixelFormat {
	BGRA8,   ///< 8bit BGRA，OBS gs_texture 常见格式
	RGBA8,   ///< 8bit RGBA
	Unknown, ///< 未识别 / 未转换
};

/**
 * @brief 美颜渲染图中的单个 Pass 语义 ID。
 *
 * BeautyPipeline 按固定顺序编排这些 Pass；各后端为同一个 PassId
 * 提供各自实现（CUDA kernel / Metal shader / CPU 滤波）。
 */
enum class PassId {
	Passthrough, ///< 直通（脚手架 / 调试）
	Soften,      ///< 磨皮
	Whiten,      ///< 美白 / 气色
	Warp,        ///< 瘦脸、大眼等几何变形
	SkinMask,    ///< 皮肤分割掩码（限制磨皮区域）
	Composite,   ///< 最终合成 / 强度混合
};

/** @brief 二维浮点坐标（关键点、UV 等）。 */
struct Vec2 {
	float x = 0.f;
	float y = 0.f;
};

/**
 * @brief 轴对齐矩形（人脸框等）。
 * 坐标系与关键点约定一致：后续统一为归一化 [0,1] 或像素坐标（由 FaceState 文档约定）。
 */
struct Rect2f {
	float x = 0.f; ///< 左上角 X
	float y = 0.f; ///< 左上角 Y
	float w = 0.f; ///< 宽度
	float h = 0.f; ///< 高度
};

/** @brief 创建纹理时的描述信息。 */
struct TextureDesc {
	int width = 0;
	int height = 0;
	PixelFormat format = PixelFormat::BGRA8;
};

/**
 * @brief 后端能力探测结果，供管线做性能决策。
 *
 * 例如：有 Tensor Core 时可优先 FP16 TRT；无零拷贝则避免每帧大图回读。
 */
struct BackendCapabilities {
	bool has_fp16 = false;              ///< 是否可用半精度
	bool has_tensor_cores = false;      ///< 如 Turing 2080 Ti 具备 Tensor Core
	bool supports_zero_copy_obs = false;///< 是否可与 OBS 纹理零拷贝互操作
	int preferred_detect_width = 640;   ///< 人脸检测建议缩放宽度
	std::string device_name;            ///< 可读设备名，用于日志 / UI
};

/**
 * @brief 用户可调的美颜参数（OBS 属性面板写入）。
 *
 * 强度类参数建议范围 [0,1]；后端实现负责映射到具体算法系数
 * （如磨皮空间/值域 sigma），保证多平台曲线一致。
 */
struct BeautyParams {
	bool enabled = true;              ///< 总开关
	float master_strength = 1.f;      ///< 总强度，乘到各分项上
	float soften = 0.45f;             ///< 磨皮强度
	float whiten = 0.22f;             ///< 美白强度
	float blemish = 0.55f;            ///< 祛瑕疵（斑点/痘印局部拉回低频）
	bool use_parsing = true;          ///< BiSeNet 皮肤分割（替代肤色启发式）
	float parsing_strength = 0.85f;   ///< 解析 mask 与经典 mask 的混合
	float slim_face = 0.15f;          ///< 瘦脸（网格 Warp）
	float big_eye = 0.20f;            ///< 大眼
	float chin = 0.12f;               ///< 下巴（收尖/上提）
	float landmark_smooth = 0.55f;    ///< 关键点时序平滑（越大越稳）
	float detail_preserve = 0.58f;    ///< 高频细节保留
	float skin_sensitivity = 0.55f;
	float face_priority = 0.70f;
	bool show_mask = false;
	bool show_landmarks = false;
	bool protect_features = true;
	bool performance_mode = true;
	int detect_interval_frames = 3;
};

/** @brief BackendKind → 日志/UI 短名称。 */
inline const char *backend_kind_name(BackendKind kind)
{
	switch (kind) {
	case BackendKind::NvidiaCuda:
		return "CUDA";
	case BackendKind::Metal:
		return "Metal";
	case BackendKind::Cpu:
		return "CPU";
	}
	return "Unknown";
}

/** @brief GraphicsImporterKind → 日志/UI 短名称。 */
inline const char *importer_kind_name(GraphicsImporterKind kind)
{
	switch (kind) {
	case GraphicsImporterKind::D3D11Cuda:
		return "D3D11";
	case GraphicsImporterKind::OpenGLCuda:
		return "OpenGL";
	case GraphicsImporterKind::Metal:
		return "Metal";
	case GraphicsImporterKind::CpuDownload:
		return "CPUDownload";
	}
	return "Unknown";
}

} // namespace beatify
