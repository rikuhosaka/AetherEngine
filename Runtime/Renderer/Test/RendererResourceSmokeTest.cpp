#include "Runtime/Renderer/Test/RendererResourceSmokeTest.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Material/MaterialSystemServices.h"
#include "Runtime/Renderer/Material/MaterialTypes.h"
#include "Runtime/Renderer/Mesh/MeshSystemServices.h"
#include "Runtime/Renderer/Mesh/MeshUpload.h"
#include "Runtime/AssetData/ModelData.h"
#include "Runtime/Renderer/Resource/RenderResourceServices.h"
#include "Runtime/Renderer/Scene/RenderConstantsBuild.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/Renderer/Scene/RenderSceneDefaults.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/Renderer/Texture/TextureUpload.h"
#include "Runtime/RHI/Common/RHIInput.h"
#include "Runtime/RHI/Interface/RHIStagingUploader.h"
#include "Runtime/RHI/Interface/RHICopyCommandList.h"
#include "Runtime/RHI/Interface/RHIFence.h"

#include <array>
#include <cmath>
#include <cstring>

namespace
{
void MakeIdentity(float* outMatrix4x4)
{
	std::memset(outMatrix4x4, 0, sizeof(float) * 16);
	outMatrix4x4[0] = 1.0f;
	outMatrix4x4[5] = 1.0f;
	outMatrix4x4[10] = 1.0f;
	outMatrix4x4[15] = 1.0f;
}

void FillExtractedObjectOverrides(
	ExtractedObjectSnapshot& object,
	const TextureHandle& textureHandle,
	const RendererResourceSmokeMaterialConstants& materialConstants)
{
	object.overrides.baseColor = textureHandle;
	object.overrides.normal = {};

	object.overrides.parameters.clear();
	StoredMaterialParameterBlock materialBlock{};
	materialBlock.bindingSlot = 0;
	const auto* bytes = reinterpret_cast<const std::byte*>(&materialConstants);
	materialBlock.data.assign(bytes, bytes + sizeof(materialConstants));
	object.overrides.parameters.push_back(std::move(materialBlock));
}

[[nodiscard]] bool IsNearlyEqual(float left, float right, float epsilon = 0.0001f)
{
	return std::fabs(left - right) <= epsilon;
}
} // namespace

Result<void> RunRendererResourceSmokeLayoutTests()
{
	static_assert(sizeof(GpuLight) == 64);
	static_assert(sizeof(FrameConstants) == 1536);
	static_assert(sizeof(ObjectConstants) == 256);

	ExtractedView view{};
	ExtractedLighting lighting{};
	InitDefaultExtractedView(view, 1280, 720);
	InitDefaultExtractedLighting(lighting);

	FrameConstants frameConstants{};
	BuildFrameConstants(view, lighting, frameConstants);

	if (!IsNearlyEqual(frameConstants.ambientColor[3], lighting.ambientIntensity))
	{
		return FailRuntime(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"FrameConstants ambient intensity mismatch");
	}

	if (frameConstants.lightCount != 1
		|| !IsNearlyEqual(frameConstants.lights[0].colorAndIntensity[3], lighting.lights[0].intensity)
		|| !IsNearlyEqual(frameConstants.lights[0].spotAndShadow[2], 0.0f))
	{
		return FailRuntime(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"FrameConstants default main light mismatch");
	}

	const float directionLength = std::sqrt(
		(frameConstants.lights[0].directionAndRange[0] * frameConstants.lights[0].directionAndRange[0]) +
		(frameConstants.lights[0].directionAndRange[1] * frameConstants.lights[0].directionAndRange[1]) +
		(frameConstants.lights[0].directionAndRange[2] * frameConstants.lights[0].directionAndRange[2]));
	if (!IsNearlyEqual(directionLength, 1.0f, 0.01f))
	{
		return FailRuntime(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"FrameConstants main light direction is not normalized");
	}

	// Verify multi-light packing, 16-light cap, and single shadow-casting directional light.
	ExtractedLighting multiLighting{};
	for (uint32_t i = 0; i < kMaxRenderLights + 4; ++i)
	{
		ExtractedLight light{};
		if (i == 0 || i == 3)
		{
			light.type = RenderLightType::Directional;
			light.castShadow = true;
		}
		else if (i == 1)
		{
			light.type = RenderLightType::Point;
			light.position[0] = 2.0f;
			light.range = 12.0f;
			light.castShadow = true; // Point shadows are not active yet.
		}
		else
		{
			light.type = RenderLightType::Spot;
			light.range = 20.0f;
			light.innerConeAngleDegrees = 10.0f;
			light.outerConeAngleDegrees = 35.0f;
			light.castShadow = true; // Spot shadows are not active yet.
		}
		multiLighting.lights.push_back(light);
	}

	FrameConstants multiConstants{};
	BuildFrameConstants(view, multiLighting, multiConstants);
	if (multiConstants.lightCount != kMaxRenderLights
		|| !IsNearlyEqual(multiConstants.lights[0].spotAndShadow[2], 0.0f)
		|| !IsNearlyEqual(multiConstants.lights[1].spotAndShadow[2], -1.0f)
		|| !IsNearlyEqual(multiConstants.lights[2].spotAndShadow[2], -1.0f)
		|| !IsNearlyEqual(multiConstants.lights[3].spotAndShadow[2], -1.0f)
		|| !IsNearlyEqual(multiConstants.lights[1].positionAndType[3], static_cast<float>(RenderLightType::Point))
		|| !IsNearlyEqual(multiConstants.lights[1].directionAndRange[3], 12.0f)
		|| !IsNearlyEqual(multiConstants.lights[2].positionAndType[3], static_cast<float>(RenderLightType::Spot))
		|| !(multiConstants.lights[2].spotAndShadow[0] > multiConstants.lights[2].spotAndShadow[1]))
	{
		return FailRuntime(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"FrameConstants multi-light packing, cap, or shadow assignment mismatch");
	}

	ObjectConstants objectConstants{};
	float identityWorld[16]{};
	MakeIdentity(identityWorld);
	BuildObjectConstants(identityWorld, objectConstants);
	if (!IsNearlyEqual(objectConstants.worldMatrix[0], 1.0f))
	{
		return FailRuntime(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"BuildObjectConstants world matrix copy mismatch");
	}

	LOG_INFO(LogCategory::Renderer, "RendererResourceSmokeLayoutTests passed");
	return MakeOk();
}

RendererResourceSmokeResult BuildRendererResourceSmokeScene(
	Renderer& renderer,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence,
	const std::filesystem::path& shaderRoot)
{
	RendererResourceSmokeResult result{};

	RenderResourceServices* resources = renderer.GetResourceServices();
	if (resources == nullptr || stagingUploader == nullptr || copyCommandList == nullptr || copyFence == nullptr)
	{
		result.error = "Renderer resource services are not initialized";
		return result;
	}

	const std::array<BasicVertex, 4> vertices = {
		BasicVertex{
			{ -0.5f, 0.5f, 0.0f, 1.0f },
			{ 0.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f },
		},
		BasicVertex{
			{ 0.5f, 0.5f, 0.0f, 1.0f },
			{ 1.0f, 0.0f },
			{ 0.0f, 0.0f, 1.0f },
		},
		BasicVertex{
			{ 0.5f, -0.5f, 0.0f, 1.0f },
			{ 1.0f, 1.0f },
			{ 0.0f, 0.0f, 1.0f },
		},
		BasicVertex{
			{ -0.5f, -0.5f, 0.0f, 1.0f },
			{ 0.0f, 1.0f },
			{ 0.0f, 0.0f, 1.0f },
		},
	};
	const std::array<uint32_t, 6> indices = { 0, 1, 2, 0, 2, 3 };

	MeshUploadDesc meshDesc{};
	meshDesc.vertices = std::span<const std::byte>(
		reinterpret_cast<const std::byte*>(vertices.data()),
		vertices.size() * sizeof(BasicVertex));
	meshDesc.indices = std::span<const std::byte>(
		reinterpret_cast<const std::byte*>(indices.data()),
		indices.size() * sizeof(uint32_t));
	meshDesc.vertexStride = sizeof(BasicVertex);
	meshDesc.vertexCount = static_cast<uint32_t>(vertices.size());
	meshDesc.indexCount = static_cast<uint32_t>(indices.size());
	meshDesc.indexFormat = IndexFormat::R32_UINT;
	meshDesc.layoutId = VertexLayoutId::Basic;
	meshDesc.DebugName = "SmokeQuad";

	const Result<MeshHandle> meshResult = resources->GetMeshServices().UploadMesh(
		meshDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!meshResult)
	{
		result.error = meshResult.error.message;
		return result;
	}
	const MeshHandle meshHandle = meshResult.value;

	const std::array<std::byte, 4> whitePixel = {
		std::byte{ 255 },
		std::byte{ 255 },
		std::byte{ 255 },
		std::byte{ 255 },
	};
	TextureUploadDesc textureDesc{};
	textureDesc.width = 1;
	textureDesc.height = 1;
	TextureMipData mip{};
	mip.width = 1;
	mip.height = 1;
	mip.rowPitch = 4;
	mip.pixels = whitePixel;
	textureDesc.mips.push_back(mip);

	const Result<TextureHandle> textureResult = resources->GetTextureServices().UploadTexture(
		textureDesc,
		stagingUploader,
		copyCommandList,
		copyFence);
	if (!textureResult)
	{
		result.error = textureResult.error.message;
		return result;
	}
	const TextureHandle textureHandle = textureResult.value;

	MaterialCreateDesc materialDesc{};
	materialDesc.vertexShaderPath = shaderRoot / "LitBasicVS.hlsl";
	materialDesc.pixelShaderPath = shaderRoot / "LitBasicPS.hlsl";
	materialDesc.vertexEntryPoint = "LitBasicVS";
	materialDesc.pixelEntryPoint = "LitBasicPS";
	materialDesc.inputLayout = InputLayoutType::Basic;
	materialDesc.requiredLayout = VertexLayoutId::Basic;

	const Result<MaterialHandle> materialResult =
		resources->GetMaterialServices().CreateMaterial(materialDesc);
	if (!materialResult)
	{
		result.error = materialResult.error.message;
		return result;
	}
	const MaterialHandle materialHandle = materialResult.value;

	Material* material = resources->GetMaterialServices().GetMaterial(materialHandle);
	if (material == nullptr || !MaterialUsesPassConstantBuffers(*material))
	{
		result.error = "Smoke test material does not use pass constant buffers";
		return result;
	}

	InitDefaultExtractedView(result.view, 1280, 720);
	InitDefaultExtractedLighting(result.lighting);
	BuildFrameConstants(result.view, result.lighting, result.frameConstants);

	ExtractedObjectSnapshot& object = result.extractedObject;
	object.objectId.Index = 0;
	object.objectId.Generation = 1;
	object.mesh = meshHandle;
	object.material = materialHandle;
	object.submeshIndex = 0;
	object.layerMask = RenderLayer::Opaque;
	object.visible = true;
	MakeIdentity(object.worldMatrix);
	FillExtractedObjectOverrides(object, textureHandle, result.materialConstants);

	result.success = true;
	return result;
}
