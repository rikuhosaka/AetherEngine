#include "Renderer.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Core/RendererPassScheduler.h"
#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/Renderer/Resource/RenderResourceServices.h"
#include "Runtime/Renderer/ShaderSystem/ShaderSystemServices.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"

#include <cassert>

Renderer::Renderer() = default;

Renderer::~Renderer() = default;

Result<void> Renderer::Initialize(
	RHIDevice* device,
	RHIBindlessTextureAllocator* bindlessTextures,
	const RendererConfig& config)
{
	if (device == nullptr || bindlessTextures == nullptr)
	{
		return FailInternal(LogCategory::Renderer, ErrorCode::InvalidArgument,
			"Renderer requires a valid device and bindless texture allocator");
	}

	auto shaderServicesResult = ShaderSystemServices::Create();
	if (!shaderServicesResult)
	{
		LogResult(shaderServicesResult, LogCategory::Renderer);
		return MakeFail(shaderServicesResult.error.code, shaderServicesResult.error.message);
	}
	m_shaderServices = std::move(shaderServicesResult.value);

	m_rootSignatureCache = std::make_unique<RootSignatureCache>(device);
	m_pipelineStateCache = std::make_unique<PipelineStateCache>(device, m_rootSignatureCache.get());

	auto resourceServicesResult = RenderResourceServices::Create(
		device,
		bindlessTextures,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config);
	if (!resourceServicesResult)
	{
		LogResult(resourceServicesResult, LogCategory::Renderer);
		return MakeFail(
			resourceServicesResult.error.code,
			resourceServicesResult.error.message);
	}
	m_resourceServices = std::move(resourceServicesResult.value);

	m_shaderRoot = config.shaderRoot;
	m_visualizeSceneDepth = config.visualizeSceneDepth;
	m_toneMapping.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	m_sceneDepthDebug.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	m_compute.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	m_prefilter.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	m_brdfLut.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	m_skybox.Configure(
		device,
		m_shaderServices.get(),
		m_rootSignatureCache.get(),
		m_pipelineStateCache.get(),
		config.shaderRoot,
		config.compiledShaderRoot,
		config.shaderSourcePolicy);
	if (auto shadowResult = m_shadowDepth.Initialize(
			device,
			m_shaderServices.get(),
			m_rootSignatureCache.get(),
			m_pipelineStateCache.get(),
			config.shaderRoot,
			config.compiledShaderRoot,
			config.shaderSourcePolicy);
		!shadowResult)
	{
		return shadowResult;
	}
	m_scene.SetShaderRoot(m_shaderRoot);
	return MakeOk();
}

void Renderer::SetFrameContext(FrameContext* frameContext)
{
	m_frameContext = frameContext;
}

void Renderer::SetEnvironmentCube(TextureHandle environmentCube)
{
	m_environmentCube = environmentCube;
}

uint64_t Renderer::GetGraphicsCopyFenceValue() const
{
	uint64_t copyFenceValue = m_scene.GetSnapshot().copyFenceValue;
	if (!m_environmentCube.IsValid() || m_resourceServices == nullptr)
	{
		return copyFenceValue;
	}

	const bool skyboxReadsCube = m_scene.GetSnapshot().hasView;
	const bool iblReadsCube = m_irradianceSource != m_environmentCube || m_prefilterSource != m_environmentCube;
	if (!skyboxReadsCube && !iblReadsCube)
	{
		return copyFenceValue;
	}

	const Texture* environment = m_resourceServices->GetTextureServices().GetTexture(m_environmentCube);
	if (environment != nullptr && environment->copyFenceValue > copyFenceValue)
	{
		copyFenceValue = environment->copyFenceValue;
	}
	return copyFenceValue;
}

void Renderer::BeginFrame(uint32_t frameSlot, uint64_t frameNumber)
{
	m_frameIndex = frameSlot;
	m_frameNumber = frameNumber;
	m_sceneBuilt = false;
	m_scene.BeginFrame();
}

bool Renderer::InitializePlaceholders(
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence)
{
	if (m_resourceServices == nullptr || m_shaderRoot.empty())
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::InitializePlaceholders called with invalid state");
		return false;
	}

	return m_scene.InitializePlaceholders(
		*m_resourceServices,
		stagingUploader,
		copyCommandList,
		copyFence,
		m_shaderRoot);
}

void Renderer::AssignPlaceholderCopyFence(uint64_t fenceValue)
{
	if (m_resourceServices == nullptr)
	{
		return;
	}

	m_scene.AssignPlaceholderCopyFence(*m_resourceServices, fenceValue);
}

void Renderer::BuildScene(RHIStagingUploader* stagingUploader, RHICopyCommandList* copyCommandList, RHIFence* copyFence, const RenderFrame& frame)
{
	if (m_frameContext == nullptr || m_resourceServices == nullptr || copyCommandList == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::BuildScene called with invalid state");
		return;
	}
	if (m_shaderRoot.empty())
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::BuildScene called without shader root");
		return;
	}

	m_scene.Build(frame, m_frameIndex, m_frameNumber, stagingUploader, copyCommandList, copyFence, *m_resourceServices);

	m_sceneBuilt = true;
}

void Renderer::EndFrame()
{
}

void Renderer::RenderShadow(RHIGraphicsCommandList* commandList)
{
	if (m_frameContext == nullptr || m_resourceServices == nullptr || commandList == nullptr || !m_sceneBuilt)
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::RenderShadow called with invalid state");
		return;
	}

	m_shadowDepth.Execute(
		*m_frameContext,
		commandList,
		m_scene.GetSnapshot(),
		m_resourceServices->GetMeshServices());
}

void Renderer::PrepareIbl(RHIGraphicsCommandList* commandList)
{
	if (m_frameContext == nullptr || m_resourceServices == nullptr || commandList == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::PrepareIbl called with invalid state");
		return;
	}

	(void)m_brdfLut.Execute(*m_frameContext, commandList);

	if (!m_environmentCube.IsValid())
	{
		return;
	}

	Texture* environment = m_resourceServices->GetTextureServices().GetTexture(m_environmentCube);
	if (environment == nullptr || environment->resource == nullptr)
	{
		return;
	}

	RHITexture* environmentTexture = environment->resource.get();
	if (m_irradianceSource != m_environmentCube)
	{
		if (m_compute.Execute(*m_frameContext, commandList, environmentTexture))
		{
			m_irradianceSource = m_environmentCube;
		}
	}
	if (m_prefilterSource != m_environmentCube)
	{
		if (m_prefilter.Execute(*m_frameContext, commandList, environmentTexture))
		{
			m_prefilterSource = m_environmentCube;
		}
	}
}

void Renderer::Render(RHIGraphicsCommandList* commandList)
{
	if (m_frameContext == nullptr || m_resourceServices == nullptr || commandList == nullptr || !m_sceneBuilt)
	{
		LOG_FATAL(LogCategory::Renderer, "Renderer::Render called with invalid state");
		return;
	}

	if (m_environmentCube.IsValid() && m_scene.GetSnapshot().hasView)
	{
		Texture* environment = m_resourceServices->GetTextureServices().GetTexture(m_environmentCube);
		if (environment != nullptr && environment->resource != nullptr)
		{
			m_skybox.Execute(
				*m_frameContext,
				commandList,
				environment->resource.get(),
				m_scene.GetSnapshot().frameConstants);
		}
	}

	RendererPassScheduler::ExecuteAll(
		*m_frameContext,
		commandList,
		m_scene.GetSnapshot(),
		*m_resourceServices,
		*m_rootSignatureCache,
		*m_pipelineStateCache,
		m_shadowDepth.GetTexture(),
		m_compute.GetOutput(),
		m_brdfLut.GetOutput(),
		m_prefilter.GetOutput());
}

void Renderer::DispatchCompute(RHIGraphicsCommandList* commandList, RHITexture* input)
{
	if (m_frameContext == nullptr || commandList == nullptr || input == nullptr)
	{
		return;
	}

	(void)m_compute.Execute(*m_frameContext, commandList, input);
}

void Renderer::DrawToneMapping(RHIGraphicsCommandList* commandList)
{
	if (m_frameContext == nullptr || commandList == nullptr)
	{
		return;
	}

	m_toneMapping.Execute(*m_frameContext, commandList);
}

void Renderer::DrawSceneDepthDebug(RHIGraphicsCommandList* commandList)
{
	if (!m_visualizeSceneDepth || m_frameContext == nullptr || commandList == nullptr)
	{
		return;
	}

	m_sceneDepthDebug.Execute(*m_frameContext, commandList);
}
