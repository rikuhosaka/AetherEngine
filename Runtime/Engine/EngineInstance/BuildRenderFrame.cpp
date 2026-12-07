#include "Runtime/Engine/EngineInstance/BuildRenderFrame.h"

#include "Runtime/Engine/EngineInstance/CameraViewBuild.h"
#include "Runtime/Engine/EngineInstance/WorldRenderBridge.h"
#include "Runtime/Core/Math/Matrix.h"
#include "Runtime/Engine/World/Component/LightComponent.h"
#include "Runtime/Engine/World/Component/Renderable.h"
#include "Runtime/Engine/World/DebugStatsServices.h"
#include "Runtime/Engine/World/Lighting.h"
#include "Runtime/Engine/World/World.h"

#include <DirectXMath.h>

namespace
{
[[nodiscard]] RenderLightType ToRenderLightType(LightType type)
{
	switch (type)
	{
	case LightType::Point:
		return RenderLightType::Point;
	case LightType::Spot:
		return RenderLightType::Spot;
	case LightType::Directional:
	default:
		return RenderLightType::Directional;
	}
}

void BuildLighting(const World& world, std::span<const RenderPose> poses, ExtractedLighting& outLighting)
{
	const LightingSettings& settings = world.GetLighting();
	outLighting = ExtractedLighting{};
	outLighting.ambientColor[0] = settings.ambientColor[0];
	outLighting.ambientColor[1] = settings.ambientColor[1];
	outLighting.ambientColor[2] = settings.ambientColor[2];
	outLighting.ambientIntensity = settings.ambientIntensity;

	bool hasLightComponent = false;
	world.ForEach<LightComponent>([&](EntityId id, const LightComponent& component) {
		hasLightComponent = true;
		if (!component.enabled)
		{
			return;
		}

		ExtractedLight extracted{};
		extracted.type = ToRenderLightType(component.type);
		extracted.color[0] = component.color[0];
		extracted.color[1] = component.color[1];
		extracted.color[2] = component.color[2];
		extracted.intensity = component.intensity;
		extracted.range = component.range;
		extracted.innerConeAngleDegrees = component.innerConeAngleDegrees;
		extracted.outerConeAngleDegrees = component.outerConeAngleDegrees;
		extracted.castShadow = component.type == LightType::Directional && component.castShadow;

		const DirectX::XMMATRIX worldMatrix = world.GetWorldMatrix(id, poses);
		DirectX::XMFLOAT3 position{};
		DirectX::XMStoreFloat3(
			&position,
			DirectX::XMVector3TransformCoord(DirectX::XMVectorZero(), worldMatrix));
		extracted.position[0] = position.x;
		extracted.position[1] = position.y;
		extracted.position[2] = position.z;

		const DirectX::XMVECTOR transformedForward = DirectX::XMVector3TransformNormal(
			DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f),
			worldMatrix);
		const float forwardLengthSq = DirectX::XMVectorGetX(
			DirectX::XMVector3LengthSq(transformedForward));
		const DirectX::XMVECTOR forward = forwardLengthSq > 1e-8f
			? DirectX::XMVector3Normalize(transformedForward)
			: DirectX::XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f);
		DirectX::XMFLOAT3 direction{};
		DirectX::XMStoreFloat3(&direction, forward);
		extracted.direction[0] = direction.x;
		extracted.direction[1] = direction.y;
		extracted.direction[2] = direction.z;

		outLighting.lights.push_back(extracted);
	});

	if (!hasLightComponent)
	{
		ExtractedLight fallback{};
		fallback.type = RenderLightType::Directional;
		fallback.color[0] = settings.mainLightColor[0];
		fallback.color[1] = settings.mainLightColor[1];
		fallback.color[2] = settings.mainLightColor[2];
		fallback.intensity = settings.mainLightIntensity;
		fallback.direction[0] = settings.mainLightDirection[0];
		fallback.direction[1] = settings.mainLightDirection[1];
		fallback.direction[2] = settings.mainLightDirection[2];
		fallback.castShadow = true;
		outLighting.lights.push_back(fallback);
	}
}

ExtractedObjectSnapshot MakeExtractedObject(
	const World& world,
	EntityId id,
	const Renderable& renderable,
	std::span<const RenderPose> poses)
{
	ExtractedObjectSnapshot object{};
	object.objectId = RenderObjectId{ id.Index, id.Generation };
	object.mesh = ToMeshHandle(renderable.mesh);
	object.material = ToMaterialHandle(renderable.material);
	object.submeshIndex = renderable.submeshIndex;
	object.layerMask = renderable.layerMask;
	object.visible = renderable.visible;
	Aether::Math::StoreMatrixForHlsl(object.worldMatrix, world.GetWorldMatrix(id, poses));

	object.overrides.baseColor = ToTextureHandle(renderable.overrides.baseColor);
	object.overrides.normal = ToTextureHandle(renderable.overrides.normal);
	object.overrides.specular = ToTextureHandle(renderable.overrides.specular);
	object.overrides.roughness = ToTextureHandle(renderable.overrides.roughness);
	object.overrides.metallic = ToTextureHandle(renderable.overrides.metallic);
	object.overrides.parameters.reserve(renderable.overrides.parameters.size());
	for (const WorldMaterialParameterBlock& block : renderable.overrides.parameters)
	{
		StoredMaterialParameterBlock stored{};
		stored.bindingSlot = block.bindingSlot;
		stored.data = block.data;
		object.overrides.parameters.push_back(std::move(stored));
	}

	return object;
}
} // namespace

void BuildRenderFrame(
	const World& world,
	const WorldCameraSample& camera,
	uint32_t viewportWidth,
	uint32_t viewportHeight,
	std::span<const RenderPose> poses,
	DebugStatsServices& stats,
	RenderFrame& out)
{
	out = {};
	if (camera.found)
	{
		BuildExtractedView(camera.state, viewportWidth, viewportHeight, out.view);
	}

	BuildLighting(world, poses, out.lighting);

	world.ForEach<Renderable>([&world, &out, poses](EntityId id, const Renderable& renderable) {
		out.objects.push_back(MakeExtractedObject(world, id, renderable, poses));
	});
	stats.extractedObjectCount = static_cast<uint32_t>(out.objects.size());
}
