#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Display/DisplayConfig.h"

#include <memory>
#include <vector>

class RHIDevice;
class RHICommandQueue;
class RHISwapChain;
class RHIRTVAllocator;
class RHIDSVAllocator;
class RHITexture;
class RHIGraphicsCommandList;

class DisplayContext
{
public:
	~DisplayContext();

	static Result<std::unique_ptr<DisplayContext>> Create(
		RHIDevice* device,
		RHICommandQueue* graphicsQueue,
		HWND hwnd,
		const DisplayConfig& config);

	// スワップチェインとバックバッファだけを作り直す。
	Result<void> Resize(uint32_t width, uint32_t height);
	// シーンカラー、深度、ViewportColor を作り直す。0 は何もせず、直前のターゲットを残す。
	// 呼ぶ前にグラフィックスキューをアイドルにする。
	Result<void> ResizeView(uint32_t width, uint32_t height);

	void BeginFrame(FrameContext& frameContext);
	void BeginMainRenderPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void PrepareSceneDepthForRead(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void BeginViewportPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void EndViewportPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void BeginBackBufferPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void EndMainRenderPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList);
	void Present(uint32_t syncInterval = 1, uint32_t flags = 0);

	[[nodiscard]] RHISwapChain* GetSwapChain() noexcept { return m_swapChain.get(); }
	[[nodiscard]] const DisplayConfig& GetConfig() const noexcept { return m_config; }
	[[nodiscard]] RHITexture* GetViewportColor() const noexcept { return m_viewportColor.get(); }
	[[nodiscard]] uint32_t GetViewWidth() const noexcept { return m_viewWidth; }
	[[nodiscard]] uint32_t GetViewHeight() const noexcept { return m_viewHeight; }

private:
	DisplayContext() = default;

	Result<void> CreateDepthResources();
	Result<void> CreateBackBufferViews();
	Result<void> CreateSceneColor();
	Result<void> CreateViewportColor();
	void DestroyBackBufferViews();
	void DestroySceneTargets();

	DisplayConfig m_config{};
	uint32_t m_viewWidth = 0;
	uint32_t m_viewHeight = 0;
	RHIDevice* m_device = nullptr;

	std::unique_ptr<RHISwapChain> m_swapChain{};
	std::unique_ptr<RHIRTVAllocator> m_backBufferRtvAllocator{};
	std::unique_ptr<RHIRTVAllocator> m_sceneRtvAllocator{};
	std::unique_ptr<RHIDSVAllocator> m_dsvAllocator{};

	std::vector<RtvHandle> m_backBufferRtvs{};
	std::unique_ptr<RHITexture> m_sceneColor{};
	RtvHandle m_sceneColorRtv{};
	std::unique_ptr<RHITexture> m_viewportColor{};
	RtvHandle m_viewportColorRtv{};
	std::unique_ptr<RHITexture> m_depthTexture{};
	DsvHandle m_depthDsv{};
};
