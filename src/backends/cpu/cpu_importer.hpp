#pragma once

/**
 * @file cpu_importer.hpp
 * @brief CPU 图形导入器：为 OBS 纹理分配等大的系统内存帧（占位）。
 *
 * 真正的 gs_texture → CPU 下载应在 OBS adapter 里用 gs_stagesurface 完成；
 * 本类先提供尺寸正确的 CpuFrame，便于打通 import 接口。
 */

#include "api/graphics_importer.hpp"

namespace beatify::cpu {

class CpuDownloadImporter final : public IGraphicsImporter {
public:
	GraphicsImporterKind kind() const override
	{
		return GraphicsImporterKind::CpuDownload;
	}

	/** CPU 路径与任何 OBS 图形 API 都兼容（最差也能 download）。 */
	bool is_compatible_with_obs_graphics() const override { return true; }

	std::shared_ptr<IFrame> import_obs_texture(const ObsTextureView &view) override;
	bool export_to_obs_texture(const IFrame &frame, ObsTextureView &view) override;
};

} // namespace beatify::cpu
