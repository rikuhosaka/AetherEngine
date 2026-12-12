#pragma once

#include "Runtime/Renderer/RHIServices.h"
#include "Runtime/Renderer/RenderServices.h"
#include "Runtime/Renderer/RenderSystemConfig.h"
#include "Runtime/Renderer/UiFrameCapture.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Scene/RenderSceneTypes.h"
#include "Runtime/Renderer/Scene/SceneAssetUpload.h"
#include "Runtime/RHI/Interface/RHIImGui.h"

#include <Windows.h>

#include <cstdint>
#include <memory>

class FrameContext;
class RenderSystemImpl;
class RHIServices;

class RenderSystem
{
public:
	RenderSystem();
	~RenderSystem();

	Result<void> Initialize(
		HWND hwnd,
		uint32_t width,
		uint32_t height,
		const RenderSystemConfig& config);
	void Shutdown();
	Result<void> Resize(uint32_t width, uint32_t height);
	// シーン用テクスチャと ImGui SRV を、サイズが変わったときだけ作り直す。
	Result<void> ResizeView(uint32_t width, uint32_t height);

	Result<void> Render(
		uint32_t viewportWidth,
		uint32_t viewportHeight,
		const RenderFrame& frame);

	// UI サブシステムの Tick より前に呼ぶ。ImGui が無ければ false。
	[[nodiscard]] bool BeginUiFrame();
	// ウィジェットを描いた後、UiPresent より前に呼ぶ。
	[[nodiscard]] UiFrameCapture EndUiFrame();

	[[nodiscard]] Result<UploadedSceneAssets> UploadScene(
		const SceneGpuUpload& upload);

	Result<FrameContext*> BeginRecording();
	Result<void> SubmitAndWait();
	void AbortRecording();

	[[nodiscard]] RHIServices& GetRHI() noexcept { return m_rhi; }
	[[nodiscard]] const RHIServices& GetRHI() const noexcept { return m_rhi; }
	[[nodiscard]] RenderServices& GetRender() noexcept { return m_render; }
	[[nodiscard]] const RenderServices& GetRender() const noexcept { return m_render; }
	// ImGui::Image に渡す ViewportColor の ImTextureID。未作成なら 0。
	[[nodiscard]] uint64_t GetViewportTextureId() const noexcept { return m_viewportSrv.gpu.ptr; }

private:
	Result<void> CreateGraphicsResources();
	Result<void> CreateAssetUploadResources();
	Result<void> CreateFrameResources();
	void EndBarrierFrame();
	void DiscardRecording(FrameContext& frameContext);
	[[nodiscard]] CopyCommandListContext* AcquireCopyCommandList();
	[[nodiscard]] uint64_t SubmitCopyCommandList(CopyCommandListContext& context);
	Result<void> UploadPlaceholders();
	Result<void> RefreshViewportSrv();
	void ReleaseViewportSrv();

	std::unique_ptr<RenderSystemImpl> m_impl{};
	std::unique_ptr<RHIImGui> m_imgui{};
	RHIImGuiSrv m_viewportSrv{};
	RHIServices m_rhi{};
	RenderServices m_render{};
	RenderSystemConfig m_config{};
	uint64_t m_frameNumber = 0;
	bool m_recording = false;
};
