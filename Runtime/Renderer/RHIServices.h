#pragma once

#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Resource/CopyContext.h"

#include <array>
#include <cstdint>

class RHIBarrierDebug;
class RHIDevice;
class RHICommandQueue;
class RHIFence;
class RHIStagingUploader;

struct RHIServices
{
	RHIDevice* device = nullptr;
	RHICommandQueue* graphicsQueue = nullptr;
	RHIFence* frameFence = nullptr;
	RHIBarrierDebug* barrierDebug = nullptr;

	RHICommandQueue* copyQueue = nullptr;
	RHIFence* copyFence = nullptr;
	RHIStagingUploader* stagingUploader = nullptr;

	// 同時に飛行させるフレーム数。スワップチェイン枚数とは別に持つ。
	static constexpr uint32_t kFrameCount = 3;
	// Copy lists in flight. Each list owns its command allocator.
	static constexpr uint32_t kCopyCommandListCount = 2;

	std::array<FrameContext, kFrameCount> frameContexts{};
	std::array<CopyCommandListContext, kCopyCommandListCount> copyCommandListContexts{};

	uint32_t currentFrameSlot = 0;
};
