/**
 * @file plugin-main.cpp
 * @brief OBS 模块入口。
 *
 * OBS 加载 .plugin / .so / .dll 后会依次调用：
 *   obs_module_load →（使用期间）→ obs_module_unload
 *
 * OBS_MODULE_USE_DEFAULT_LOCALE 会从 Resources/locale 的 ini 文件加载文案。
 */

#include <obs-module.h>

#include "obs/beatify-filter.hpp"

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-beatify", "en-US")

/** 在 OBS「工具 / 插件」等处可见的模块描述。 */
MODULE_EXPORT const char *obs_module_description(void)
{
	return "GPU-accelerated realtime beautify filter (CUDA / Metal / CPU)";
}

/** 模块加载：注册滤镜源类型。返回 false 会使 OBS 卸载本插件。 */
bool obs_module_load(void)
{
	beatify::obs_adapter::register_filter();
	blog(LOG_INFO, "[beatify] plugin loaded");
	return true;
}

/** 模块卸载：当前无全局单例需手动释放；滤镜实例由 OBS 先 destroy。 */
void obs_module_unload(void)
{
	blog(LOG_INFO, "[beatify] plugin unloaded");
}
