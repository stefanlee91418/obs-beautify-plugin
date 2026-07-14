/**
 * @file cuda_backend.cpp
 * @brief CUDA 后端脚手架：接口齐全，内核/TRT 待接入。
 *
 * 下一步建议：
 *   1. cudaGetDeviceCount / cudaSetDevice 真实探测（含 SM 75 for 2080 Ti）
 *   2. Soften/Whiten CUDA kernel
 *   3. TensorRT FaceTracker
 */

#include "backends/cuda/cuda_backend.hpp"

#if defined(BEATIFY_WITH_CUDA)

#include "api/beauty_pass.hpp"
#include "api/face_tracker.hpp"
#include "core/face_state.hpp"

namespace beatify::cuda_backend {
namespace {

class NullFaceTracker final : public IFaceTracker {
public:
	std::vector<FaceLandmarks> process(IFrame &) override { return {}; }
};

class PassthroughPass final : public IBeautyPass {
public:
	PassId id() const override { return PassId::Passthrough; }
	void configure(const BeautyParams &) override {}
	void execute(IFrame &, IFrame &, const FaceState &) override
	{
		// TODO: 在此启动 CUDA stream 上的美颜 kernel。
	}
};

class CudaTexture final : public ITexture {
public:
	explicit CudaTexture(const TextureDesc &desc) : desc_(desc) {}
	int width() const override { return desc_.width; }
	int height() const override { return desc_.height; }
	PixelFormat format() const override { return desc_.format; }

private:
	TextureDesc desc_{};
};

class CudaBuffer final : public IBuffer {
public:
	explicit CudaBuffer(size_t size) : size_(size) {}
	size_t size_bytes() const override { return size_; }

private:
	size_t size_ = 0;
};

} // namespace

CudaDevice::CudaDevice(bool available) : available_(available) {}

BackendCapabilities CudaDevice::caps() const
{
	BackendCapabilities c;
	c.has_fp16 = available_;
	c.has_tensor_cores = available_; // 真实探测时应读取 SM 版本
	c.supports_zero_copy_obs = available_;
	c.preferred_detect_width = 640;
	c.device_name = available_ ? "NVIDIA (CUDA stub)" : "NVIDIA (unavailable)";
	return c;
}

std::unique_ptr<ITexture> CudaDevice::create_texture(const TextureDesc &desc)
{
	return std::make_unique<CudaTexture>(desc);
}

std::unique_ptr<IBuffer> CudaDevice::create_buffer(size_t size_bytes)
{
	return std::make_unique<CudaBuffer>(size_bytes);
}

void CudaDevice::synchronize()
{
	// TODO: cudaStreamSynchronize(beauty_stream)
}

CudaComputeBackend::CudaComputeBackend(bool available) : device_(available) {}

std::unique_ptr<IFaceTracker> CudaComputeBackend::create_face_tracker()
{
	return std::make_unique<NullFaceTracker>();
}

std::unique_ptr<IBeautyPass> CudaComputeBackend::create_pass(PassId id)
{
	(void)id;
	return std::make_unique<PassthroughPass>();
}

std::unique_ptr<IComputeBackend> try_create_cuda_backend()
{
	// 脚手架：编译开启 CUDA 即视为可用。正式版改为 cudaGetDeviceCount。
	return std::make_unique<CudaComputeBackend>(true);
}

} // namespace beatify::cuda_backend

#endif // BEATIFY_WITH_CUDA
