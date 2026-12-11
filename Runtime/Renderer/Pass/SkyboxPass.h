#pragma once

#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Core/ShaderSourcePolicy.h"
#include "Runtime/Renderer/Scene/RenderViewTypes.h"

#include <filesystem>
#include <memory>

class PipelineStateCache;
class RHIGraphicsCommandList;
class RHIDevice;
class RHIPixelShader;
class RHIPipelineState;
class RHIRootSignature;
class RHITexture;
class RHIVertexShader;
class RootSignatureCache;
class ShaderSystemServices;

class SkyboxPass
{
public:
	void Configure(
		RHIDevice* device,
		ShaderSystemServices* shaderServices,
		RootSignatureCache* rootSignatureCache,
		PipelineStateCache* pipelineStateCache,
		const std::filesystem::path& shaderRoot,
		const std::filesystem::path& compiledShaderRoot,
		ShaderSourcePolicy shaderSourcePolicy);

	void Execute(
		FrameContext& frameContext,
		RHIGraphicsCommandList* commandList,
		RHITexture* environment,
		const FrameConstants& frameConstants);

private:
	[[nodiscard]] bool EnsureReady();

	RHIDevice* m_device = nullptr;
	ShaderSystemServices* m_shaderServices = nullptr;
	RootSignatureCache* m_rootSignatureCache = nullptr;
	PipelineStateCache* m_pipelineStateCache = nullptr;
	std::filesystem::path m_shaderRoot{};
	std::filesystem::path m_compiledShaderRoot{};
	ShaderSourcePolicy m_shaderSourcePolicy = ShaderSourcePolicy::PreferPrecompiled;

	std::unique_ptr<RHIVertexShader> m_vertexShader{};
	std::unique_ptr<RHIPixelShader> m_pixelShader{};
	RHIRootSignature* m_rootSignature = nullptr;
	RHIPipelineState* m_pipelineState = nullptr;
	uint32_t m_frameRootParameter = 0;
	uint32_t m_srvRootParameter = 0;
	uint32_t m_srvTableCount = 0;
	uint32_t m_srvTableOffset = 0;
	bool m_ready = false;
	bool m_failed = false;
};
