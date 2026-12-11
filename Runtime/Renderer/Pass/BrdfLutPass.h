#pragma once

#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Core/ShaderSourcePolicy.h"

#include <filesystem>
#include <memory>

class PipelineStateCache;
class RHIGraphicsCommandList;
class RHIComputeShader;
class RHIDevice;
class RHIPipelineState;
class RHIRootSignature;
class RHITexture;
class RootSignatureCache;
class ShaderSystemServices;

class BrdfLutPass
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

	// Sample count lives in BRDF_LUT_CS.hlsl. The LUT is written once.
	[[nodiscard]] bool Execute(FrameContext& frameContext, RHIGraphicsCommandList* commandList);

	[[nodiscard]] RHITexture* GetOutput() const noexcept { return m_output.get(); }

private:
	[[nodiscard]] bool EnsureReady();
	[[nodiscard]] bool EnsureOutput(uint32_t width, uint32_t height);

	RHIDevice* m_device = nullptr;
	ShaderSystemServices* m_shaderServices = nullptr;
	RootSignatureCache* m_rootSignatureCache = nullptr;
	PipelineStateCache* m_pipelineStateCache = nullptr;
	std::filesystem::path m_shaderRoot{};
	std::filesystem::path m_compiledShaderRoot{};
	ShaderSourcePolicy m_shaderSourcePolicy = ShaderSourcePolicy::PreferPrecompiled;

	std::unique_ptr<RHIComputeShader> m_computeShader{};
	std::unique_ptr<RHITexture> m_output{};
	RHIRootSignature* m_rootSignature = nullptr;
	RHIPipelineState* m_pipelineState = nullptr;
	uint32_t m_uavRootParameter = 0;
	uint32_t m_uavTableCount = 0;
	uint32_t m_uavTableOffset = 0;
	bool m_ready = false;
	bool m_failed = false;
	bool m_generated = false;
};
