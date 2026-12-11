#include "Runtime/Renderer/Pass/BrdfLutPass.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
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
#include "Runtime/RHI/Common/RHIResource.h"
#include "Runtime/RHI/Common/RHITexture.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIShader.h"
#include "Runtime/RHI/Interface/RHITexture.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"

#include <algorithm>
#include <cctype>

namespace
{
// BRDF_LUT_CS.hlsl の numthreads。リフレクションはグループサイズを返さない。
constexpr uint32_t kThreadGroupX = 8;
constexpr uint32_t kThreadGroupY = 8;
constexpr uint32_t kBrdfLutSize = 512;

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

struct DescriptorTableBinding
{
	uint32_t rootParameter = 0;
	uint32_t count = 0;
	uint32_t offset = 0;
};

bool ReadDescriptorTableBinding(
	const RHIRootSignatureLayout& layout,
	const std::vector<ShaderRootBindingSlot>& slots,
	RHIRootParamType type,
	DescriptorTableBinding& outBinding)
{
	for (const ShaderRootBindingSlot& slot : slots)
	{
		if (slot.RootType != type)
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
		if (range.unbounded || range.count == 0
			|| slot.TableOffset < range.offset
			|| slot.TableOffset >= range.offset + range.count)
		{
			return false;
		}

		outBinding.rootParameter = slot.RootParameterIndex;
		outBinding.count = range.count;
		outBinding.offset = slot.TableOffset - range.offset;
		return true;
	}

	return false;
}

uint32_t ThreadGroupCount(uint32_t dimension, uint32_t groupSize)
{
	return groupSize == 0 ? 0u : (dimension + groupSize - 1u) / groupSize;
}
} // namespace

void BrdfLutPass::Configure(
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

bool BrdfLutPass::Execute(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	if (m_generated)
	{
		return true;
	}
	if (commandList == nullptr)
	{
		return false;
	}
	if (!EnsureReady() || !EnsureOutput(kBrdfLutSize, kBrdfLutSize))
	{
		return false;
	}
	if (frameContext.transientDescriptors == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT pass requires transient descriptors");
		return false;
	}

	const RHIScopedDebugEvent passEvent(commandList, "BrdfLut");
	commandList->ResourceBarrier(m_output.get(), ERHIResourceState::UnorderedAccess);
	commandList->SetTransientDescriptorHeap(frameContext.transientDescriptors);
	commandList->SetPipelineState(m_pipelineState);
	commandList->SetComputeRootSignature(m_rootSignature);

	bool wroteLut = true;
	uint32_t firstDescriptorIndex = UINT32_MAX;
	for (uint32_t element = 0; element < m_uavTableCount; ++element)
	{
		const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
		if (descriptorIndex == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to allocate a BRDF LUT descriptor");
			wroteLut = false;
			break;
		}
		if (element == 0)
		{
			firstDescriptorIndex = descriptorIndex;
		}
		else if (descriptorIndex != firstDescriptorIndex + element)
		{
			LOG_ERROR(LogCategory::Renderer, "BRDF LUT descriptors are not contiguous");
			wroteLut = false;
			break;
		}

		const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
		if (element == m_uavTableOffset)
		{
			m_device->WriteUnorderedAccessView(m_output.get(), cpuHandle);
		}
		else
		{
			m_device->WriteNullUnorderedAccessView(cpuHandle);
		}
	}

	if (wroteLut)
	{
		commandList->SetComputeRootDescriptorTable(
			m_uavRootParameter,
			frameContext.transientDescriptors->GetGpuHandle(firstDescriptorIndex).ptr);
		commandList->Dispatch(
			ThreadGroupCount(kBrdfLutSize, kThreadGroupX),
			ThreadGroupCount(kBrdfLutSize, kThreadGroupY),
			1);
	}

	commandList->ResourceBarrier(m_output.get(), ERHIResourceState::PixelShaderResource);
	m_generated = wroteLut;
	return wroteLut;
}

bool BrdfLutPass::EnsureOutput(uint32_t width, uint32_t height)
{
	if (m_output != nullptr
		&& m_output->GetWidth() == width
		&& m_output->GetHeight() == height
		&& m_output->GetArraySize() == 1
		&& m_output->GetMipLevels() == 1)
	{
		return true;
	}

	RHITextureDesc desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Usage = ERHITextureUsage::UnorderedAccess;
	desc.Format = ERHIFormat::R16G16_FLOAT;
	desc.DebugName = "BrdfLut";

	auto textureResult = m_device->CreateTexture(desc);
	if (!textureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the BRDF LUT texture");
		return false;
	}

	m_output = std::move(textureResult.value);
	m_generated = false;
	return m_output != nullptr;
}

bool BrdfLutPass::EnsureReady()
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
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT pass is not configured");
		m_failed = true;
		return false;
	}

	const std::filesystem::path shaderPath = m_shaderRoot / "BRDF_LUT_CS.hlsl";
	const ResolvedShaderAsset asset = ResolveShaderAssetPath(
		shaderPath,
		m_compiledShaderRoot,
		m_shaderSourcePolicy);

	ShaderCompileDesc compileDesc{};
	compileDesc.FilePath = asset.path;
	compileDesc.Stage = ShaderStage::Compute;
	compileDesc.EntryPoint = shaderPath.stem().string();
	if (!asset.isPrecompiled)
	{
		compileDesc.IncludeDirectories.push_back(shaderPath.parent_path());
	}

	auto bytecodeResult = m_shaderServices->GetBytecodeCache().Acquire(compileDesc);
	if (!bytecodeResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to load the BRDF LUT shader");
		m_failed = true;
		return false;
	}

	ShaderBytecodeCache& bytecodeCache = m_shaderServices->GetBytecodeCache();
	ShaderReflectionCache& reflectionCache = m_shaderServices->GetReflectionCache();
	const ShaderBytecode* bytecode = bytecodeCache.GetBytecode(bytecodeResult.value);
	if (bytecode == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT shader bytecode is missing");
		m_failed = true;
		return false;
	}

	auto reflectionResult = reflectionCache.GetOrReflect(
		bytecodeResult.value,
		bytecodeCache,
		ShaderStage::Compute);
	if (!reflectionResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to reflect the BRDF LUT shader");
		m_failed = true;
		return false;
	}

	const ShaderReflectionData* reflection = reflectionCache.GetData(reflectionResult.value);
	if (reflection == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT shader reflection is missing");
		m_failed = true;
		return false;
	}

	const RHIRootSignatureLayout rootSignatureLayout = MakeComputeRootSignatureLayout();
	const ShaderReflectionData stages[] = { *reflection };
	auto bindingSlotsResult = MapRootSignatureBindings(rootSignatureLayout, stages);
	if (!bindingSlotsResult)
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT shader is incompatible with the compute root signature");
		m_failed = true;
		return false;
	}

	DescriptorTableBinding uavBinding{};
	if (!ReadDescriptorTableBinding(
			rootSignatureLayout,
			bindingSlotsResult.value,
			RHIRootParamType::UAV,
			uavBinding))
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT shader is missing an unordered access binding");
		m_failed = true;
		return false;
	}

	m_uavRootParameter = uavBinding.rootParameter;
	m_uavTableCount = uavBinding.count;
	m_uavTableOffset = uavBinding.offset;

	auto rootSignatureResult = m_rootSignatureCache->GetOrCreateRootSignature(rootSignatureLayout);
	if (!rootSignatureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the BRDF LUT root signature");
		m_failed = true;
		return false;
	}
	m_rootSignature = m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);

	auto computeShaderResult = m_device->CreateComputeShader(std::span<const std::byte>(bytecode->Data));
	if (!computeShaderResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the BRDF LUT shader object");
		m_failed = true;
		return false;
	}
	m_computeShader = std::move(computeShaderResult.value);

	RHIComputePipelineStateLayout pipelineLayout{};
	pipelineLayout.computeShader = m_computeShader.get();
	pipelineLayout.rootSignature = rootSignatureLayout;
	pipelineLayout.DebugName = "BrdfLut";

	auto pipelineStateResult = m_pipelineStateCache->GetOrCreateComputePipelineState(pipelineLayout);
	if (!pipelineStateResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the BRDF LUT pipeline");
		m_failed = true;
		return false;
	}
	m_pipelineState = m_pipelineStateCache->GetComputePipelineState(pipelineStateResult.value);
	if (m_rootSignature == nullptr || m_pipelineState == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "BRDF LUT pipeline objects are missing");
		m_failed = true;
		return false;
	}

	m_ready = true;
	return true;
}
