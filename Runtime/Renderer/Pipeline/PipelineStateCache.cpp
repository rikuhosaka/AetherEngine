#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Pipeline/GraphicsRootSignature.h"
#include "Runtime/Renderer/Pipeline/PipelineStateHash.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/RHI/Common/RHIPipeline.h"
#include "Runtime/RHI/Interface/RHIDevice.h"

namespace
{
RHIPipelineDesc ToPipelineDesc(
	const RHIPipelineStateLayout& layout,
	RHIRootSignature* rootSignature)
{
	RHIPipelineDesc desc{};
	desc.vertexShader = const_cast<RHIVertexShader*>(layout.vertexShader);
	desc.pixelShader = const_cast<RHIPixelShader*>(layout.pixelShader);
	desc.inputLayout = layout.inputLayout;
	desc.topology = layout.topology;
	desc.raster = layout.raster;
	desc.blend = layout.blend;
	desc.depth = layout.depth;
	desc.numRT = layout.numRT;
	desc.sampleCount = layout.sampleCount;
	desc.dsvFormat = layout.dsvFormat;
	for (uint8_t i = 0; i < layout.numRT; ++i)
	{
		desc.rtvFormats[i] = layout.rtvFormats[i];
	}
	desc.rootSignature = rootSignature;
	desc.DebugName = layout.DebugName;
	return desc;
}

RHIComputePipelineDesc ToComputePipelineDesc(
	const RHIComputePipelineStateLayout& layout,
	RHIRootSignature* rootSignature)
{
	RHIComputePipelineDesc desc{};
	desc.computeShader = const_cast<RHIComputeShader*>(layout.computeShader);
	desc.rootSignature = rootSignature;
	desc.DebugName = layout.DebugName;
	return desc;
}
} // namespace

PipelineStateCache::PipelineStateCache(RHIDevice* device, RootSignatureCache* rootSignatureCache)
	: m_device(device)
	, m_rootSignatureCache(rootSignatureCache)
{
}

PipelineStateCache::~PipelineStateCache() = default;

Result<PipelineStateHandle> PipelineStateCache::GetOrCreatePipelineState(
	const RHIPipelineStateLayout& layout)
{
	const std::uint64_t key = HashPipelineStateLayout(layout);
	const auto found = m_pipelineStateMap.find(key);
	if (found != m_pipelineStateMap.end())
	{
		return MakeOk(found->second);
	}

	if (m_device == nullptr || m_rootSignatureCache == nullptr)
	{
		return FailInternal<PipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"Pipeline state cache is not initialized.");
	}

	auto rootSignatureResult =
		m_rootSignatureCache->GetOrCreateRootSignature(layout.rootSignature);
	if (!rootSignatureResult)
	{
		return MakeFail<PipelineStateHandle>(
			rootSignatureResult.error.code,
			rootSignatureResult.error.message);
	}

	RHIRootSignature* rootSignature =
		m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);
	if (rootSignature == nullptr)
	{
		return FailInternal<PipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::PipelineCreationFailed,
			"Root signature handle is invalid.");
	}

	const RHIPipelineDesc pipelineDesc = ToPipelineDesc(layout, rootSignature);
	auto pipelineStateResult = m_device->CreatePipelineState(pipelineDesc);
	if (!pipelineStateResult)
	{
		return MakeFail<PipelineStateHandle>(
			pipelineStateResult.error.code,
			pipelineStateResult.error.message);
	}

	const PipelineStateHandle handle =
		AddPipelineState(layout, std::move(pipelineStateResult.value));
	m_pipelineStateMap.emplace(key, handle);
	return MakeOk(handle);
}

PipelineStateHandle PipelineStateCache::AddPipelineState(
	const RHIPipelineStateLayout& layout,
	std::unique_ptr<RHIPipelineState> pipelineState)
{
	auto entry = std::make_unique<PipelineStateEntry>();
	entry->layout = layout;
	entry->pipelineState = std::move(pipelineState);
	return m_resourcePool.Add(std::move(entry));
}

RHIPipelineState* PipelineStateCache::GetPipelineState(PipelineStateHandle handle)
{
	const PipelineStateEntry* entry = m_resourcePool.Get(handle);
	if (entry == nullptr)
	{
		return nullptr;
	}
	return entry->pipelineState.get();
}

Result<ComputePipelineStateHandle> PipelineStateCache::GetOrCreateComputePipelineState(
	const RHIComputePipelineStateLayout& layout)
{
	if (layout.computeShader == nullptr)
	{
		return FailInternal<ComputePipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"Compute pipeline state requires a compute shader.");
	}

	if (!IsComputeRootSignatureLayout(layout.rootSignature))
	{
		return FailInternal<ComputePipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"Compute pipeline root signature must not allow the input assembler or deny the compute shader. Use MakeComputeRootSignatureLayout.");
	}

	const std::uint64_t key = HashComputePipelineStateLayout(layout);
	const auto found = m_computePipelineStateMap.find(key);
	if (found != m_computePipelineStateMap.end())
	{
		return MakeOk(found->second);
	}

	if (m_device == nullptr || m_rootSignatureCache == nullptr)
	{
		return FailInternal<ComputePipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"Pipeline state cache is not initialized.");
	}

	auto rootSignatureResult =
		m_rootSignatureCache->GetOrCreateRootSignature(layout.rootSignature);
	if (!rootSignatureResult)
	{
		return MakeFail<ComputePipelineStateHandle>(
			rootSignatureResult.error.code,
			rootSignatureResult.error.message);
	}

	RHIRootSignature* rootSignature =
		m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);
	if (rootSignature == nullptr)
	{
		return FailInternal<ComputePipelineStateHandle>(
			LogCategory::Renderer,
			ErrorCode::PipelineCreationFailed,
			"Root signature handle is invalid.");
	}

	const RHIComputePipelineDesc pipelineDesc = ToComputePipelineDesc(layout, rootSignature);
	auto pipelineStateResult = m_device->CreateComputePipelineState(pipelineDesc);
	if (!pipelineStateResult)
	{
		return MakeFail<ComputePipelineStateHandle>(
			pipelineStateResult.error.code,
			pipelineStateResult.error.message);
	}

	auto entry = std::make_unique<ComputePipelineStateEntry>();
	entry->layout = layout;
	entry->pipelineState = std::move(pipelineStateResult.value);
	const ComputePipelineStateHandle handle = m_computeResourcePool.Add(std::move(entry));
	m_computePipelineStateMap.emplace(key, handle);
	return MakeOk(handle);
}

RHIPipelineState* PipelineStateCache::GetComputePipelineState(ComputePipelineStateHandle handle)
{
	const ComputePipelineStateEntry* entry = m_computeResourcePool.Get(handle);
	if (entry == nullptr)
	{
		return nullptr;
	}
	return entry->pipelineState.get();
}
