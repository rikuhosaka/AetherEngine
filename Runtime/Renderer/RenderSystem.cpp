#include "Runtime/Renderer/RenderSystem.h"

#include "Runtime/Renderer/GpuQueueRetirement.h"
#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Display/DisplayConfig.h"
#include "Runtime/Renderer/Display/DisplayContext.h"
#include "Runtime/Renderer/Core/Renderer.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Resource/RenderResourceServices.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/Renderer/Core/RendererConfig.h"
#include "Runtime/Renderer/Core/ShaderSourcePolicy.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"
#include "Runtime/RHI/DX12/Debug/DX12BarrierDebug.h"
#include "Runtime/RHI/DX12/Debug/DX12DebugSettings.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/Interface/RHICommandQueue.h"
#include "Runtime/RHI/Interface/RHIDescriptorAllocator.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIFence.h"
#include "Runtime/RHI/Interface/RHIImGui.h"
#include "Runtime/RHI/Interface/RHIBindlessTextureAllocator.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include "imgui.h"

#include <array>

namespace
{
// Scene load records every mesh and texture mip chain into one upload buffer before it resets.
constexpr size_t kUploadBufferCapacityBytes = 256 * 1024 * 1024;
constexpr size_t kStagingUploaderCapacityBytes = 64 * 1024 * 1024;
constexpr uint32_t kTransientDescriptorCount = 2048;
constexpr uint32_t kPersistentDescriptorCount = 4096;

void AssignCopyFenceValue(Mesh* mesh, uint64_t fenceValue)
{
	if (mesh != nullptr)
	{
		mesh->copyFenceValue = fenceValue;
	}
}

void AssignCopyFenceValue(Texture* texture, uint64_t fenceValue)
{
	if (texture != nullptr)
	{
		texture->copyFenceValue = fenceValue;
	}
}

void AssignUploadedCopyFence(
	RenderResourceServices& resources,
	const UploadedSceneAssets& assets,
	uint64_t fenceValue)
{
	if (fenceValue == 0)
	{
		return;
	}

	MeshSystemServices& meshes = resources.GetMeshServices();
	TextureSystemServices& textures = resources.GetTextureServices();
	for (const UploadedMeshRef& mesh : assets.meshes)
	{
		AssignCopyFenceValue(meshes.GetMesh(mesh.mesh), fenceValue);
	}

	AssignCopyFenceValue(textures.GetTexture(assets.render.baseColor), fenceValue);
	AssignCopyFenceValue(textures.GetTexture(assets.environmentCube), fenceValue);
	for (const SceneModelAsset& model : assets.models)
	{
		if (model.assets == nullptr)
		{
			continue;
		}

		for (const FbxSubmeshRecord& submesh : model.assets->Submeshes())
		{
			AssignCopyFenceValue(meshes.GetMesh(submesh.mesh), fenceValue);
			AssignCopyFenceValue(textures.GetTexture(submesh.baseColor), fenceValue);
			AssignCopyFenceValue(textures.GetTexture(submesh.normal), fenceValue);
			AssignCopyFenceValue(textures.GetTexture(submesh.specular), fenceValue);
			AssignCopyFenceValue(textures.GetTexture(submesh.roughness), fenceValue);
			AssignCopyFenceValue(textures.GetTexture(submesh.metallic), fenceValue);
		}
	}
}
} // namespace

struct RenderSystemImpl
{
	std::unique_ptr<RHIDevice> device{};
	std::unique_ptr<RHIBarrierDebug> barrierDebug{};
	std::unique_ptr<RHICommandQueue> graphicsQueue{};
	std::unique_ptr<RHIFence> frameFence{};
	std::array<std::unique_ptr<RHIGraphicsCommandList>, RHIServices::kFrameCount> commandLists{};
	std::array<std::unique_ptr<RHIUploadBuffer>, RHIServices::kFrameCount> uploadBuffers{};
	std::unique_ptr<RHICommandQueue> copyQueue{};
	std::unique_ptr<RHIFence> copyFence{};
	std::array<std::unique_ptr<RHICopyCommandList>, RHIServices::kCopyCommandListCount> copyCommandLists{};
	std::unique_ptr<RHIStagingUploader> stagingUploader{};
	std::unique_ptr<RHIBindlessTextureAllocator> bindlessTextures{};
	std::unique_ptr<DisplayContext> display{};
	std::unique_ptr<Renderer> renderer{};
};

namespace
{
DX12Device* GetDx12Device(RenderSystemImpl* impl)
{
	if (impl == nullptr || impl->device == nullptr)
	{
		return nullptr;
	}

	return static_cast<DX12Device*>(impl->device.get());
}
} // namespace

RenderSystem::RenderSystem() = default;

RenderSystem::~RenderSystem() = default;

Result<void> RenderSystem::CreateGraphicsResources()
{
	auto queueResult = m_impl->device->CreateCommandQueue();
	if (!queueResult)
	{
		return MakeFail(queueResult.error.code, queueResult.error.message);
	}
	m_impl->graphicsQueue = std::move(queueResult.value);

	auto fenceResult = m_impl->device->CreateFence();
	if (!fenceResult)
	{
		return MakeFail(fenceResult.error.code, fenceResult.error.message);
	}
	m_impl->frameFence = std::move(fenceResult.value);

	auto bindlessResult = m_impl->device->CreateBindlessTextureAllocator(
		kPersistentDescriptorCount,
		kTransientDescriptorCount,
		RHIServices::kFrameCount);
	if (!bindlessResult)
	{
		return MakeFail(bindlessResult.error.code, bindlessResult.error.message);
	}
	m_impl->bindlessTextures = std::move(bindlessResult.value);

	if (auto frameResourcesResult = CreateFrameResources(); !frameResourcesResult)
	{
		return frameResourcesResult;
	}

	m_rhi.graphicsQueue = m_impl->graphicsQueue.get();
	m_rhi.frameFence = m_impl->frameFence.get();
	return MakeOk();
}

Result<void> RenderSystem::CreateAssetUploadResources()
{
	auto queueResult = m_impl->device->CreateCopyCommandQueue();
	if (!queueResult)
	{
		return MakeFail(queueResult.error.code, queueResult.error.message);
	}
	m_impl->copyQueue = std::move(queueResult.value);

	auto fenceResult = m_impl->device->CreateFence();
	if (!fenceResult)
	{
		return MakeFail(fenceResult.error.code, fenceResult.error.message);
	}
	m_impl->copyFence = std::move(fenceResult.value);

	for (uint32_t listIndex = 0; listIndex < RHIServices::kCopyCommandListCount; ++listIndex)
	{
		auto commandListResult = m_impl->device->CreateCopyCommandList();
		if (!commandListResult)
		{
			return MakeFail(commandListResult.error.code, commandListResult.error.message);
		}
		m_impl->copyCommandLists[listIndex] = std::move(commandListResult.value);
		m_rhi.copyCommandListContexts[listIndex].copyCommandList = m_impl->copyCommandLists[listIndex].get();
		m_rhi.copyCommandListContexts[listIndex].copyListIndex = listIndex;
	}

	auto stagingResult = m_impl->device->CreateStagingUploader(kStagingUploaderCapacityBytes);
	if (!stagingResult)
	{
		return MakeFail(stagingResult.error.code, stagingResult.error.message);
	}
	m_impl->stagingUploader = std::move(stagingResult.value);

	m_rhi.copyQueue = m_impl->copyQueue.get();
	m_rhi.copyFence = m_impl->copyFence.get();
	m_rhi.stagingUploader = m_impl->stagingUploader.get();
	return MakeOk();
}

Result<void> RenderSystem::CreateFrameResources()
{
	for (uint32_t frameIndex = 0; frameIndex < RHIServices::kFrameCount; ++frameIndex)
	{
		auto commandListResult = m_impl->device->CreateCommandList();
		if (!commandListResult)
		{
			return MakeFail(commandListResult.error.code, commandListResult.error.message);
		}
		m_impl->commandLists[frameIndex] = std::move(commandListResult.value);

		auto uploadBufferResult = m_impl->device->CreateUploadBuffer(kUploadBufferCapacityBytes);
		if (!uploadBufferResult)
		{
			return MakeFail(uploadBufferResult.error.code, uploadBufferResult.error.message);
		}
		m_impl->uploadBuffers[frameIndex] = std::move(uploadBufferResult.value);

		if (m_impl->bindlessTextures == nullptr)
		{
			return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
				"RenderSystem requires a bindless texture allocator");
		}

		FrameContext& frameContext = m_rhi.frameContexts[frameIndex];
		frameContext.frameIndex = frameIndex;
		frameContext.fenceValue = 0;
		frameContext.graphicsCommandList = m_impl->commandLists[frameIndex].get();
		frameContext.uploadBuffer = m_impl->uploadBuffers[frameIndex].get();
		frameContext.transientDescriptors = m_impl->bindlessTextures->GetTransientAllocator(frameIndex);
		frameContext.bindlessTextures = m_impl->bindlessTextures.get();
	}

	return MakeOk();
}


void RenderSystem::EndBarrierFrame()
{
	if (m_rhi.barrierDebug != nullptr)
	{
		m_rhi.barrierDebug->EndFrame();
	}
}

void RenderSystem::DiscardRecording(FrameContext& frameContext)
{
	RHIGraphicsCommandList* commandList = frameContext.graphicsCommandList;
	if (commandList != nullptr && commandList->IsRecording())
	{
		commandList->Close();
	}
	EndBarrierFrame();
	m_recording = false;
	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->RevertDeferredDeletionFence(m_rhi.frameFence);
	}
}

Result<void> RenderSystem::Initialize(
	HWND hwnd,
	uint32_t width,
	uint32_t height,
	const RenderSystemConfig& config)
{
	if (hwnd == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem requires a valid window handle");
	}

	if (width == 0 || height == 0)
	{
		return FailRuntime(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem requires non-zero client dimensions");
	}

	if (config.renderer.shaderRoot.empty() || config.renderer.assetsRoot.empty())
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem requires shader and asset roots");
	}

	m_config = config;
	m_impl = std::make_unique<RenderSystemImpl>();

	DX12DebugSettingsData::LoadFromFile(m_config.dx12DebugConfigPath);

	m_impl->device = std::make_unique<DX12Device>();
	m_impl->barrierDebug = std::make_unique<DX12BarrierDebug>();
	if (auto initResult = m_impl->device->Initialize(); !initResult)
	{
		Shutdown();
		return initResult;
	}

	m_rhi.device = m_impl->device.get();
	m_rhi.barrierDebug = m_impl->barrierDebug.get();
	m_rhi.currentFrameSlot = 0;

	if (auto graphicsResult = CreateGraphicsResources(); !graphicsResult)
	{
		Shutdown();
		return graphicsResult;
	}


	if (auto uploadResult = CreateAssetUploadResources(); !uploadResult)
	{
		Shutdown();
		return uploadResult;
	}

	DisplayConfig displayConfig{};
	displayConfig.width = width;
	displayConfig.height = height;
	auto displayResult = DisplayContext::Create(
		m_rhi.device,
		m_rhi.graphicsQueue,
		hwnd,
		displayConfig);
	if (!displayResult)
	{
		Shutdown();
		return MakeFail(displayResult.error.code, displayResult.error.message);
	}
	m_impl->display = std::move(displayResult.value);

	m_impl->renderer = std::make_unique<Renderer>();
	RendererConfig rendererConfig = m_config.renderer;
#ifdef AETHER_PRECOMPILED_SHADERS_ONLY
	rendererConfig.shaderSourcePolicy = ShaderSourcePolicy::PrecompiledOnly;
#elif defined(NDEBUG)
	rendererConfig.shaderSourcePolicy = ShaderSourcePolicy::PreferPrecompiled;
#else
	rendererConfig.shaderSourcePolicy = ShaderSourcePolicy::PreferSource;
#endif

	if (auto rendererResult = m_impl->renderer->Initialize(
			m_rhi.device,
			m_impl->bindlessTextures.get(),
			rendererConfig);
		!rendererResult)
	{
		Shutdown();
		return rendererResult;
	}

	m_render.resources = m_impl->renderer->GetResourceServices();
	m_render.shaderRoot = m_config.renderer.shaderRoot;

	RHIImGuiDesc imguiDesc{};
	imguiDesc.hwnd = hwnd;
	imguiDesc.commandQueue = m_rhi.graphicsQueue;
	imguiDesc.framesInFlight = RHIServices::kFrameCount;
	auto imguiResult = m_rhi.device->CreateImGui(imguiDesc);
	if (!imguiResult)
	{
		Shutdown();
		return MakeFail(imguiResult.error.code, imguiResult.error.message);
	}
	m_imgui = std::move(imguiResult.value);
	if (auto srvResult = RefreshViewportSrv(); !srvResult)
	{
		Shutdown();
		return srvResult;
	}
	return MakeOk();
}

void RenderSystem::Shutdown()
{
	ReleaseViewportSrv();
	m_imgui.reset();
	if (m_impl == nullptr)
	{
		return;
	}

	RetireGraphicsQueue(&m_rhi);
	m_render = {};
	m_impl->renderer.reset();
	m_impl->bindlessTextures.reset();
	m_impl->display.reset();
	m_impl.reset();
	m_rhi = {};
	m_recording = false;
}

Result<void> RenderSystem::Resize(uint32_t width, uint32_t height)
{
	if (m_impl == nullptr || m_impl->display == nullptr || width == 0 || height == 0)
	{
		return MakeOk();
	}

	RetireGraphicsQueue(&m_rhi);
	return m_impl->display->Resize(width, height);
}

Result<void> RenderSystem::ResizeView(uint32_t width, uint32_t height)
{
	if (m_impl == nullptr || m_impl->display == nullptr || width == 0 || height == 0)
	{
		return MakeOk();
	}

	if (width == m_impl->display->GetViewWidth() && height == m_impl->display->GetViewHeight())
	{
		return MakeOk();
	}

	RetireGraphicsQueue(&m_rhi);
	auto resized = m_impl->display->ResizeView(width, height);
	auto srv = RefreshViewportSrv();
	if (!resized)
	{
		return resized;
	}
	return srv;
}

void RenderSystem::ReleaseViewportSrv()
{
	if (m_imgui != nullptr && m_viewportSrv.gpu.ptr != 0)
	{
		m_imgui->ReleaseSrv(m_viewportSrv);
	}
	m_viewportSrv = {};
}

Result<void> RenderSystem::RefreshViewportSrv()
{
	ReleaseViewportSrv();
	if (m_imgui == nullptr || m_impl == nullptr || m_impl->display == nullptr || m_rhi.device == nullptr)
	{
		return MakeOk();
	}

	RHITexture* viewportColor = m_impl->display->GetViewportColor();
	if (viewportColor == nullptr)
	{
		return MakeOk();
	}

	if (!m_imgui->AllocateSrv(m_viewportSrv))
	{
		return FailRuntime(LogCategory::RHI, ErrorCode::ResourceCreationFailed,
			"Failed to allocate an ImGui shader resource view for ViewportColor");
	}

	m_rhi.device->WriteShaderResourceView(viewportColor, m_viewportSrv.cpu);
	return MakeOk();
}

Result<FrameContext*> RenderSystem::BeginRecording()
{
	if (m_impl == nullptr || m_rhi.frameFence == nullptr || m_rhi.graphicsQueue == nullptr)
	{
		return FailInternal<FrameContext*>(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::BeginRecording requires an initialized device");
	}

	if (m_recording)
	{
		return FailInternal<FrameContext*>(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::BeginRecording called while a frame is already recording");
	}

	const uint32_t slot = m_rhi.currentFrameSlot;
	FrameContext& frameContext = m_rhi.frameContexts[slot];
	frameContext.frameIndex = slot;

	if (m_rhi.barrierDebug != nullptr)
	{
		m_rhi.barrierDebug->BeginFrame();
	}

	RHIGraphicsCommandList* commandList = frameContext.graphicsCommandList;
	if (commandList == nullptr)
	{
		EndBarrierFrame();
		return FailInternal<FrameContext*>(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem requires a command list");
	}

	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->AdvanceDeferredDeletionFence(m_rhi.frameFence);
	}

	commandList->Reset();
	if (frameContext.uploadBuffer != nullptr)
	{
		frameContext.uploadBuffer->Reset();
	}
	if (frameContext.transientDescriptors != nullptr)
	{
		frameContext.transientDescriptors->Reset();
	}

	m_recording = true;
	return MakeOk(&frameContext);
}

Result<void> RenderSystem::SubmitAndWait()
{
	if (!m_recording)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::SubmitAndWait requires BeginRecording");
	}

	const uint32_t slot = m_rhi.currentFrameSlot;
	FrameContext& frameContext = m_rhi.frameContexts[slot];
	RHIGraphicsCommandList* commandList = frameContext.graphicsCommandList;
	if (commandList == nullptr || !commandList->IsRecording())
	{
		EndBarrierFrame();
		m_recording = false;
		return FailRuntime(LogCategory::Core, ErrorCode::RuntimeError,
			"RenderSystem::SubmitAndWait failed to close the command list");
	}

	commandList->Close();
	if (commandList->IsRecording())
	{
		EndBarrierFrame();
		m_recording = false;
		return FailRuntime(LogCategory::Core, ErrorCode::RuntimeError,
			"RenderSystem::SubmitAndWait failed to close the command list");
	}

	m_rhi.graphicsQueue->ExecuteCommandLists({ commandList });
	const uint64_t fenceValue = m_rhi.graphicsQueue->Signal(m_rhi.frameFence);
	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->CommitDeferredDeletionFence(fenceValue);
	}
	m_rhi.frameFence->WaitCPU(fenceValue);
	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->FlushDeferredDeletions(m_rhi.frameFence);
	}
	frameContext.fenceValue = 0;
	EndBarrierFrame();
	m_recording = false;
	return MakeOk();
}

void RenderSystem::AbortRecording()
{
	if (!m_recording)
	{
		return;
	}

	const uint32_t slot = m_rhi.currentFrameSlot;
	DiscardRecording(m_rhi.frameContexts[slot]);
}

bool RenderSystem::BeginUiFrame()
{
	if (m_imgui == nullptr)
	{
		return false;
	}

	m_imgui->NewFrame();
	return true;
}

UiFrameCapture RenderSystem::EndUiFrame()
{
	UiFrameCapture capture{};
	if (m_imgui == nullptr)
	{
		return capture;
	}

	m_imgui->Render();
	capture.anyWindowHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow);
	capture.wantCaptureMouse = m_imgui->WantCaptureMouse();
	capture.wantCaptureKeyboard = m_imgui->WantCaptureKeyboard();
	return capture;
}

CopyCommandListContext* RenderSystem::AcquireCopyCommandList()
{
	if (m_rhi.copyFence == nullptr || m_rhi.copyQueue == nullptr || m_rhi.copyCommandListContexts.empty())
	{
		return nullptr;
	}

	CopyCommandListContext* oldest = &m_rhi.copyCommandListContexts[0];
	for (CopyCommandListContext& context : m_rhi.copyCommandListContexts)
	{
		if (context.fenceValue < oldest->fenceValue)
		{
			oldest = &context;
		}
	}
	if (oldest->copyCommandList == nullptr)
	{
		return nullptr;
	}

	if (!m_rhi.copyFence->IsComplete(oldest->fenceValue))
	{
		m_rhi.copyFence->WaitCPU(oldest->fenceValue);
	}

	oldest->copyCommandList->Reset();
	if (!oldest->copyCommandList->IsRecording())
	{
		LOG_ERROR(LogCategory::Core, "Copy command list reset failed");
		return nullptr;
	}

	return oldest;
}

uint64_t RenderSystem::SubmitCopyCommandList(CopyCommandListContext& context)
{
	RHICopyCommandList* commandList = context.copyCommandList;
	if (commandList == nullptr || m_rhi.copyQueue == nullptr || m_rhi.copyFence == nullptr || m_rhi.stagingUploader == nullptr)
	{
		return 0;
	}

	commandList->Close();
	if (commandList->IsRecording())
	{
		LOG_ERROR(LogCategory::Core, "Copy command list close failed");
		return 0;
	}

	m_rhi.copyQueue->ExecuteCommandLists({ commandList });
	const uint64_t fenceValue = m_rhi.copyQueue->Signal(m_rhi.copyFence);
	if (fenceValue == 0)
	{
		LOG_ERROR(LogCategory::Core, "Copy queue signal failed");
		return 0;
	}

	context.fenceValue = fenceValue;
	m_rhi.stagingUploader->CloseBatch(fenceValue);
	return fenceValue;
}

Result<void> RenderSystem::UploadPlaceholders()
{
	if (m_render.resources == nullptr || m_impl == nullptr || m_impl->renderer == nullptr || m_rhi.stagingUploader == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::UploadPlaceholders requires render resources and a staging uploader");
	}

	CopyCommandListContext* context = AcquireCopyCommandList();
	if (context == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::UploadPlaceholders requires a copy command list");
	}

	const bool initialized = m_impl->renderer->InitializePlaceholders(
		m_rhi.stagingUploader,
		context->copyCommandList,
		m_rhi.copyFence);
	const uint64_t fenceValue = SubmitCopyCommandList(*context);
	if (!initialized || fenceValue == 0)
	{
		return FailRuntime(LogCategory::Core, ErrorCode::RuntimeError,
			"RenderSystem::UploadPlaceholders failed to submit placeholder copies");
	}

	m_impl->renderer->AssignPlaceholderCopyFence(fenceValue);
	return MakeOk();
}

Result<UploadedSceneAssets> RenderSystem::UploadScene(
	const SceneGpuUpload& upload)
{
	if (m_render.resources == nullptr)
	{
		return FailInternal<UploadedSceneAssets>(
			LogCategory::Core,
			ErrorCode::InvalidArgument,
			"RenderSystem::UploadScene requires render resources");
	}
	if (m_impl->stagingUploader == nullptr || m_rhi.copyFence == nullptr || m_rhi.copyQueue == nullptr)
	{
		return FailInternal<UploadedSceneAssets>(
			LogCategory::Core,
			ErrorCode::InvalidArgument,
			"RenderSystem::UploadScene requires a staging uploader, copy command list, and copy fence");
	}

	CopyCommandListContext* context = AcquireCopyCommandList();
	if (context == nullptr)
	{
		return FailInternal<UploadedSceneAssets>(
			LogCategory::Core,
			ErrorCode::InvalidArgument,
			"RenderSystem::UploadScene requires a copy command list");
	}

	auto uploaded = UploadSceneAssets(
		upload,
		*m_render.resources,
		m_rhi.stagingUploader,
		context->copyCommandList,
		m_rhi.copyFence,
		m_config.renderer.shaderRoot);
	if (uploaded && m_impl->renderer != nullptr)
	{
		m_impl->renderer->SetEnvironmentCube(uploaded.value.environmentCube);
	}

	const uint64_t copyFenceValue = SubmitCopyCommandList(*context);
	if (copyFenceValue == 0)
	{
		return FailRuntime<UploadedSceneAssets>(
			LogCategory::Core,
			ErrorCode::RuntimeError,
			"RenderSystem::UploadScene failed to submit the copy command list");
	}
	if (uploaded)
	{
		AssignUploadedCopyFence(*m_render.resources, uploaded.value, copyFenceValue);
	}

	return uploaded;
}

Result<void> RenderSystem::Render(
	uint32_t viewportWidth,
	uint32_t viewportHeight,
	const RenderFrame& frame)
{
	if (viewportWidth == 0 || viewportHeight == 0)
	{
		return MakeOk();
	}

	if (m_impl == nullptr || m_impl->display == nullptr || m_impl->renderer == nullptr
		|| m_rhi.frameFence == nullptr || m_rhi.graphicsQueue == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem::Render requires an initialized device and display");
	}

	const uint32_t slot = m_rhi.currentFrameSlot;
	FrameContext& frameContext = m_rhi.frameContexts[slot];
	frameContext.frameIndex = slot;

	if (frameContext.fenceValue != 0)
	{
		m_rhi.frameFence->WaitCPU(frameContext.fenceValue);
	}
	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->FlushDeferredDeletions(m_rhi.frameFence);
	}

	if (m_rhi.barrierDebug != nullptr)
	{
		m_rhi.barrierDebug->BeginFrame();
	}

	m_impl->display->BeginFrame(frameContext);
	frameContext.viewportTextureId = m_viewportSrv.gpu.ptr;

	RHIGraphicsCommandList* commandList = frameContext.graphicsCommandList;
	if (commandList == nullptr)
	{
		EndBarrierFrame();
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"RenderSystem requires a command list");
	}

	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->AdvanceDeferredDeletionFence(m_rhi.frameFence);
	}

	commandList->Reset();
	if (frameContext.uploadBuffer != nullptr)
	{
		frameContext.uploadBuffer->Reset();
	}
	if (m_impl->bindlessTextures != nullptr)
	{
		m_impl->bindlessTextures->BeginFrame(slot);
	}
	if (frameContext.transientDescriptors != nullptr)
	{
		frameContext.transientDescriptors->Reset();
	}

	m_recording = true;
	m_impl->renderer->SetFrameContext(&frameContext);
	const uint64_t frameNumber = m_frameNumber;
	++m_frameNumber;
	m_impl->renderer->BeginFrame(frameContext.frameIndex, frameNumber);

	if (!m_impl->renderer->ArePlaceholdersInitialized())
	{
		if (auto placeholderResult = UploadPlaceholders(); !placeholderResult)
		{
			DiscardRecording(frameContext);
			return placeholderResult;
		}
	}

	{
		const RHIScopedDebugEvent frameEvent(commandList, "Frame");
		m_impl->renderer->BuildScene(
			m_rhi.stagingUploader,
			m_rhi.copyCommandListContexts[0].copyCommandList,
			m_rhi.copyFence,
			frame);
		m_impl->renderer->RenderShadow(commandList);
		m_impl->renderer->PrepareIbl(commandList);
		m_impl->display->BeginMainRenderPass(frameContext, commandList);
		m_impl->renderer->Render(commandList);
		m_impl->display->PrepareSceneDepthForRead(frameContext, commandList);
		m_impl->display->BeginViewportPass(frameContext, commandList);
		m_impl->renderer->DrawToneMapping(commandList);
		m_impl->renderer->DrawSceneDepthDebug(commandList);
		m_impl->display->EndViewportPass(frameContext, commandList);
		m_impl->display->BeginBackBufferPass(frameContext, commandList);
		if (m_imgui != nullptr)
		{
			m_imgui->Draw(commandList);
		}
		m_impl->display->EndMainRenderPass(frameContext, commandList);
	}

	if (!commandList->IsRecording())
	{
		EndBarrierFrame();
		m_recording = false;
		return FailRuntime(LogCategory::Core, ErrorCode::RuntimeError,
			"RenderSystem::Render failed to close the command list");
	}

	commandList->Close();
	if (commandList->IsRecording())
	{
		EndBarrierFrame();
		m_recording = false;
		return FailRuntime(LogCategory::Core, ErrorCode::RuntimeError,
			"RenderSystem::Render failed to close the command list");
	}

	const uint64_t copyFenceValue = m_impl->renderer->GetGraphicsCopyFenceValue();
	if (copyFenceValue != 0 && m_rhi.copyFence != nullptr)
	{
		m_rhi.graphicsQueue->WaitGPU(m_rhi.copyFence, copyFenceValue);
	}
	m_rhi.graphicsQueue->ExecuteCommandLists({ commandList });
	frameContext.fenceValue = m_rhi.graphicsQueue->Signal(m_rhi.frameFence);
	if (DX12Device* device = GetDx12Device(m_impl.get()))
	{
		device->CommitDeferredDeletionFence(frameContext.fenceValue);
	}
	m_impl->display->Present(m_config.vsync ? 1u : 0u, 0u);
	EndBarrierFrame();
	m_recording = false;

	m_rhi.currentFrameSlot = (slot + 1) % RHIServices::kFrameCount;
	return MakeOk();
}
