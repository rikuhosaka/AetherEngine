#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Core/RendererConfig.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Pass/BrdfLutPass.h"
#include "Runtime/Renderer/Pass/ComputePass.h"
#include "Runtime/Renderer/Pass/PrefilterPass.h"
#include "Runtime/Renderer/Pass/SceneDepthDebugPass.h"
#include "Runtime/Renderer/Pass/ShadowDepthPass.h"
#include "Runtime/Renderer/Pass/SkyboxPass.h"
#include "Runtime/Renderer/Pass/ToneMappingPass.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"
#include "Runtime/Renderer/Scene/RenderScene.h"

#include <cstdint>
#include <filesystem>
#include <memory>

class PipelineStateCache;
class RHIBindlessTextureAllocator;
class RHIDevice;
class RHIGraphicsCommandList;
class RHIFence;
class RHIStagingUploader;
class RHICopyCommandList;
class RenderResourceServices;
class RootSignatureCache;
class ShaderSystemServices;

class Renderer
{
public:
	Renderer();
	~Renderer();

	Result<void> Initialize(
		RHIDevice* device,
		RHIBindlessTextureAllocator* bindlessTextures,
		const RendererConfig& config);
	void SetFrameContext(FrameContext* frameContext);
	void SetEnvironmentCube(TextureHandle environmentCube);

	void BeginFrame(uint32_t frameSlot, uint64_t frameNumber);
	void BuildScene(
		RHIStagingUploader* stagingUploader, 
		RHICopyCommandList* copyCommandList, 
		RHIFence* copyFence, 
		const RenderFrame& frame);
	void RenderShadow(RHIGraphicsCommandList* commandList);
	void PrepareIbl(RHIGraphicsCommandList* commandList);
	void Render(RHIGraphicsCommandList* commandList);
	void DrawToneMapping(RHIGraphicsCommandList* commandList);
	void DrawSceneDepthDebug(RHIGraphicsCommandList* commandList);
	void DispatchCompute(RHIGraphicsCommandList* commandList, RHITexture* input);
	void EndFrame();

	[[nodiscard]] RHITexture* GetComputeOutput() const noexcept { return m_compute.GetOutput(); }
	[[nodiscard]] RHITexture* GetPrefilterOutput() const noexcept { return m_prefilter.GetOutput(); }
	[[nodiscard]] RHITexture* GetBrdfLut() const noexcept { return m_brdfLut.GetOutput(); }

	[[nodiscard]] bool IsSceneBuilt() const noexcept { return m_sceneBuilt; }
	[[nodiscard]] bool ArePlaceholdersInitialized() const noexcept { return m_scene.ArePlaceholdersInitialized(); }
	[[nodiscard]] bool InitializePlaceholders(
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence);
	void AssignPlaceholderCopyFence(uint64_t fenceValue);
	// Copy fence the graphics queue must wait for before executing this frame's command list.
	[[nodiscard]] uint64_t GetGraphicsCopyFenceValue() const;

	[[nodiscard]] RenderScene& GetScene() noexcept { return m_scene; }
	[[nodiscard]] const RenderScene& GetScene() const noexcept { return m_scene; }

	[[nodiscard]] RenderResourceServices* GetResourceServices() noexcept { return m_resourceServices.get(); }
	[[nodiscard]] ShaderSystemServices* GetShaderServices() noexcept { return m_shaderServices.get(); }
	[[nodiscard]] RootSignatureCache* GetRootSignatureCache() noexcept { return m_rootSignatureCache.get(); }
	[[nodiscard]] PipelineStateCache* GetPipelineStateCache() noexcept { return m_pipelineStateCache.get(); }

private:
	std::unique_ptr<ShaderSystemServices> m_shaderServices{};
	std::unique_ptr<RootSignatureCache> m_rootSignatureCache{};
	std::unique_ptr<PipelineStateCache> m_pipelineStateCache{};
	std::unique_ptr<RenderResourceServices> m_resourceServices{};

	FrameContext* m_frameContext = nullptr;
	RenderScene m_scene{};

	std::filesystem::path m_shaderRoot{};
	SceneDepthDebugPass m_sceneDepthDebug{};
	ToneMappingPass m_toneMapping{};
	ShadowDepthPass m_shadowDepth{};
	ComputePass m_compute{};
	PrefilterPass m_prefilter{};
	BrdfLutPass m_brdfLut{};
	SkyboxPass m_skybox{};
	TextureHandle m_environmentCube{};
	TextureHandle m_irradianceSource{};
	TextureHandle m_prefilterSource{};
	uint32_t m_frameIndex = 0;
	uint64_t m_frameNumber = 0;
	bool m_sceneBuilt = false;
	bool m_visualizeSceneDepth = false;
};
