#include "Runtime/Renderer/Pass/OpaqueMeshPass.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Pass/FrameConstantsBinder.h"
#include "Runtime/Renderer/Pass/ObjectConstantsBinder.h"
#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/RHI/Interface/RHICommandList.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"

namespace
{
constexpr uint32_t kTriangleListTopology = 4;
} // namespace

void OpaqueMeshPass::Execute(
	FrameContext& frameContext,
	RHICommandList* commandList,
	const RenderFrameSnapshot& snapshot,
	std::span<const RenderItem> items,
	MeshSystemServices& meshServices,
	MaterialSystemServices& materialServices,
	RootSignatureCache& rootSignatureCache,
	PipelineStateCache& pipelineStateCache,
	RHITexture* shadowMap,
	RHITexture* irradianceMap,
	RHITexture* brdfLut,
	RHITexture* prefilterMap)
{
	if (commandList == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "OpaqueMeshPass::Execute called with null command list");
		return;
	}

	RHIDevice* device = materialServices.GetDevice();
	if (device == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "OpaqueMeshPass::Execute requires a valid device");
		return;
	}

	const FrameConstantsBinder frameBinder(device);
	const ObjectConstantsBinder objectBinder(device);
	const bool bindPassConstants = snapshot.hasView && snapshot.hasLighting;

	const RHIScopedDebugEvent passEvent(commandList, "OpaqueMeshPass");
	for (const RenderItem& item : items)
	{
		Mesh* mesh = meshServices.GetMesh(item.mesh);
		MaterialInstance* instance = materialServices.GetInstance(item.materialInstance);
		if (mesh == nullptr || instance == nullptr)
		{
			continue;
		}

		Material* material = materialServices.GetMaterial(instance->material);
		if (material == nullptr)
		{
			continue;
		}

		RHIRootSignature* rootSignature = rootSignatureCache.GetRootSignature(material->rootSignature);
		RHIPipelineState* pipelineState = pipelineStateCache.GetPipelineState(material->pipelineState);
		if (rootSignature == nullptr || pipelineState == nullptr)
		{
			continue;
		}

		commandList->SetPipelineState(pipelineState);
		commandList->SetRootSignature(rootSignature);

		const bool usesPassConstantBuffers = MaterialUsesPassConstantBuffers(*material);
		if (bindPassConstants && usesPassConstantBuffers)
		{
			if (!frameBinder.Bind(frameContext, commandList, *material, snapshot.frameConstants))
			{
				LOG_ERROR(LogCategory::Renderer, "Failed to bind frame constants for render item");
				continue;
			}

			if (item.objectConstantsIndex >= snapshot.objectConstants.size())
			{
				LOG_ERROR(LogCategory::Renderer, "Render item references missing object constants");
				continue;
			}

			if (!objectBinder.Bind(
					frameContext,
					commandList,
					*material,
					snapshot.objectConstants[item.objectConstantsIndex]))
			{
				LOG_ERROR(LogCategory::Renderer, "Failed to bind object constants for render item");
				continue;
			}
		}

		if (!materialServices.GetBindCache().Bind(
				frameContext,
				commandList,
				*material,
				*instance,
				materialServices.GetTextureServices(),
				shadowMap,
				irradianceMap,
				brdfLut,
				prefilterMap))
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to bind material for render item");
			continue;
		}

		if (mesh->vertexBuffer == nullptr || mesh->indexBuffer == nullptr)
		{
			continue;
		}

		const RHIVertexBufferView vertexBuffers[] = {
			RHIVertexBufferView::FromBuffer(mesh->vertexBuffer.get()),
		};
		commandList->IASetVertexBuffers(0, vertexBuffers);
		commandList->IASetIndexBuffer(RHIIndexBufferView::FromBuffer(mesh->indexBuffer.get()));
		commandList->IASetPrimitiveTopology(kTriangleListTopology);

		if (item.submeshIndex >= mesh->submeshes.size())
		{
			continue;
		}

		const SubmeshRange& submesh = mesh->submeshes[item.submeshIndex];
		commandList->DrawIndexedInstanced(
			submesh.indexCount,
			1,
			submesh.indexStart,
			0,
			0);
	}
}
