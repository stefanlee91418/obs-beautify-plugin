/**
 * @file backend_smoke.cpp
 * @brief 无 OBS SDK 时的后端选择冒烟测试。
 *
 * 用途：验证 BackendFactory 在本机编译宏下选出的组合是否符合预期。
 * 例如 macOS 应打印 "Metal (Metal)"，无加速器时打印 "CPU"。
 */

#include "api/backend_factory.hpp"

#include <iostream>

int main()
{
	using namespace beatify;

	BackendPrefs prefs;
	ActiveBackend active = BackendFactory::create_preferred(prefs);

	std::cout << "Beatify active backend: " << active.summary << "\n";
	if (!active.compute || !active.importer) {
		std::cerr << "Failed to create backend\n";
		return 1;
	}

	const auto caps = active.compute->device().caps();
	std::cout << "  device: " << caps.device_name << "\n";
	std::cout << "  zero-copy OBS: " << (caps.supports_zero_copy_obs ? "yes" : "no")
		  << "\n";
	std::cout << "  detect width: " << caps.preferred_detect_width << "\n";
	return 0;
}
