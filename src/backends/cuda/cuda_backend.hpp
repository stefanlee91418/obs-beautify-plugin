#pragma once

/**
 * @file cuda_backend.hpp
 * @brief NVIDIA CUDA 计算后端（Windows + Linux 共用）。
 *
 * 设计要点：
 *   - kernels / TensorRT session 放在本目录，与 D3D11/GL importer 解耦
 *   - 仅在定义了 BEATIFY_WITH_CUDA 时参与编译
 *   - try_create_cuda_backend() 负责驱动探测；失败返回 nullptr 触发降级
 */

#include "api/compute_backend.hpp"
#include "api/device.hpp"

#include <memory>

#if defined(BEATIFY_WITH_CUDA)

namespace beatify::cuda_backend {

class CudaDevice final : public IDevice {
public:
	explicit CudaDevice(bool available);

	BackendKind kind() const override { return BackendKind::NvidiaCuda; }
	BackendCapabilities caps() const override;
	std::unique_ptr<ITexture> create_texture(const TextureDesc &desc) override;
	std::unique_ptr<IBuffer> create_buffer(size_t size_bytes) override;
	void synchronize() override;

	bool available() const { return available_; }

private:
	bool available_ = false;
};

class CudaComputeBackend final : public IComputeBackend {
public:
	explicit CudaComputeBackend(bool available);

	BackendKind kind() const override { return BackendKind::NvidiaCuda; }
	IDevice &device() override { return device_; }
	std::unique_ptr<IFaceTracker> create_face_tracker() override;
	std::unique_ptr<IBeautyPass> create_pass(PassId id) override;

	bool ready() const { return device_.available(); }

private:
	CudaDevice device_;
};

/**
 * @brief 探测并创建 CUDA 后端。
 * @return 驱动可用时返回非空；否则 nullptr。
 */
std::unique_ptr<IComputeBackend> try_create_cuda_backend();

} // namespace beatify::cuda_backend

#endif // BEATIFY_WITH_CUDA
