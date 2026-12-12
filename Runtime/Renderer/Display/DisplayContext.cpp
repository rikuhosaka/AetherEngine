#include "Runtime/Renderer/Display/DisplayContext.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Common/RHITexture.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Interface/RHITexture.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIDSVAllocator.h"
#include "Runtime/RHI/Interface/RHIRTVAllocator.h"
#include "Runtime/RHI/Interface/RHIResource.h"
#include "Runtime/RHI/Interface/RHISwapChain.h"

#include <cassert>

namespace
{
constexpr uint32_t kSceneColorTargetCount = 1;
constexpr uint32_t kViewportColorTargetCount = 1;
constexpr uint32_t kViewRenderTargetCount = kSceneColorTargetCount + kViewportColorTargetCount;
}

DisplayContext::~DisplayContext() = default;

Result<std::unique_ptr<DisplayContext>> DisplayContext::Create(
	RHIDevice* device,
	RHICommandQueue* graphicsQueue,
	HWND hwnd,
	const DisplayConfig& config)
{
	if (device == nullptr || graphicsQueue == nullptr || hwnd == nullptr)
	{
		return FailInternal<std::unique_ptr<DisplayContext>>(
			LogCategory::Core,
			ErrorCode::InvalidArgument,
			"DisplayContext::Create received null argument");
	}

	auto display = std::unique_ptr<DisplayContext>(new DisplayContext());
	display->m_device = device;
	display->m_config = config;
	display->m_viewWidth = config.width;
	display->m_viewHeight = config.height;

	auto swapChainResult = device->CreateSwapChain(
		hwnd,
		config.width,
		config.height,
		config.bufferCount,
		graphicsQueue);
	if (!swapChainResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			swapChainResult.error.code,
			swapChainResult.error.message);
	}
	display->m_swapChain = std::move(swapChainResult.value);

	const uint32_t bufferCount = display->m_swapChain->GetBufferCount();
	if (bufferCount == 0)
	{
		return FailInternal<std::unique_ptr<DisplayContext>>(
			LogCategory::RHI,
			ErrorCode::ResourceCreationFailed,
			"Swap chain returned zero back buffers");
	}

	auto backBufferRtvResult = device->CreateRTVAllocator(bufferCount);
	if (!backBufferRtvResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			backBufferRtvResult.error.code,
			backBufferRtvResult.error.message);
	}

	auto sceneRtvResult = device->CreateRTVAllocator(kViewRenderTargetCount);
	if (!sceneRtvResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			sceneRtvResult.error.code,
			sceneRtvResult.error.message);
	}

	auto dsvAllocatorResult = device->CreateDSVAllocator(1);
	if (!dsvAllocatorResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			dsvAllocatorResult.error.code,
			dsvAllocatorResult.error.message);
	}
	display->m_backBufferRtvAllocator = std::move(backBufferRtvResult.value);
	display->m_sceneRtvAllocator = std::move(sceneRtvResult.value);
	display->m_dsvAllocator = std::move(dsvAllocatorResult.value);

	if (auto depthResult = display->CreateDepthResources(); !depthResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			depthResult.error.code,
			depthResult.error.message);
	}

	if (auto backBufferResult = display->CreateBackBufferViews(); !backBufferResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			backBufferResult.error.code,
			backBufferResult.error.message);
	}

	if (auto sceneColorResult = display->CreateSceneColor(); !sceneColorResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			sceneColorResult.error.code,
			sceneColorResult.error.message);
	}

	if (auto viewportColorResult = display->CreateViewportColor(); !viewportColorResult)
	{
		return MakeFail<std::unique_ptr<DisplayContext>>(
			viewportColorResult.error.code,
			viewportColorResult.error.message);
	}

	return MakeOk(std::move(display));
}

Result<void> DisplayContext::Resize(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
	{
		return FailRuntime(LogCategory::Core, ErrorCode::InvalidArgument,
			"DisplayContext::Resize requires non-zero dimensions");
	}

	if (width == m_config.width && height == m_config.height)
	{
		return MakeOk();
	}

	m_config.width = width;
	m_config.height = height;

	DestroyBackBufferViews();

	auto resizeResult = m_swapChain->Resize(width, height);
	if (!resizeResult)
	{
		return resizeResult;
	}

	const uint32_t bufferCount = m_swapChain->GetBufferCount();
	auto rtvAllocatorResult = m_device->CreateRTVAllocator(bufferCount);
	if (!rtvAllocatorResult)
	{
		return MakeFail(rtvAllocatorResult.error.code, rtvAllocatorResult.error.message);
	}
	m_backBufferRtvAllocator = std::move(rtvAllocatorResult.value);

	return CreateBackBufferViews();
}

Result<void> DisplayContext::ResizeView(uint32_t width, uint32_t height)
{
	if (width == 0 || height == 0)
	{
		return MakeOk();
	}

	if (width == m_viewWidth && height == m_viewHeight
		&& m_sceneColor != nullptr && m_viewportColor != nullptr && m_depthTexture != nullptr)
	{
		return MakeOk();
	}

	if (m_device == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"DisplayContext::ResizeView requires a device");
	}

	DestroySceneTargets();
	m_viewWidth = width;
	m_viewHeight = height;

	auto sceneRtvResult = m_device->CreateRTVAllocator(kViewRenderTargetCount);
	if (!sceneRtvResult)
	{
		return MakeFail(sceneRtvResult.error.code, sceneRtvResult.error.message);
	}

	auto dsvAllocatorResult = m_device->CreateDSVAllocator(1);
	if (!dsvAllocatorResult)
	{
		return MakeFail(dsvAllocatorResult.error.code, dsvAllocatorResult.error.message);
	}
	m_sceneRtvAllocator = std::move(sceneRtvResult.value);
	m_dsvAllocator = std::move(dsvAllocatorResult.value);

	if (auto depthResult = CreateDepthResources(); !depthResult)
	{
		return depthResult;
	}

	if (auto sceneColorResult = CreateSceneColor(); !sceneColorResult)
	{
		return sceneColorResult;
	}

	return CreateViewportColor();
}

void DisplayContext::BeginFrame(FrameContext& frameContext)
{
	assert(m_swapChain != nullptr);

	const uint32_t backBufferIndex = m_swapChain->GetCurrentBackBufferIndex();
	frameContext.backBufferIndex = backBufferIndex;
	frameContext.backBuffer = m_swapChain->GetBackBuffer(backBufferIndex);
	frameContext.backBufferRtv = m_backBufferRtvs[backBufferIndex];
	frameContext.sceneColor = m_sceneColor.get();
	frameContext.sceneColorRtv = m_sceneColorRtv;
	frameContext.viewportColor = m_viewportColor.get();
	frameContext.viewportColorRtv = m_viewportColorRtv;
	frameContext.depthDsv = m_depthDsv;
	frameContext.depthTexture = m_depthTexture.get();
	frameContext.renderWidth = m_viewWidth;
	frameContext.renderHeight = m_viewHeight;
}

void DisplayContext::BeginMainRenderPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.sceneColor != nullptr);
	assert(frameContext.depthTexture != nullptr);
	assert(frameContext.sceneColorRtv.cpu.ptr != 0);
	assert(frameContext.depthDsv.cpu.ptr != 0);

	commandList->BeginDebugEvent("MainRenderPass");
	frameContext.sceneColor->TransitionResource(ERHIResourceState::RenderTarget, commandList);
	frameContext.depthTexture->TransitionResource(ERHIResourceState::DepthWrite, commandList);

	commandList->OMSetRenderTargets(1, frameContext.sceneColorRtv, true, frameContext.depthDsv);
	commandList->ClearRenderTargetView(frameContext.sceneColorRtv, m_config.clearColor);
	commandList->ClearDepthStencilView(frameContext.depthDsv, m_config.clearDepth, m_config.clearStencil);

	commandList->RSSetViewports(
		0.0f,
		0.0f,
		static_cast<float>(frameContext.renderWidth),
		static_cast<float>(frameContext.renderHeight));
	commandList->RSSetScissorRects(
		0,
		0,
		static_cast<int>(frameContext.renderWidth),
		static_cast<int>(frameContext.renderHeight));
}

void DisplayContext::PrepareSceneDepthForRead(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.depthTexture != nullptr);
	assert(frameContext.sceneColorRtv.cpu.ptr != 0);

	DsvHandle unboundDepth{};
	commandList->OMSetRenderTargets(1, frameContext.sceneColorRtv, true, unboundDepth);
	frameContext.depthTexture->TransitionResource(ERHIResourceState::PixelShaderResource, commandList);
}

void DisplayContext::BeginViewportPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.sceneColor != nullptr);
	assert(frameContext.viewportColor != nullptr);
	assert(frameContext.viewportColorRtv.cpu.ptr != 0);

	RtvHandle unboundColor{};
	DsvHandle unboundDepth{};
	commandList->OMSetRenderTargets(0, unboundColor, false, unboundDepth);
	frameContext.sceneColor->TransitionResource(ERHIResourceState::PixelShaderResource, commandList);
	frameContext.viewportColor->TransitionResource(ERHIResourceState::RenderTarget, commandList);

	commandList->OMSetRenderTargets(1, frameContext.viewportColorRtv, true, unboundDepth);
	commandList->ClearRenderTargetView(frameContext.viewportColorRtv, m_config.clearColor);
	commandList->RSSetViewports(
		0.0f,
		0.0f,
		static_cast<float>(frameContext.renderWidth),
		static_cast<float>(frameContext.renderHeight));
	commandList->RSSetScissorRects(
		0,
		0,
		static_cast<int>(frameContext.renderWidth),
		static_cast<int>(frameContext.renderHeight));
}

void DisplayContext::EndViewportPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.viewportColor != nullptr);

	RtvHandle unboundColor{};
	DsvHandle unboundDepth{};
	commandList->OMSetRenderTargets(0, unboundColor, false, unboundDepth);
	frameContext.viewportColor->TransitionResource(ERHIResourceState::PixelShaderResource, commandList);
}

void DisplayContext::BeginBackBufferPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.backBuffer != nullptr);
	assert(frameContext.backBufferRtv.cpu.ptr != 0);

	DsvHandle unboundDepth{};
	frameContext.backBuffer->TransitionResource(ERHIResourceState::RenderTarget, commandList);

	commandList->OMSetRenderTargets(1, frameContext.backBufferRtv, true, unboundDepth);
	commandList->ClearRenderTargetView(frameContext.backBufferRtv, m_config.clearColor);
	commandList->RSSetViewports(
		0.0f,
		0.0f,
		static_cast<float>(m_config.width),
		static_cast<float>(m_config.height));
	commandList->RSSetScissorRects(
		0,
		0,
		static_cast<int>(m_config.width),
		static_cast<int>(m_config.height));
}

void DisplayContext::EndMainRenderPass(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	assert(commandList != nullptr);
	assert(frameContext.backBuffer != nullptr);

	frameContext.backBuffer->TransitionResource(ERHIResourceState::Present, commandList);
	commandList->EndDebugEvent();
}

void DisplayContext::Present(uint32_t syncInterval, uint32_t flags)
{
	assert(m_swapChain != nullptr);
	m_swapChain->Present(syncInterval, flags);
}

Result<void> DisplayContext::CreateDepthResources()
{
	RHITextureDesc depthDesc{};
	depthDesc.Width = m_viewWidth;
	depthDesc.Height = m_viewHeight;
	depthDesc.Usage = ERHITextureUsage::DepthStencil;
	depthDesc.Format = ERHIFormat::R32_TYPELESS;
	depthDesc.depthStencilViewFormat = ERHIFormat::D32_FLOAT;
	depthDesc.shaderResourceViewFormat = ERHIFormat::R32_FLOAT;
	depthDesc.DebugName = "DisplayDepth";

	auto depthTextureResult = m_device->CreateTexture(depthDesc);
	if (!depthTextureResult)
	{
		return MakeFail(depthTextureResult.error.code, depthTextureResult.error.message);
	}
	m_depthTexture = std::move(depthTextureResult.value);

	m_depthDsv = m_dsvAllocator->Allocate();
	m_device->WriteDepthStencilView(m_depthTexture.get(), m_depthDsv);
	return MakeOk();
}

Result<void> DisplayContext::CreateBackBufferViews()
{
	if (m_swapChain == nullptr || m_backBufferRtvAllocator == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"DisplayContext render target dependencies are null");
	}

	const uint32_t bufferCount = m_swapChain->GetBufferCount();
	m_backBufferRtvs.resize(bufferCount);

	for (uint32_t bufferIndex = 0; bufferIndex < bufferCount; ++bufferIndex)
	{
		RHITexture* backBuffer = m_swapChain->GetBackBuffer(bufferIndex);
		if (backBuffer == nullptr)
		{
			return FailRuntime(LogCategory::RHI, ErrorCode::ResourceCreationFailed,
				"Swap chain back buffer is null");
		}

		m_backBufferRtvs[bufferIndex] = m_backBufferRtvAllocator->Allocate();
		m_device->WriteRenderTargetView(backBuffer, m_backBufferRtvs[bufferIndex]);
	}
	return MakeOk();
}

Result<void> DisplayContext::CreateSceneColor()
{
	if (m_device == nullptr || m_sceneRtvAllocator == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"DisplayContext scene color dependencies are null");
	}

	RHITextureDesc colorDesc{};
	colorDesc.Width = m_viewWidth;
	colorDesc.Height = m_viewHeight;
	colorDesc.Usage = ERHITextureUsage::RenderTarget;
	colorDesc.Format = ERHIFormat::R16G16B16A16_FLOAT;
	colorDesc.DebugName = "SceneColor";

	auto colorResult = m_device->CreateTexture(colorDesc);
	if (!colorResult)
	{
		return MakeFail(colorResult.error.code, colorResult.error.message);
	}

	m_sceneColor = std::move(colorResult.value);
	m_sceneColorRtv = m_sceneRtvAllocator->Allocate();
	m_device->WriteRenderTargetView(m_sceneColor.get(), m_sceneColorRtv);
	return MakeOk();
}

Result<void> DisplayContext::CreateViewportColor()
{
	if (m_device == nullptr || m_sceneRtvAllocator == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"DisplayContext viewport color dependencies are null");
	}

	RHITextureDesc colorDesc{};
	colorDesc.Width = m_viewWidth;
	colorDesc.Height = m_viewHeight;
	colorDesc.Usage = ERHITextureUsage::RenderTarget;
	colorDesc.Format = ERHIFormat::R8G8B8A8_UNORM;
	colorDesc.DebugName = "ViewportColor";

	auto colorResult = m_device->CreateTexture(colorDesc);
	if (!colorResult)
	{
		return MakeFail(colorResult.error.code, colorResult.error.message);
	}

	m_viewportColor = std::move(colorResult.value);
	m_viewportColorRtv = m_sceneRtvAllocator->Allocate();
	m_device->WriteRenderTargetView(m_viewportColor.get(), m_viewportColorRtv);
	return MakeOk();
}

void DisplayContext::DestroyBackBufferViews()
{
	m_backBufferRtvs.clear();
	m_backBufferRtvAllocator.reset();
}

void DisplayContext::DestroySceneTargets()
{
	m_sceneColor.reset();
	m_sceneColorRtv = {};
	m_viewportColor.reset();
	m_viewportColorRtv = {};
	m_sceneRtvAllocator.reset();
	m_depthTexture.reset();
	m_depthDsv = {};
	m_dsvAllocator.reset();
}
