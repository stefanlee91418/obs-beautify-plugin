/**
 * @file cpu_importer.cpp
 * @brief CpuDownloadImporter 实现（脚手架级）。
 */

#include "backends/cpu/cpu_importer.hpp"

#include "backends/cpu/cpu_backend.hpp"

namespace beatify::cpu {

std::shared_ptr<IFrame>
CpuDownloadImporter::import_obs_texture(const ObsTextureView &view)
{
	// 正式实现：stagesurface map → 填入 CpuFrame::pixels()。
	if (view.width <= 0 || view.height <= 0)
		return nullptr;

	return std::make_shared<CpuFrame>(view.width, view.height, view.format);
}

bool CpuDownloadImporter::export_to_obs_texture(const IFrame &, ObsTextureView &)
{
	// 当前可见效果走 OBS effect 路径，此处保持恒成功占位。
	return true;
}

} // namespace beatify::cpu
