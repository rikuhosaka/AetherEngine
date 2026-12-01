#pragma once

#include "Runtime/Core/Containers/ResourcePool.h"
#include "Runtime/Core/Handle/Handle.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Common/RHIPipelineStateLayout.h"
#include "Runtime/RHI/Interface/RHIPipelineState.h"

class RHIDevice;
class RootSignatureCache;

struct PipelineStateEntry
{
	RHIPipelineStateLayout layout{};
	std::unique_ptr<RHIPipelineState> pipelineState{};
};

struct ComputePipelineStateEntry
{
	RHIComputePipelineStateLayout layout{};
	std::unique_ptr<RHIPipelineState> pipelineState{};
};

using PipelineStateHandle = Handle<PipelineStateEntry>;
using ComputePipelineStateHandle = Handle<ComputePipelineStateEntry>;

class PipelineStateCache
{
public:
	PipelineStateCache(RHIDevice* device, RootSignatureCache* rootSignatureCache);
	~PipelineStateCache();

	Result<PipelineStateHandle> GetOrCreatePipelineState(const RHIPipelineStateLayout& layout);
	Result<ComputePipelineStateHandle> GetOrCreateComputePipelineState(
		const RHIComputePipelineStateLayout& layout);
	[[nodiscard]] PipelineStateHandle AddPipelineState(
		const RHIPipelineStateLayout& layout,
		std::unique_ptr<RHIPipelineState> pipelineState);

	[[nodiscard]] RHIPipelineState* GetPipelineState(PipelineStateHandle handle);
	[[nodiscard]] RHIPipelineState* GetComputePipelineState(ComputePipelineStateHandle handle);

private:
	RHIDevice* m_device;
	RootSignatureCache* m_rootSignatureCache;
	std::unordered_map<uint64_t, PipelineStateHandle> m_pipelineStateMap;
	std::unordered_map<uint64_t, ComputePipelineStateHandle> m_computePipelineStateMap;

	ResourcePool<PipelineStateEntry> m_resourcePool;
	ResourcePool<ComputePipelineStateEntry> m_computeResourcePool;
};
