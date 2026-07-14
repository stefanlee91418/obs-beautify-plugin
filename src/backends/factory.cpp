/**
 * @file factory.cpp
 * @brief BackendFactory：按编译宏与运行时探测组装 ActiveBackend。
 *
 * 编译期由 CMake 打开 BEATIFY_WITH_CUDA / METAL / D3D11_INTEROP / GL_INTEROP；
 * 运行期再检查设备是否真的可用，不可用则继续降级。
 */

#include "api/backend_factory.hpp"

#include "backends/cpu/cpu_backend.hpp"
#include "backends/cpu/cpu_importer.hpp"

#if defined(BEATIFY_WITH_CUDA)
#include "backends/cuda/cuda_backend.hpp"
#endif

#if defined(BEATIFY_WITH_D3D11_INTEROP)
#include "backends/nvidia_import/d3d11/d3d11_cuda_importer.hpp"
#endif

#if defined(BEATIFY_WITH_GL_INTEROP)
#include "backends/nvidia_import/opengl/gl_cuda_importer.hpp"
#endif

#if defined(BEATIFY_WITH_METAL)
#include "backends/metal/metal_backend.hpp"
#endif

#include <sstream>
#include <utility>

namespace beatify {
namespace {

/** 永远可用的 CPU 组合，作为最终兜底。 */
ActiveBackend make_cpu_backend()
{
	ActiveBackend active;
	active.compute = std::make_unique<cpu::CpuComputeBackend>();
	active.importer = std::make_unique<cpu::CpuDownloadImporter>();
	active.summary = "CPU";
	return active;
}

/** 生成 UI/日志用摘要，如 "CUDA (D3D11)"。 */
std::string make_summary(BackendKind compute, GraphicsImporterKind importer)
{
	std::ostringstream oss;
	oss << backend_kind_name(compute) << " (" << importer_kind_name(importer)
	    << ")";
	return oss.str();
}

} // namespace

ActiveBackend BackendFactory::create_preferred(const BackendPrefs &prefs)
{
	const auto force = prefs.force_backend;

	// 显式强制 CPU（调试对比画质 / 排查 GPU 问题时很有用）。
	if (force && *force == BackendKind::Cpu)
		return make_cpu_backend();

	// ---------- 1) NVIDIA CUDA + 平台对应的图形导入器 ----------
#if defined(BEATIFY_WITH_CUDA)
	const bool want_cuda = !force || *force == BackendKind::NvidiaCuda;
	if (want_cuda) {
		auto compute = cuda_backend::try_create_cuda_backend();
		if (compute) {
			std::unique_ptr<IGraphicsImporter> importer;

			// Windows：只保 D3D11（项目定案，不做 Win 上的 OpenGL）。
#if defined(BEATIFY_WITH_D3D11_INTEROP)
			importer = nvidia_import::try_create_d3d11_cuda_importer(
				prefs.obs_graphics_context);
#endif
			// Linux：OpenGL ↔ CUDA。
#if defined(BEATIFY_WITH_GL_INTEROP)
			if (!importer) {
				importer = nvidia_import::try_create_gl_cuda_importer(
					prefs.obs_graphics_context);
			}
#endif
			// 有 CUDA 但没有匹配的 importer（例如图形 API 不对）则放弃，继续降级。
			if (importer) {
				ActiveBackend active;
				active.summary = make_summary(BackendKind::NvidiaCuda,
							      importer->kind());
				active.compute = std::move(compute);
				active.importer = std::move(importer);
				return active;
			}
		}
	}
#endif

	// ---------- 2) Apple Metal ----------
#if defined(BEATIFY_WITH_METAL)
	const bool want_metal = !force || *force == BackendKind::Metal;
	if (want_metal) {
		auto compute = metal_backend::try_create_metal_backend();
		auto importer =
			metal_backend::try_create_metal_importer(prefs.obs_graphics_context);
		if (compute && importer) {
			ActiveBackend active;
			active.summary =
				make_summary(BackendKind::Metal, GraphicsImporterKind::Metal);
			active.compute = std::move(compute);
			active.importer = std::move(importer);
			return active;
		}
	}
#endif

	// ---------- 3) CPU 兜底 ----------
	return make_cpu_backend();
}

} // namespace beatify
