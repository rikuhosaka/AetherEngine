#include "Runtime/Renderer/Scene/RenderScene.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Math/Matrix.h"
#include "Runtime/Renderer/Scene/FrustumCull.h"
#include "Runtime/Renderer/Scene/RenderConstantsBuild.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Material/MaterialTypes.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Resource/RenderResourceServices.h"
#include "Runtime/Renderer/ShaderSystem/Reflection/ShaderReflectionTypes.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"
#include "Runtime/RHI/Interface/RHIFence.h"

#include <DirectXMath.h>

#include <algorithm>
#include <cctype>
#include <cstring>

namespace
{
constexpr uint32_t kMaterialInstanceCacheUnusedFrameLimit = 3;

bool IsMeshReady(const Mesh* mesh)
{
	return mesh != nullptr && mesh->vertexBuffer != nullptr && mesh->indexBuffer != nullptr;
}

bool IsTextureReady(const Texture* texture)
{
	return texture != nullptr && texture->resource != nullptr;
}

bool IsMaterialReady(const Material* material)
{
	return material != nullptr && material->vertexShader != nullptr && material->pipelineState.IsValid();
}

uint32_t MakeSortKey(MaterialHandle material, MeshHandle mesh)
{
	return (material.Index << 16) | (mesh.Index & 0xFFFFu);
}

bool StringEqualsIgnoreCase(std::string_view left, std::string_view right)
{
	if (left.size() != right.size())
	{
		return false;
	}

	for (size_t index = 0; index < left.size(); ++index)
	{
		const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(left[index])));
		const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(right[index])));
		if (a != b)
		{
			return false;
		}
	}

	return true;
}

bool SlotMatchesBaseColor(std::string_view slotName)
{
	return StringEqualsIgnoreCase(slotName, "basecolor")
		|| StringEqualsIgnoreCase(slotName, "albedo")
		|| StringEqualsIgnoreCase(slotName, "g_texture")
		|| StringEqualsIgnoreCase(slotName, "diffuse");
}

bool SlotMatchesNormal(std::string_view slotName)
{
	return StringEqualsIgnoreCase(slotName, "normal")
		|| StringEqualsIgnoreCase(slotName, "normalmap")
		|| StringEqualsIgnoreCase(slotName, "g_normalmap")
		|| StringEqualsIgnoreCase(slotName, "bump");
}

bool SlotMatchesSpecular(std::string_view slotName)
{
	return StringEqualsIgnoreCase(slotName, "specular")
		|| StringEqualsIgnoreCase(slotName, "specularmap")
		|| StringEqualsIgnoreCase(slotName, "g_specular")
		|| StringEqualsIgnoreCase(slotName, "g_specularmap");
}

bool SlotMatchesRoughness(std::string_view slotName)
{
	return StringEqualsIgnoreCase(slotName, "roughness")
		|| StringEqualsIgnoreCase(slotName, "roughnessmap")
		|| StringEqualsIgnoreCase(slotName, "g_roughness")
		|| StringEqualsIgnoreCase(slotName, "g_roughnessmap");
}

bool SlotMatchesMetallic(std::string_view slotName)
{
	return StringEqualsIgnoreCase(slotName, "metallic")
		|| StringEqualsIgnoreCase(slotName, "metallicmap")
		|| StringEqualsIgnoreCase(slotName, "g_metallic")
		|| StringEqualsIgnoreCase(slotName, "g_metallicmap");
}

TextureHandle ResolveTextureHandle(
	TextureHandle handle,
	TextureSystemServices& textureServices,
	TextureHandle placeholder)
{
	if (!handle.IsValid())
	{
		return placeholder;
	}

	Texture* texture = textureServices.GetTexture(handle);
	if (!IsTextureReady(texture))
	{
		return placeholder;
	}

	return handle;
}

TextureHandle PickOverrideForSlot(
	std::string_view slotName,
	const StoredMaterialParameterOverrides& overrides,
	TextureSystemServices& textureServices,
	TextureHandle albedoPlaceholder,
	TextureHandle normalPlaceholder,
	TextureHandle specularPlaceholder,
	TextureHandle roughnessPlaceholder,
	TextureHandle metallicPlaceholder)
{
	if (SlotMatchesBaseColor(slotName))
	{
		return ResolveTextureHandle(overrides.baseColor, textureServices, albedoPlaceholder);
	}

	if (SlotMatchesNormal(slotName))
	{
		return ResolveTextureHandle(overrides.normal, textureServices, normalPlaceholder);
	}

	if (SlotMatchesSpecular(slotName))
	{
		return ResolveTextureHandle(overrides.specular, textureServices, specularPlaceholder);
	}

	if (SlotMatchesRoughness(slotName))
	{
		return ResolveTextureHandle(overrides.roughness, textureServices, roughnessPlaceholder);
	}

	if (SlotMatchesMetallic(slotName))
	{
		return ResolveTextureHandle(overrides.metallic, textureServices, metallicPlaceholder);
	}

	return albedoPlaceholder;
}

std::vector<TextureHandle> BuildBoundTextures(
	const Material& material,
	const StoredMaterialParameterOverrides& overrides,
	TextureSystemServices& textureServices,
	TextureHandle albedoPlaceholder,
	TextureHandle normalPlaceholder,
	TextureHandle specularPlaceholder,
	TextureHandle roughnessPlaceholder,
	TextureHandle metallicPlaceholder)
{
	std::vector<TextureHandle> boundTextures;
	for (const ShaderRootBindingSlot& slot : material.bindingSlots)
	{
		if (slot.RootType != RHIRootParamType::SRV)
		{
			continue;
		}

		const uint32_t descriptorCount = slot.BindCount == 0 ? 1u : slot.BindCount;
		for (uint32_t element = 0; element < descriptorCount; ++element)
		{
			const uint32_t shaderRegister = slot.Register + element;
			if (IsPassBoundShaderResource(shaderRegister, slot.Space))
			{
				continue;
			}

			const MaterialTextureSlot* textureSlot = nullptr;
			for (const MaterialTextureSlot& candidate : material.textureSlots)
			{
				if (candidate.registerIndex == shaderRegister && candidate.space == slot.Space)
				{
					textureSlot = &candidate;
					break;
				}
			}

			TextureHandle textureHandle = albedoPlaceholder;
			if (textureSlot != nullptr)
			{
				textureHandle = PickOverrideForSlot(
					textureSlot->name,
					overrides,
					textureServices,
					albedoPlaceholder,
					normalPlaceholder,
					specularPlaceholder,
					roughnessPlaceholder,
					metallicPlaceholder);
			}
			else if (shaderRegister != 0)
			{
				textureHandle = ResolveTextureHandle(overrides.normal, textureServices, normalPlaceholder);
			}
			else
			{
				textureHandle = ResolveTextureHandle(overrides.baseColor, textureServices, albedoPlaceholder);
			}

			boundTextures.push_back(textureHandle);
		}
	}

	if (boundTextures.empty())
	{
		boundTextures.push_back(
			ResolveTextureHandle(overrides.baseColor, textureServices, albedoPlaceholder));
	}

	return boundTextures;
}

float ObjectDistanceSquared(const ObjectConstants& constants, const ExtractedView& view)
{
	const DirectX::XMMATRIX world = Aether::Math::LoadMatrixFromHlsl(constants.worldMatrix);
	DirectX::XMFLOAT4X4 stored{};
	DirectX::XMStoreFloat4x4(&stored, world);
	const float deltaX = stored._41 - view.cameraPosition[0];
	const float deltaY = stored._42 - view.cameraPosition[1];
	const float deltaZ = stored._43 - view.cameraPosition[2];
	return (deltaX * deltaX) + (deltaY * deltaY) + (deltaZ * deltaZ);
}

std::vector<std::vector<std::byte>> BuildConstantBuffers(
	const Material& material,
	const StoredMaterialParameterOverrides& overrides)
{
	std::vector<std::vector<std::byte>> constantBuffers;
	constantBuffers.reserve(material.constantLayout.size());
	for (const ShaderConstantBuffer& layout : material.constantLayout)
	{
		constantBuffers.emplace_back(layout.Size, std::byte{ 0 });
	}

	for (const StoredMaterialParameterBlock& block : overrides.parameters)
	{
		if (block.bindingSlot >= constantBuffers.size() || block.data.empty())
		{
			continue;
		}

		std::vector<std::byte>& destination = constantBuffers[block.bindingSlot];
		const size_t copySize = (std::min)(block.data.size(), destination.size());
		std::memcpy(destination.data(), block.data.data(), copySize);
	}

	return constantBuffers;
}

uint32_t BindlessTextureIndex(
	TextureSystemServices& textureServices,
	TextureHandle handle,
	TextureHandle placeholder)
{
	const TextureHandle resolved = handle.IsValid() ? handle : placeholder;
	const Texture* texture = textureServices.GetTexture(resolved);
	if (texture == nullptr)
	{
		return 0;
	}
	return texture->bindlessIndex;
}

void WriteBindlessTextureIndices(
	const Material& material,
	std::vector<std::vector<std::byte>>& constantBuffers,
	TextureSystemServices& textureServices,
	const StoredMaterialParameterOverrides& overrides,
	TextureHandle albedoPlaceholder,
	TextureHandle normalPlaceholder,
	TextureHandle roughnessPlaceholder,
	TextureHandle metallicPlaceholder)
{
	constexpr size_t kIndexOffset = 32;
	constexpr size_t kIndexBytes = sizeof(uint32_t) * 4;
	for (size_t layoutIndex = 0;
		layoutIndex < material.constantLayout.size() && layoutIndex < constantBuffers.size();
		++layoutIndex)
	{
		const ShaderConstantBuffer& layout = material.constantLayout[layoutIndex];
		if (layout.Register != RenderRegisters::MaterialConstants || layout.Space != 0)
		{
			continue;
		}

		std::vector<std::byte>& constants = constantBuffers[layoutIndex];
		if (constants.size() < kIndexOffset + kIndexBytes)
		{
			continue;
		}

		uint32_t* indices = reinterpret_cast<uint32_t*>(constants.data() + kIndexOffset);
		indices[0] = BindlessTextureIndex(textureServices, overrides.baseColor, albedoPlaceholder);
		indices[1] = BindlessTextureIndex(textureServices, overrides.normal, normalPlaceholder);
		indices[2] = BindlessTextureIndex(textureServices, overrides.roughness, roughnessPlaceholder);
		indices[3] = BindlessTextureIndex(textureServices, overrides.metallic, metallicPlaceholder);
	}
}

bool ParameterBlocksEqual(
	std::span<const StoredMaterialParameterBlock> left,
	std::span<const StoredMaterialParameterBlock> right)
{
	if (left.size() != right.size())
	{
		return false;
	}

	for (size_t index = 0; index < left.size(); ++index)
	{
		if (left[index].bindingSlot != right[index].bindingSlot || left[index].data != right[index].data)
		{
			return false;
		}
	}

	return true;
}

bool OverridesEqual(
	const StoredMaterialParameterOverrides& left,
	const StoredMaterialParameterOverrides& right)
{
	if (left.baseColor != right.baseColor || left.normal != right.normal || left.specular != right.specular
		|| left.roughness != right.roughness || left.metallic != right.metallic)
	{
		return false;
	}

	return ParameterBlocksEqual(left.parameters, right.parameters);
}

bool VectorsEqual(std::span<const TextureHandle> left, std::span<const TextureHandle> right)
{
	if (left.size() != right.size())
	{
		return false;
	}

	for (size_t index = 0; index < left.size(); ++index)
	{
		if (left[index] != right[index])
		{
			return false;
		}
	}

	return true;
}

bool ConstantBuffersEqual(
	std::span<const std::vector<std::byte>> left,
	std::span<const std::vector<std::byte>> right)
{
	if (left.size() != right.size())
	{
		return false;
	}

	for (size_t index = 0; index < left.size(); ++index)
	{
		if (left[index] != right[index])
		{
			return false;
		}
	}

	return true;
}

} // namespace

bool RenderScene::InitializePlaceholders(
	RenderResourceServices& resources,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence,
	const std::filesystem::path& shaderRoot)
{
	std::string error;
	const bool initialized = m_placeholders.EnsureInitialized(
		resources,
		stagingUploader,
		copyCommandList,
		copyFence,
		shaderRoot,
		&error);
	if (!initialized)
	{
		LOG_ERROR(LogCategory::Renderer, error.empty() ? "Failed to initialize render placeholders" : error);
	}
	return initialized;
}

void RenderScene::AssignPlaceholderCopyFence(RenderResourceServices& resources, uint64_t fenceValue)
{
	m_placeholders.AssignCopyFence(resources, fenceValue);
}

void RenderScene::BeginFrame()
{
	m_snapshot.opaqueItems.clear();
	m_snapshot.shadowItems.clear();
	m_snapshot.transparentItems.clear();
	m_snapshot.objectConstants.clear();
	m_snapshot.hasView = false;
	m_snapshot.hasLighting = false;
	m_snapshot.hasShadowLight = false;
	m_snapshot.copyFenceValue = 0;
}

void RenderScene::Build(
	const RenderFrame& frame,
	uint32_t frameSlot,
	uint64_t frameNumber,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence,
	RenderResourceServices& resources)
{
	m_snapshot.frameIndex = frameSlot;
	m_snapshot.opaqueItems.clear();
	m_snapshot.shadowItems.clear();
	m_snapshot.transparentItems.clear();
	m_snapshot.objectConstants.clear();
	m_snapshot.view = frame.view;
	m_snapshot.lighting = frame.lighting;
	m_snapshot.hasView = true;
	m_snapshot.hasLighting = true;
	BuildFrameConstants(m_snapshot.view, m_snapshot.lighting, m_snapshot.frameConstants);
	m_snapshot.hasShadowLight = false;
	m_snapshot.copyFenceValue = 0;
	for (uint32_t lightIndex = 0; lightIndex < m_snapshot.frameConstants.lightCount; ++lightIndex)
	{
		if (m_snapshot.frameConstants.lights[lightIndex].spotAndShadow[2] >= 0.0f)
		{
			m_snapshot.hasShadowLight = true;
			break;
		}
	}

	std::string placeholderError;
	if (!m_placeholders.EnsureInitialized(
			resources,
			stagingUploader,
			copyCommandList,
			copyFence,
			m_shaderRoot,
			&placeholderError))
	{
		LOG_ERROR(LogCategory::Renderer,
			placeholderError.empty() ? "Failed to initialize render placeholders" : placeholderError);
		return;
	}

	const RenderPlaceholderResources& placeholders = m_placeholders.Get();
	MeshSystemServices& meshServices = resources.GetMeshServices();
	TextureSystemServices& textureServices = resources.GetTextureServices();
	MaterialSystemServices& materialServices = resources.GetMaterialServices();
	const ViewFrustum viewFrustum = MakeViewFrustum(m_snapshot.view.viewProjectionMatrix);
	const ViewFrustum lightFrustum = MakeViewFrustum(m_snapshot.frameConstants.lightViewProjection);

	for (const ExtractedObjectSnapshot& object : frame.objects)
	{
		if (!object.visible || !object.objectId.IsValid())
		{
			continue;
		}

		MeshHandle meshHandle = object.mesh;
		Mesh* mesh = meshServices.GetMesh(meshHandle);
		if (!IsMeshReady(mesh))
		{
			meshHandle = placeholders.mesh;
			mesh = meshServices.GetMesh(meshHandle);
		}
		if (!IsMeshReady(mesh))
		{
			continue;
		}

		MaterialHandle materialHandle = object.material;
		Material* material = materialServices.GetMaterial(materialHandle);
		if (!IsMaterialReady(material))
		{
			materialHandle = placeholders.material;
			material = materialServices.GetMaterial(materialHandle);
		}
		if (!IsMaterialReady(material))
		{
			continue;
		}

		const bool cullable = AreBoundsCullable(mesh->bounds);
		const bool inCamera = !cullable ||
			IntersectsViewFrustum(viewFrustum, object.worldMatrix, mesh->bounds);
		const bool inLight = !cullable ||
			IntersectsViewFrustum(lightFrustum, object.worldMatrix, mesh->bounds);
		const bool drawOpaque = ((object.layerMask & RenderLayer::Opaque) != 0) && inCamera;
		const bool drawTransparent = ((object.layerMask & RenderLayer::Transparent) != 0) && inCamera;
		const bool castShadow = ((object.layerMask & RenderLayer::Shadow) != 0) && inLight;
		if (!drawOpaque && !drawTransparent && !castShadow)
		{
			continue;
		}

		const std::vector<TextureHandle> resolvedTextures = BuildBoundTextures(
			*material,
			object.overrides,
			textureServices,
			placeholders.texture,
			placeholders.normalTexture,
			placeholders.specularTexture,
			placeholders.roughnessTexture,
			placeholders.metallicTexture);
		std::vector<std::vector<std::byte>> resolvedConstants =
			BuildConstantBuffers(*material, object.overrides);
		WriteBindlessTextureIndices(
			*material,
			resolvedConstants,
			textureServices,
			object.overrides,
			placeholders.texture,
			placeholders.normalTexture,
			placeholders.roughnessTexture,
			placeholders.metallicTexture);

		const MaterialInstanceHandle instanceHandle = ResolveMaterialInstance(
			object.objectId,
			materialHandle,
			object.overrides,
			resolvedTextures,
			resolvedConstants,
			resources,
			placeholders,
			frameNumber);
		if (!instanceHandle.IsValid())
		{
			continue;
		}

		RenderItem item{};
		item.objectId = object.objectId;
		item.mesh = meshHandle;
		item.materialInstance = instanceHandle;
		item.submeshIndex = object.submeshIndex;
		item.sortKey = MakeSortKey(materialHandle, meshHandle);
		item.objectConstantsIndex = static_cast<uint32_t>(m_snapshot.objectConstants.size());

		ObjectConstants constants{};
		BuildObjectConstants(object.worldMatrix, constants);
		m_snapshot.objectConstants.push_back(constants);

		if (drawOpaque)
		{
			m_snapshot.opaqueItems.push_back(item);
		}
		if (castShadow)
		{
			m_snapshot.shadowItems.push_back(item);
		}
		if (drawTransparent)
		{
			m_snapshot.transparentItems.push_back(item);
		}
	}

	std::ranges::sort(m_snapshot.opaqueItems, {}, &RenderItem::sortKey);
	std::ranges::sort(m_snapshot.shadowItems, {}, &RenderItem::sortKey);
	if (m_snapshot.hasView)
	{
		std::ranges::sort(m_snapshot.transparentItems, [&](const RenderItem& left, const RenderItem& right) {
			const float leftDistance = left.objectConstantsIndex < m_snapshot.objectConstants.size()
				? ObjectDistanceSquared(m_snapshot.objectConstants[left.objectConstantsIndex], m_snapshot.view)
				: 0.0f;
			const float rightDistance = right.objectConstantsIndex < m_snapshot.objectConstants.size()
				? ObjectDistanceSquared(m_snapshot.objectConstants[right.objectConstantsIndex], m_snapshot.view)
				: 0.0f;
			return leftDistance > rightDistance;
		});
	}
	else
	{
		std::ranges::sort(m_snapshot.transparentItems, {}, &RenderItem::sortKey);
	}

	uint64_t copyFenceValue = 0;
	const auto consider = [&copyFenceValue](uint64_t value)
	{
		if (value > copyFenceValue)
		{
			copyFenceValue = value;
		}
	};
	const auto considerItem = [&](const RenderItem& item)
	{
		if (const Mesh* mesh = meshServices.GetMesh(item.mesh))
		{
			consider(mesh->copyFenceValue);
		}

		const MaterialInstance* instance = materialServices.GetInstance(item.materialInstance);
		if (instance == nullptr)
		{
			return;
		}

		for (const TextureHandle textureHandle : instance->boundTextures)
		{
			if (const Texture* texture = textureServices.GetTexture(textureHandle))
			{
				consider(texture->copyFenceValue);
			}
		}
	};
	for (const RenderItem& item : m_snapshot.opaqueItems)
	{
		considerItem(item);
	}
	for (const RenderItem& item : m_snapshot.shadowItems)
	{
		considerItem(item);
	}
	for (const RenderItem& item : m_snapshot.transparentItems)
	{
		considerItem(item);
	}
	m_snapshot.copyFenceValue = copyFenceValue;

	ReleaseStaleMaterialInstances(materialServices, frameNumber);
}

MaterialInstanceHandle RenderScene::ResolveMaterialInstance(
	RenderObjectId objectId,
	MaterialHandle material,
	const StoredMaterialParameterOverrides& overrides,
	std::span<const TextureHandle> resolvedTextures,
	std::span<const std::vector<std::byte>> constantBuffers,
	RenderResourceServices& resources,
	const RenderPlaceholderResources& placeholders,
	uint64_t frameNumber)
{
	if (!material.IsValid())
	{
		return placeholders.materialInstance;
	}

	MaterialSystemServices& materialServices = resources.GetMaterialServices();
	const auto cacheIt = m_instanceCache.find(objectId);
	const bool hasCacheEntry = cacheIt != m_instanceCache.end();
	const bool cacheHit = hasCacheEntry
		&& cacheIt->second.instance.IsValid()
		&& cacheIt->second.material == material
		&& OverridesEqual(cacheIt->second.overrides, overrides)
		&& VectorsEqual(cacheIt->second.resolvedTextures, resolvedTextures)
		&& ConstantBuffersEqual(cacheIt->second.constantBuffers, constantBuffers);
	if (cacheHit)
	{
		cacheIt->second.lastUsedFrame = frameNumber;
		return cacheIt->second.instance;
	}

	std::vector<std::span<const std::byte>> constantSpans;
	constantSpans.reserve(constantBuffers.size());
	for (const std::vector<std::byte>& constantBuffer : constantBuffers)
	{
		constantSpans.emplace_back(constantBuffer);
	}

	const MaterialInstanceHandle instanceHandle = materialServices.CreateInstance(
		material,
		resolvedTextures,
		constantSpans);
	if (!instanceHandle.IsValid())
	{
		return placeholders.materialInstance;
	}

	MaterialInstanceCacheEntry& cacheEntry = hasCacheEntry
		? cacheIt->second
		: m_instanceCache[objectId];
	if (cacheEntry.instance.IsValid())
	{
		materialServices.DestroyInstance(cacheEntry.instance);
	}

	cacheEntry.material = material;
	cacheEntry.overrides = overrides;
	cacheEntry.resolvedTextures.assign(resolvedTextures.begin(), resolvedTextures.end());
	cacheEntry.constantBuffers.assign(constantBuffers.begin(), constantBuffers.end());
	cacheEntry.instance = instanceHandle;
	cacheEntry.lastUsedFrame = frameNumber;
	return instanceHandle;
}

void RenderScene::ReleaseStaleMaterialInstances(MaterialSystemServices& materialServices, uint64_t frameNumber)
{
	for (auto cacheIt = m_instanceCache.begin(); cacheIt != m_instanceCache.end();)
	{
		const uint64_t unusedFrames = frameNumber - cacheIt->second.lastUsedFrame;
		if (unusedFrames <= kMaterialInstanceCacheUnusedFrameLimit)
		{
			++cacheIt;
			continue;
		}

		if (cacheIt->second.instance.IsValid())
		{
			materialServices.DestroyInstance(cacheIt->second.instance);
		}
		cacheIt = m_instanceCache.erase(cacheIt);
	}
}
