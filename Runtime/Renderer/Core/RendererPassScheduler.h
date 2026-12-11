#pragma once

#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Scene/RenderSceneTypes.h"

class PipelineStateCache;
class RenderResourceServices;
class RootSignatureCache;
class RHIGraphicsCommandList;
class RHITexture;

class RendererPassScheduler
{
public:
	static void ExecuteAll(
		FrameContext& frameContext,
		RHIGraphicsCommandList* commandList,
		const RenderFrameSnapshot& snapshot,
		RenderResourceServices& resources,
		RootSignatureCache& rootSignatureCache,
		PipelineStateCache& pipelineStateCache,
		RHITexture* shadowMap,
		RHITexture* irradianceMap,
		RHITexture* brdfLut,
		RHITexture* prefilterMap);
};
