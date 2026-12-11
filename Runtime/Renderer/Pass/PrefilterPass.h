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

class PrefilterPass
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

	// One dispatch per mip. Returns false when the cube was not fully written.
	[[nodiscard]] bool Execute(
		FrameContext& frameContext,
		RHIGraphicsCommandList* commandList,
		RHITexture* input);

	[[nodiscard]] RHITexture* GetOutput() const noexcept { return m_output.get(); }

private:
	[[nodiscard]] bool EnsureReady();
	[[nodiscard]] bool EnsureOutput(uint32_t width, uint32_t height, uint32_t arraySize, uint32_t mipLevels);
	[[nodiscard]] bool DispatchMips(FrameContext& frameContext, RHIGraphicsCommandList* commandList, RHITexture* input);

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
	uint32_t m_cbvRootParameter = 0;
	uint32_t m_srvRootParameter = 0;
	uint32_t m_srvTableCount = 0;
	uint32_t m_srvTableOffset = 0;
	uint32_t m_uavRootParameter = 0;
	uint32_t m_uavTableCount = 0;
	uint32_t m_uavTableOffset = 0;
	bool m_ready = false;
	bool m_failed = false;
};
