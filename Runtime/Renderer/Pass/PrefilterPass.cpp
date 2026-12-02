#include "Runtime/Renderer/Pass/PrefilterPass.h"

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
#include "Runtime/RHI/Interface/RHICommandList.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIShader.h"
#include "Runtime/RHI/Interface/RHITexture.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
// PrefilterCS.hlsl の numthreads。リフレクションはグループサイズを返さない。
constexpr uint32_t kThreadGroupX = 8;
constexpr uint32_t kThreadGroupY = 8;
constexpr uint32_t kPrefilterFaceSize = 128;
constexpr uint32_t kPrefilterSampleCount = 128;
constexpr uint32_t kConstantBufferBytes = 256;

struct PrefilterConstants
{
	uint32_t outputSize = 0;
	uint32_t sampleCount = kPrefilterSampleCount;
	float roughness = 0.0f;
	uint32_t padding = 0;
};

static_assert(sizeof(PrefilterConstants) == 16);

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

uint32_t MipCount(uint32_t size)
{
	uint32_t count = 0;
	while (size > 0)
	{
		++count;
		size >>= 1;
	}
	return count;
}
} // namespace

void PrefilterPass::Configure(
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

bool PrefilterPass::Execute(
	FrameContext& frameContext,
	RHICommandList* commandList,
	RHITexture* input)
{
	if (commandList == nullptr || input == nullptr || input->GetWidth() == 0 || input->GetHeight() == 0)
	{
		return false;
	}
	if (input->GetArraySize() != 6)
	{
		return false;
	}

	const uint32_t mipCount = MipCount(kPrefilterFaceSize);
	if (!EnsureReady() || !EnsureOutput(kPrefilterFaceSize, kPrefilterFaceSize, 6, mipCount))
	{
		return false;
	}
	if (frameContext.transientDescriptors == nullptr || frameContext.uploadBuffer == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter pass requires transient descriptors and an upload buffer");
		return false;
	}

	const RHIScopedDebugEvent passEvent(commandList, "Prefilter");
	commandList->ResourceBarrier(input, ERHIResourceState::NonPixelShaderResource);
	commandList->ResourceBarrier(m_output.get(), ERHIResourceState::UnorderedAccess);
	commandList->SetTransientDescriptorHeap(frameContext.transientDescriptors);
	commandList->SetPipelineState(m_pipelineState);
	commandList->SetComputeRootSignature(m_rootSignature);

	const bool wroteMips = DispatchMips(frameContext, commandList, input);
	commandList->ResourceBarrier(m_output.get(), ERHIResourceState::PixelShaderResource);
	commandList->ResourceBarrier(input, ERHIResourceState::PixelShaderResource);
	return wroteMips;
}

bool PrefilterPass::DispatchMips(
	FrameContext& frameContext,
	RHICommandList* commandList,
	RHITexture* input)
{
	const auto bindTable = [&](const DescriptorTableBinding& table, bool unorderedAccess, uint32_t mipSlice) -> bool
	{
		uint32_t firstDescriptorIndex = UINT32_MAX;
		for (uint32_t element = 0; element < table.count; ++element)
		{
			const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
			if (descriptorIndex == UINT32_MAX)
			{
				LOG_ERROR(LogCategory::Renderer, "Failed to allocate a prefilter descriptor");
				return false;
			}
			if (element == 0)
			{
				firstDescriptorIndex = descriptorIndex;
			}
			else if (descriptorIndex != firstDescriptorIndex + element)
			{
				LOG_ERROR(LogCategory::Renderer, "Prefilter descriptors are not contiguous");
				return false;
			}

			const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
			if (element == table.offset)
			{
				if (unorderedAccess)
				{
					m_device->WriteUnorderedAccessView(m_output.get(), cpuHandle, mipSlice);
				}
				else
				{
					m_device->WriteShaderResourceView(input, cpuHandle);
				}
			}
			else if (unorderedAccess)
			{
				m_device->WriteNullUnorderedAccessView(cpuHandle);
			}
			else
			{
				m_device->WriteNullShaderResourceView(cpuHandle);
			}
		}

		const GpuDescHandle gpuHandle = frameContext.transientDescriptors->GetGpuHandle(firstDescriptorIndex);
		commandList->SetComputeRootDescriptorTable(table.rootParameter, gpuHandle.ptr);
		return true;
	};

	const DescriptorTableBinding srvTable{
		m_srvRootParameter,
		m_srvTableCount,
		m_srvTableOffset,
	};
	const DescriptorTableBinding uavTable{
		m_uavRootParameter,
		m_uavTableCount,
		m_uavTableOffset,
	};
	if (!bindTable(srvTable, false, 0))
	{
		return false;
	}

	const uint32_t mipCount = m_output->GetMipLevels();
	for (uint32_t mip = 0; mip < mipCount; ++mip)
	{
		const uint32_t faceSize = kPrefilterFaceSize >> mip;
		PrefilterConstants constants{};
		constants.outputSize = faceSize;
		constants.sampleCount = kPrefilterSampleCount;
		constants.roughness = mipCount <= 1
			? 0.0f
			: static_cast<float>(mip) / static_cast<float>(mipCount - 1);

		RHIUploadAllocation allocation = frameContext.uploadBuffer->Allocate(kConstantBufferBytes, kConstantBufferBytes);
		if (allocation.cpuAddress == nullptr)
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to allocate prefilter constants");
			return false;
		}
		std::memset(allocation.cpuAddress, 0, kConstantBufferBytes);
		std::memcpy(allocation.cpuAddress, &constants, sizeof(constants));

		const uint32_t constantDescriptor = frameContext.transientDescriptors->Allocate();
		if (constantDescriptor == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to allocate a prefilter constant buffer view");
			return false;
		}
		m_device->WriteConstantBufferView(
			frameContext.uploadBuffer,
			allocation.offset,
			kConstantBufferBytes,
			frameContext.transientDescriptors->GetCpuHandle(constantDescriptor));
		commandList->SetComputeRootDescriptorTable(
			m_cbvRootParameter,
			frameContext.transientDescriptors->GetGpuHandle(constantDescriptor).ptr);

		if (!bindTable(uavTable, true, mip))
		{
			return false;
		}

		commandList->Dispatch(
			ThreadGroupCount(faceSize, kThreadGroupX),
			ThreadGroupCount(faceSize, kThreadGroupY),
			m_output->GetArraySize());
	}

	return true;
}

bool PrefilterPass::EnsureOutput(uint32_t width, uint32_t height, uint32_t arraySize, uint32_t mipLevels)
{
	if (m_output != nullptr
		&& m_output->GetWidth() == width
		&& m_output->GetHeight() == height
		&& m_output->GetArraySize() == arraySize
		&& m_output->GetMipLevels() == mipLevels)
	{
		return true;
	}

	RHITextureDesc desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = mipLevels;
	desc.ArraySize = arraySize;
	desc.CubeMap = arraySize == 6;
	desc.Usage = ERHITextureUsage::UnorderedAccess;
	desc.Format = ERHIFormat::R16G16B16A16_FLOAT;
	desc.DebugName = "PrefilterMap";

	auto textureResult = m_device->CreateTexture(desc);
	if (!textureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the prefilter output texture");
		return false;
	}

	m_output = std::move(textureResult.value);
	return m_output != nullptr;
}

bool PrefilterPass::EnsureReady()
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
		LOG_ERROR(LogCategory::Renderer, "Prefilter pass is not configured");
		m_failed = true;
		return false;
	}

	const std::filesystem::path shaderPath = m_shaderRoot / "PrefilterCS.hlsl";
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
		LOG_ERROR(LogCategory::Renderer, "Failed to load the prefilter shader");
		m_failed = true;
		return false;
	}

	ShaderBytecodeCache& bytecodeCache = m_shaderServices->GetBytecodeCache();
	ShaderReflectionCache& reflectionCache = m_shaderServices->GetReflectionCache();
	const ShaderBytecode* bytecode = bytecodeCache.GetBytecode(bytecodeResult.value);
	if (bytecode == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter shader bytecode is missing");
		m_failed = true;
		return false;
	}

	auto reflectionResult = reflectionCache.GetOrReflect(
		bytecodeResult.value,
		bytecodeCache,
		ShaderStage::Compute);
	if (!reflectionResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to reflect the prefilter shader");
		m_failed = true;
		return false;
	}

	const ShaderReflectionData* reflection = reflectionCache.GetData(reflectionResult.value);
	if (reflection == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter shader reflection is missing");
		m_failed = true;
		return false;
	}

	const RHIRootSignatureLayout rootSignatureLayout = MakeComputeRootSignatureLayout();
	const ShaderReflectionData stages[] = { *reflection };
	auto bindingSlotsResult = MapRootSignatureBindings(rootSignatureLayout, stages);
	if (!bindingSlotsResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter shader is incompatible with the compute root signature");
		m_failed = true;
		return false;
	}

	const ShaderRootBindingSlot* constantBinding = nullptr;
	for (const ShaderRootBindingSlot& slot : bindingSlotsResult.value)
	{
		if (slot.RootType == RHIRootParamType::CBV && slot.Register == 0 && slot.Space == 0)
		{
			constantBinding = &slot;
			break;
		}
	}
	DescriptorTableBinding srvBinding{};
	DescriptorTableBinding uavBinding{};
	if (constantBinding == nullptr
		|| !ReadDescriptorTableBinding(
			rootSignatureLayout,
			bindingSlotsResult.value,
			RHIRootParamType::SRV,
			srvBinding)
		|| !ReadDescriptorTableBinding(
			rootSignatureLayout,
			bindingSlotsResult.value,
			RHIRootParamType::UAV,
			uavBinding))
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter shader is missing a texture, unordered access, or constant binding");
		m_failed = true;
		return false;
	}

	m_cbvRootParameter = constantBinding->RootParameterIndex;
	m_srvRootParameter = srvBinding.rootParameter;
	m_srvTableCount = srvBinding.count;
	m_srvTableOffset = srvBinding.offset;
	m_uavRootParameter = uavBinding.rootParameter;
	m_uavTableCount = uavBinding.count;
	m_uavTableOffset = uavBinding.offset;

	auto rootSignatureResult = m_rootSignatureCache->GetOrCreateRootSignature(rootSignatureLayout);
	if (!rootSignatureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the prefilter root signature");
		m_failed = true;
		return false;
	}
	m_rootSignature = m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);

	auto computeShaderResult = m_device->CreateComputeShader(std::span<const std::byte>(bytecode->Data));
	if (!computeShaderResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the prefilter shader object");
		m_failed = true;
		return false;
	}
	m_computeShader = std::move(computeShaderResult.value);

	RHIComputePipelineStateLayout pipelineLayout{};
	pipelineLayout.computeShader = m_computeShader.get();
	pipelineLayout.rootSignature = rootSignatureLayout;
	pipelineLayout.DebugName = "Prefilter";

	auto pipelineStateResult = m_pipelineStateCache->GetOrCreateComputePipelineState(pipelineLayout);
	if (!pipelineStateResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the prefilter pipeline");
		m_failed = true;
		return false;
	}
	m_pipelineState = m_pipelineStateCache->GetComputePipelineState(pipelineStateResult.value);
	if (m_rootSignature == nullptr || m_pipelineState == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Prefilter pipeline objects are missing");
		m_failed = true;
		return false;
	}

	m_ready = true;
	return true;
}
