#pragma once

/**
 * @file backend_factory.hpp
 * @brief 运行时选择最优 Backend（计算 + 图形导入）的工厂。
 *
 * 选择顺序（可被 force_backend 覆盖）：
 *   1. CUDA + (D3D11 | OpenGL) importer
 *   2. Metal + Metal importer
 *   3. CPU + CpuDownload importer
 */

#include "api/compute_backend.hpp"
#include "api/graphics_importer.hpp"
#include "api/types.hpp"

#include <memory>
#include <optional>
#include <string>

namespace beatify {

/** @brief 工厂输入偏好。 */
struct BackendPrefs {
	/** 调试用：强制某一后端；nullopt 表示自动探测。 */
	std::optional<BackendKind> force_backend;
	/** OBS 图形上下文占位（后续传入 gs device / D3D11 device 等）。 */
	void *obs_graphics_context = nullptr;
};

/**
 * @brief 一次成功选择后的完整后端组合。
 *
 * summary 形如 "CUDA (D3D11)" / "CUDA (OpenGL)" / "Metal (Metal)" / "CPU"。
 */
struct ActiveBackend {
	std::unique_ptr<IComputeBackend> compute;
	std::unique_ptr<IGraphicsImporter> importer;
	std::string summary;
};

class BackendFactory {
public:
	/**
	 * @brief 按平台能力创建当前最优后端。
	 * 保证至少返回可用的 CPU 组合（compute/importer 非空）。
	 */
	static ActiveBackend create_preferred(const BackendPrefs &prefs);
};

} // namespace beatify
