#include "Runtime/Renderer/Pass/OpaqueMeshPass.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Pass/FrameConstantsBinder.h"
#include "Runtime/Renderer/Pass/ObjectConstantsBinder.h"
#include "Runtime/Renderer/Pipeline/BindlessTextureTable.h"
#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"

namespace
{
constexpr uint32_t kTriangleListTopology = 4;
} // namespace

void OpaqueMeshPass::Execute(
	FrameContext& frameContext,
	RHIGraphicsCommandList* commandList,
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

	struct DrawableItem
	{
		const RenderItem* item = nullptr;
		Mesh* mesh = nullptr;
		Material* material = nullptr;
		MaterialInstance* instance = nullptr;
		RHIRootSignature* rootSignature = nullptr;
		RHIPipelineState* pipelineState = nullptr;
	};

	const auto resolveItem = [&](const RenderItem& item) -> DrawableItem
	{
		DrawableItem drawable{};
		drawable.item = &item;
		drawable.mesh = meshServices.GetMesh(item.mesh);
		drawable.instance = materialServices.GetInstance(item.materialInstance);
		if (drawable.mesh == nullptr || drawable.instance == nullptr)
		{
			return {};
		}

		drawable.material = materialServices.GetMaterial(drawable.instance->material);
		if (drawable.material == nullptr)
		{
			return {};
		}

		drawable.rootSignature = rootSignatureCache.GetRootSignature(drawable.material->rootSignature);
		drawable.pipelineState = pipelineStateCache.GetPipelineState(drawable.material->pipelineState);
		if (drawable.rootSignature == nullptr || drawable.pipelineState == nullptr)
		{
			return {};
		}

		return drawable;
	};

	const RHIScopedDebugEvent passEvent(commandList, "OpaqueMeshPass");
	const RHIRootSignature* boundRootSignature = nullptr;
	bool frameConstantsBound = false;
	if (bindPassConstants)
	{
		for (const RenderItem& item : items)
		{
			const DrawableItem drawable = resolveItem(item);
			if (drawable.material == nullptr || !MaterialUsesPassConstantBuffers(*drawable.material))
			{
				continue;
			}

			commandList->SetRootSignature(drawable.rootSignature);
			BindBindlessTextureTable(commandList, frameContext.bindlessTextures);
			boundRootSignature = drawable.rootSignature;
			frameConstantsBound = frameBinder.Bind(
				frameContext,
				commandList,
				*drawable.material,
				snapshot.frameConstants);
			if (!frameConstantsBound)
			{
				LOG_ERROR(LogCategory::Renderer, "Failed to bind frame constants for opaque pass");
			}
			break;
		}
	}

	for (const RenderItem& item : items)
	{
		const DrawableItem drawable = resolveItem(item);
		if (drawable.material == nullptr || drawable.mesh->vertexBuffer == nullptr || drawable.mesh->indexBuffer == nullptr)
		{
			continue;
		}

		if (item.submeshIndex >= drawable.mesh->submeshes.size())
		{
			continue;
		}

		const bool usesPassConstantBuffers = MaterialUsesPassConstantBuffers(*drawable.material);
		if (drawable.rootSignature != boundRootSignature)
		{
			commandList->SetRootSignature(drawable.rootSignature);
			BindBindlessTextureTable(commandList, frameContext.bindlessTextures);
			boundRootSignature = drawable.rootSignature;
			frameConstantsBound = false;
			if (bindPassConstants && usesPassConstantBuffers)
			{
				frameConstantsBound = frameBinder.Bind(
					frameContext,
					commandList,
					*drawable.material,
					snapshot.frameConstants);
				if (!frameConstantsBound)
				{
					LOG_ERROR(LogCategory::Renderer, "Failed to bind frame constants for opaque pass");
					continue;
				}
			}
		}
		else if (bindPassConstants && usesPassConstantBuffers && !frameConstantsBound)
		{
			continue;
		}

		commandList->SetPipelineState(drawable.pipelineState);

		if (bindPassConstants && usesPassConstantBuffers)
		{
			if (item.objectConstantsIndex >= snapshot.objectConstants.size())
			{
				LOG_ERROR(LogCategory::Renderer, "Render item references missing object constants");
				continue;
			}

			if (!objectBinder.Bind(
					frameContext,
					commandList,
					*drawable.material,
					snapshot.objectConstants[item.objectConstantsIndex]))
			{
				LOG_ERROR(LogCategory::Renderer, "Failed to bind object constants for render item");
				continue;
			}
		}

		if (!materialServices.GetBindCache().Bind(
				frameContext,
				commandList,
				*drawable.material,
				*drawable.instance,
				materialServices.GetTextureServices(),
				shadowMap,
				irradianceMap,
				brdfLut,
				prefilterMap))
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to bind material for render item");
			continue;
		}

		const RHIVertexBufferView vertexBuffers[] = {
			RHIVertexBufferView::FromBuffer(drawable.mesh->vertexBuffer.get()),
		};
		commandList->IASetVertexBuffers(0, vertexBuffers);
		commandList->IASetIndexBuffer(RHIIndexBufferView::FromBuffer(drawable.mesh->indexBuffer.get()));
		commandList->IASetPrimitiveTopology(kTriangleListTopology);

		const SubmeshRange& submesh = drawable.mesh->submeshes[item.submeshIndex];
		commandList->DrawIndexedInstanced(
			submesh.indexCount,
			1,
			submesh.indexStart,
			0,
			0);
	}
}
