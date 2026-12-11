#include "Runtime/Renderer/Pass/SkyboxPass.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Pipeline/BindlessTextureTable.h"
#include "Runtime/Renderer/Pipeline/GraphicsRootSignature.h"
#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/Renderer/Pipeline/ShaderRootLayoutBuilder.h"
#include "Runtime/Renderer/ShaderSystem/Cache/ShaderBytecodeCache.h"
#include "Runtime/Renderer/ShaderSystem/Cache/ShaderReflectionCache.h"
#include "Runtime/Renderer/ShaderSystem/Compiler/ShaderCompileDesc.h"
#include "Runtime/Renderer/ShaderSystem/Compiler/ShaderType.h"
#include "Runtime/Renderer/ShaderSystem/ShaderSystemServices.h"
#include "Runtime/RHI/Common/RHIPipelineStateLayout.h"
#include "Runtime/RHI/Interface/RHITexture.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIShader.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
constexpr uint32_t kTriangleListTopology = 4;

struct ResolvedShaderAsset
{
	std::filesystem::path path{};
	bool isPrecompiled = false;
};

bool IsPrecompiledShaderExtension(const std::filesystem::path& path)
{
	std::string extension = path.extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch) {
		return static_cast<char>(std::tolower(ch));
	});
	return extension == ".cso";
}

bool PathExists(const std::filesystem::path& path)
{
	std::error_code errorCode{};
	return std::filesystem::exists(path, errorCode);
}

ResolvedShaderAsset ResolveShaderAssetPath(
	const std::filesystem::path& sourcePath,
	const std::filesystem::path& compiledShaderRoot,
	ShaderSourcePolicy policy)
{
	if (IsPrecompiledShaderExtension(sourcePath))
	{
		return { sourcePath, true };
	}

	const std::filesystem::path csoPath = compiledShaderRoot.empty()
		? std::filesystem::path{}
		: compiledShaderRoot / (sourcePath.stem().string() + ".cso");
	const bool csoExists = !csoPath.empty() && PathExists(csoPath);
	const bool hlslExists = PathExists(sourcePath);

	switch (policy)
	{
	case ShaderSourcePolicy::PrecompiledOnly:
		return { csoPath, true };
	case ShaderSourcePolicy::SourceOnly:
		return { sourcePath, false };
	case ShaderSourcePolicy::PreferPrecompiled:
		if (csoExists)
		{
			return { csoPath, true };
		}
		return { sourcePath, false };
	case ShaderSourcePolicy::PreferSource:
		if (hlslExists)
		{
			return { sourcePath, false };
		}
		if (csoExists)
		{
			return { csoPath, true };
		}
		return { sourcePath, false };
	}

	return { sourcePath, false };
}

bool ReadTableBinding(
	const RHIRootSignatureLayout& layout,
	const std::vector<ShaderRootBindingSlot>& slots,
	RHIRootParamType type,
	uint32_t shaderRegister,
	uint32_t& rootParameter,
	uint32_t& tableCount,
	uint32_t& tableOffset)
{
	for (const ShaderRootBindingSlot& slot : slots)
	{
		if (slot.RootType != type || slot.Register != shaderRegister)
		{
			continue;
		}
		if (slot.RootParameterIndex >= layout.parameters.size())
		{
			return false;
		}

		const RHIRootParameterDesc& parameter = layout.parameters[slot.RootParameterIndex];
		if (parameter.kind != RHIRootParameterKind::DescriptorTable
			|| slot.RangeIndex >= parameter.ranges.size())
		{
			return false;
		}

		const RHIRootDescriptorRange& range = parameter.ranges[slot.RangeIndex];
		if (range.count == 0
			|| slot.TableOffset < range.offset
			|| slot.TableOffset >= range.offset + range.count)
		{
			return false;
		}

		rootParameter = slot.RootParameterIndex;
		tableCount = range.count;
		tableOffset = slot.TableOffset - range.offset;
		return true;
	}

	return false;
}

bool ReadRootConstantBuffer(
	const RHIRootSignatureLayout& layout,
	const std::vector<ShaderRootBindingSlot>& slots,
	uint32_t shaderRegister,
	uint32_t& rootParameter)
{
	for (const ShaderRootBindingSlot& slot : slots)
	{
		if (slot.IsRootConstants
			|| slot.RootType != RHIRootParamType::CBV
			|| slot.Register != shaderRegister
			|| slot.Space != 0)
		{
			continue;
		}
		if (slot.RootParameterIndex >= layout.parameters.size())
		{
			return false;
		}

		const RHIRootParameterDesc& parameter = layout.parameters[slot.RootParameterIndex];
		if (parameter.kind != RHIRootParameterKind::RootCBV)
		{
			return false;
		}

		rootParameter = slot.RootParameterIndex;
		return true;
	}

	return false;
}
} // namespace

void SkyboxPass::Configure(
	RHIDevice* device,
	ShaderSystemServices* shaderServices,
	RootSignatureCache* rootSignatureCache,
	PipelineStateCache* pipelineStateCache,
	const std::filesystem::path& shaderRoot,
	const std::filesystem::path& compiledShaderRoot,
	ShaderSourcePolicy shaderSourcePolicy)
{
	m_device = device;
	m_shaderServices = shaderServices;
	m_rootSignatureCache = rootSignatureCache;
	m_pipelineStateCache = pipelineStateCache;
	m_shaderRoot = shaderRoot;
	m_compiledShaderRoot = compiledShaderRoot;
	m_shaderSourcePolicy = shaderSourcePolicy;
}

void SkyboxPass::Execute(
	FrameContext& frameContext,
	RHIGraphicsCommandList* commandList,
	RHITexture* environment,
	const FrameConstants& frameConstants)
{
	if (commandList == nullptr || environment == nullptr || environment->GetArraySize() != 6)
	{
		return;
	}
	if (!EnsureReady())
	{
		return;
	}
	if (frameContext.transientDescriptors == nullptr || frameContext.uploadBuffer == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox pass requires transient descriptors and an upload buffer");
		return;
	}

	const RHIScopedDebugEvent passEvent(commandList, "Skybox");
	commandList->ResourceBarrier(environment, ERHIResourceState::PixelShaderResource);
	commandList->SetTransientDescriptorHeap(frameContext.transientDescriptors);
	commandList->SetPipelineState(m_pipelineState);
	commandList->SetRootSignature(m_rootSignature);
	BindBindlessTextureTable(commandList, frameContext.bindlessTextures);

	RHIUploadAllocation allocation = frameContext.uploadBuffer->Allocate(sizeof(FrameConstants), 256);
	if (allocation.cpuAddress == nullptr || allocation.gpuVirtualAddress == 0)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to allocate skybox frame constants");
		return;
	}
	std::memcpy(allocation.cpuAddress, &frameConstants, sizeof(FrameConstants));
	commandList->SetGraphicsRootConstantBufferView(m_frameRootParameter, allocation.gpuVirtualAddress);

	uint32_t firstDescriptorIndex = UINT32_MAX;
	for (uint32_t element = 0; element < m_srvTableCount; ++element)
	{
		const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
		if (descriptorIndex == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to allocate a skybox shader resource view");
			return;
		}
		if (element == 0)
		{
			firstDescriptorIndex = descriptorIndex;
		}
		else if (descriptorIndex != firstDescriptorIndex + element)
		{
			LOG_ERROR(LogCategory::Renderer, "Skybox shader resource descriptors are not contiguous");
			return;
		}

		const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
		if (element == m_srvTableOffset)
		{
			m_device->WriteShaderResourceView(environment, cpuHandle);
		}
		else
		{
			m_device->WriteNullShaderResourceView(cpuHandle);
		}
	}

	commandList->SetGraphicsRootDescriptorTable(
		m_srvRootParameter,
		frameContext.transientDescriptors->GetGpuHandle(firstDescriptorIndex).ptr);
	commandList->IASetPrimitiveTopology(kTriangleListTopology);
	commandList->DrawInstanced(3, 1, 0, 0);
}

bool SkyboxPass::EnsureReady()
{
	if (m_ready)
	{
		return true;
	}
	if (m_failed)
	{
		return false;
	}
	if (m_device == nullptr || m_shaderServices == nullptr || !m_shaderServices->IsInitialized()
		|| m_rootSignatureCache == nullptr || m_pipelineStateCache == nullptr || m_shaderRoot.empty())
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox pass is not configured");
		m_failed = true;
		return false;
	}

	const auto acquireBytecode = [this](const std::filesystem::path& sourcePath, ShaderStage stage)
		-> Result<ShaderBytecodeHandle>
	{
		const ResolvedShaderAsset asset = ResolveShaderAssetPath(
			sourcePath,
			m_compiledShaderRoot,
			m_shaderSourcePolicy);
		ShaderCompileDesc compileDesc{};
		compileDesc.FilePath = asset.path;
		compileDesc.Stage = stage;
		compileDesc.EntryPoint = sourcePath.stem().string();
		if (!asset.isPrecompiled)
		{
			compileDesc.IncludeDirectories.push_back(sourcePath.parent_path());
		}
		return m_shaderServices->GetBytecodeCache().Acquire(compileDesc);
	};

	const std::filesystem::path vertexPath = m_shaderRoot / "SkyboxVS.hlsl";
	const std::filesystem::path pixelPath = m_shaderRoot / "SkyboxPS.hlsl";
	auto vsBytecodeResult = acquireBytecode(vertexPath, ShaderStage::Vertex);
	auto psBytecodeResult = acquireBytecode(pixelPath, ShaderStage::Pixel);
	if (!vsBytecodeResult || !psBytecodeResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to load skybox shaders");
		m_failed = true;
		return false;
	}

	ShaderBytecodeCache& bytecodeCache = m_shaderServices->GetBytecodeCache();
	ShaderReflectionCache& reflectionCache = m_shaderServices->GetReflectionCache();
	const ShaderBytecode* vsBytecode = bytecodeCache.GetBytecode(vsBytecodeResult.value);
	const ShaderBytecode* psBytecode = bytecodeCache.GetBytecode(psBytecodeResult.value);
	if (vsBytecode == nullptr || psBytecode == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox shader bytecode is missing");
		m_failed = true;
		return false;
	}

	auto vsReflectionResult = reflectionCache.GetOrReflect(vsBytecodeResult.value, bytecodeCache, ShaderStage::Vertex);
	auto psReflectionResult = reflectionCache.GetOrReflect(psBytecodeResult.value, bytecodeCache, ShaderStage::Pixel);
	if (!vsReflectionResult || !psReflectionResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to reflect skybox shaders");
		m_failed = true;
		return false;
	}

	const ShaderReflectionData* vsReflection = reflectionCache.GetData(vsReflectionResult.value);
	const ShaderReflectionData* psReflection = reflectionCache.GetData(psReflectionResult.value);
	if (vsReflection == nullptr || psReflection == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox shader reflection is missing");
		m_failed = true;
		return false;
	}

	const RHIRootSignatureLayout rootSignatureLayout = MakeGraphicsRootSignatureLayout();
	const ShaderReflectionData stages[] = { *vsReflection, *psReflection };
	auto bindingSlotsResult = MapRootSignatureBindings(rootSignatureLayout, stages);
	if (!bindingSlotsResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox shaders are incompatible with the graphics root signature");
		m_failed = true;
		return false;
	}

	if (!ReadRootConstantBuffer(
			rootSignatureLayout,
			bindingSlotsResult.value,
			0,
			m_frameRootParameter)
		|| !ReadTableBinding(
			rootSignatureLayout,
			bindingSlotsResult.value,
			RHIRootParamType::SRV,
			0,
			m_srvRootParameter,
			m_srvTableCount,
			m_srvTableOffset))
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox shader bindings do not match the graphics root signature");
		m_failed = true;
		return false;
	}

	auto rootSignatureResult = m_rootSignatureCache->GetOrCreateRootSignature(rootSignatureLayout);
	if (!rootSignatureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the skybox root signature");
		m_failed = true;
		return false;
	}
	m_rootSignature = m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);

	auto vertexShaderResult = m_device->CreateVertexShader(std::span<const std::byte>(vsBytecode->Data));
	auto pixelShaderResult = m_device->CreatePixelShader(std::span<const std::byte>(psBytecode->Data));
	if (!vertexShaderResult || !pixelShaderResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create skybox shader objects");
		m_failed = true;
		return false;
	}
	m_vertexShader = std::move(vertexShaderResult.value);
	m_pixelShader = std::move(pixelShaderResult.value);

	RHIPipelineStateLayout pipelineLayout{};
	pipelineLayout.vertexShader = m_vertexShader.get();
	pipelineLayout.pixelShader = m_pixelShader.get();
	pipelineLayout.inputLayout = InputLayoutType::None;
	pipelineLayout.depth = DepthStencilState::DepthNone;
	pipelineLayout.numRT = 1;
	pipelineLayout.rtvFormats[0] = RTV_FORMAT::R16G16B16A16_FLOAT;
	pipelineLayout.dsvFormat = DSV_FORMAT::D32_FLOAT;
	pipelineLayout.raster = RasterizerState::NoCull;
	pipelineLayout.rootSignature = rootSignatureLayout;
	pipelineLayout.DebugName = "Skybox";

	auto pipelineStateResult = m_pipelineStateCache->GetOrCreatePipelineState(pipelineLayout);
	if (!pipelineStateResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the skybox pipeline");
		m_failed = true;
		return false;
	}
	m_pipelineState = m_pipelineStateCache->GetPipelineState(pipelineStateResult.value);
	if (m_rootSignature == nullptr || m_pipelineState == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Skybox pipeline objects are missing");
		m_failed = true;
		return false;
	}

	m_ready = true;
	return true;
}
