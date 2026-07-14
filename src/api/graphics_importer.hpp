#pragma once

/**
 * @file graphics_importer.hpp
 * @brief OBS 图形纹理 ↔ 计算后端 IFrame 的桥梁。
 *
 * Windows（仅 D3D11）：cudaGraphicsD3D11RegisterResource
 * Linux（OpenGL）   ：cudaGraphicsGLRegisterImage
 * macOS             ：Metal 共享纹理
 * 兜底              ：下载到 CPU 位图
 */

#include "api/frame.hpp"
#include "api/types.hpp"

#include <memory>

namespace beatify {

/**
 * @brief 描述一帧 OBS 侧纹理视图（由 obs adapter 填充）。
 *
 * gs_texture 对后端是不透明指针，避免 api/ 层依赖 obs 头文件。
 */
struct ObsTextureView {
	void *gs_texture = nullptr; ///< 实际为 gs_texture_t*，此处刻意不透明
	int width = 0;
	int height = 0;
	PixelFormat format = PixelFormat::BGRA8;
};

/**
 * @brief 把 OBS 纹理导入为可计算的 IFrame，并在需要时写回。
 *
 * import 成功应尽量零拷贝；失败时上层可改走 CpuDownloadImporter。
 */
class IGraphicsImporter {
public:
	virtual ~IGraphicsImporter() = default;

	virtual GraphicsImporterKind kind() const = 0;

	/**
	 * @brief 当前 OBS 图形 API 是否与此导入器匹配。
	 * 例如 D3D11 导入器在 OpenGL 会话下应返回 false。
	 */
	virtual bool is_compatible_with_obs_graphics() const = 0;

	/**
	 * @brief 映射/包装 OBS 纹理为 IFrame。
	 * @return 失败返回 nullptr（调用方应降级）。
	 */
	virtual std::shared_ptr<IFrame> import_obs_texture(const ObsTextureView &view) = 0;

	/**
	 * @brief 若计算写在 staging 上，则导出回 OBS 纹理。
	 * 原地写回的实现可直接返回 true。
	 */
	virtual bool export_to_obs_texture(const IFrame &frame, ObsTextureView &view) = 0;
};

} // namespace beatify
