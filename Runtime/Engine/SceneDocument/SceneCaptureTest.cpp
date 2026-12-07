#include "Runtime/Engine/SceneDocument/SceneCaptureTest.h"

#include "Runtime/Engine/SceneDocument/SceneCapture.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Engine/SceneDocument/SceneComponentMap.h"
#include "Runtime/Engine/World/Component/DocumentEntityId.h"
#include "Runtime/Engine/World/Component/Renderable.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Renderer/Scene/FbxSceneAssets.h"

#include <cmath>
#include <cstring>
#include <string>
#include <string_view>

namespace
{
[[nodiscard]] bool IsNearlyEqual(float left, float right, float epsilon = 0.0001f)
{
	return std::fabs(left - right) <= epsilon;
}

[[nodiscard]] bool SamePoint(const DirectX::XMFLOAT3& left, const DirectX::XMFLOAT3& right)
{
	return IsNearlyEqual(left.x, right.x) && IsNearlyEqual(left.y, right.y) && IsNearlyEqual(left.z, right.z);
}

[[nodiscard]] SceneDocument MakeScene()
{
	SceneDocument document{};

	WorldDocumentEntity sphereWorld{};
	sphereWorld.id = 1;
	sphereWorld.name = "Sphere";
	SceneEntity sphere{};
	sphere.id = 1;
	sphere.transform.position = { 0.0f, 4.0f, 0.0f };
	sphere.mesh = "builtin:sphere";
	sphere.tint[0] = 0.90f;
	sphere.tint[1] = 0.35f;
	sphere.tint[2] = 0.12f;
	sphere.tint[3] = 1.0f;
	SceneRigidBody sphereBody{};
	sphereBody.motion = PhysicsMotion::Dynamic;
	sphereBody.friction = 0.2f;
	sphereBody.shape.type = PhysicsShapeType::Sphere;
	sphereBody.shape.radius = 0.5f;
	sphere.body = sphereBody;

	WorldDocumentEntity hullWorld{};
	hullWorld.id = 2;
	hullWorld.name = "Hull";
	SceneEntity hull{};
	hull.id = 2;
	hull.transform.position = { 1.0f, 3.0f, -0.5f };
	hull.mesh = "builtin:hull";
	hull.tint[0] = 0.30f;
	hull.tint[1] = 0.72f;
	hull.tint[2] = 0.38f;
	hull.tint[3] = 1.0f;
	SceneRigidBody hullBody{};
	hullBody.motion = PhysicsMotion::Dynamic;
	hullBody.friction = 0.4f;
	hullBody.shape.type = PhysicsShapeType::ConvexHull;
	hullBody.shape.points = {
		{ 0.0f, 0.0f, 0.0f },
		{ 1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f },
	};
	hull.body = hullBody;

	WorldDocumentEntity markerWorld{};
	markerWorld.id = 3;
	markerWorld.name = "Marker";
	markerWorld.visible = false;
	SceneEntity marker{};
	marker.id = 3;
	marker.mesh = "builtin:box";
	marker.tint[0] = 0.2f;
	marker.tint[1] = 0.2f;
	marker.tint[2] = 0.2f;
	marker.tint[3] = 1.0f;

	document.world.push_back(sphereWorld);
	document.world.push_back(hullWorld);
	document.world.push_back(markerWorld);
	document.entities.push_back(sphere);
	document.entities.push_back(hull);
	document.entities.push_back(marker);
	return document;
}

[[nodiscard]] const SceneEntity* FindNamedEntity(const SceneDocument& document, std::string_view name)
{
	for (size_t index = 0; index < document.world.size() && index < document.entities.size(); ++index)
	{
		if (document.world[index].name == name)
		{
			return &document.entities[index];
		}
	}

	return nullptr;
}

[[nodiscard]] const WorldDocumentEntity* FindNamedWorld(const SceneDocument& document, std::string_view name)
{
	for (const WorldDocumentEntity& entity : document.world)
	{
		if (entity.name == name)
		{
			return &entity;
		}
	}

	return nullptr;
}

[[nodiscard]] Result<void> TestCaptureScene()
{
	const SceneDocument source = MakeScene();
	World world{};

	WorldSpawnDesc sphereDesc{};
	sphereDesc.name = "Sphere";
	sphereDesc.transform = ToTransformComponent(source.entities[0].transform);
	const EntityId sphere = world.Spawn(std::move(sphereDesc));

	WorldSpawnDesc hullDesc{};
	hullDesc.name = "Hull";
	hullDesc.transform = ToTransformComponent(source.entities[1].transform);
	const EntityId hull = world.Spawn(std::move(hullDesc));

	WorldSpawnDesc markerDesc{};
	markerDesc.name = "Marker";
	const EntityId marker = world.Spawn(std::move(markerDesc));
	Renderable markerRenderable{};
	markerRenderable.visible = false;
	if (!world.Add<Renderable>(sphere, Renderable{}) || !world.Add<Renderable>(hull, Renderable{})
		|| !world.Add<Renderable>(marker, std::move(markerRenderable))
		|| !world.Add<DocumentEntityId>(sphere, DocumentEntityId{ 1 })
		|| !world.Add<DocumentEntityId>(hull, DocumentEntityId{ 2 })
		|| !world.Add<DocumentEntityId>(marker, DocumentEntityId{ 3 })
		|| !source.entities[0].body.has_value() || !world.Add<RigidBody>(sphere, ToRigidBody(*source.entities[0].body))
		|| !source.entities[1].body.has_value() || !world.Add<RigidBody>(hull, ToRigidBody(*source.entities[1].body)))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture test should add renderables and rigid bodies");
	}
	TransformComponent* sphereTransform = world.GetTransform(sphere);
	if (!sphere.IsValid() || !hull.IsValid() || !marker.IsValid() || sphereTransform == nullptr
		|| !world.SetParent(marker, sphere))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture test should spawn and reparent the marker");
	}

	sphereTransform->position = { 9.0f, 8.0f, 7.0f };
	const Result<SceneDocument> captured = CaptureScene(world, source);
	const SceneEntity* capturedSphere = captured ? FindNamedEntity(captured.value, "Sphere") : nullptr;
	const WorldDocumentEntity* capturedMarker = captured ? FindNamedWorld(captured.value, "Marker") : nullptr;
	const SceneEntity* capturedHull = captured ? FindNamedEntity(captured.value, "Hull") : nullptr;
	const bool hullKept = capturedHull != nullptr && capturedHull->mesh == "builtin:hull" && capturedHull->body.has_value()
		&& capturedHull->body->shape.points.size() == source.entities[1].body->shape.points.size()
		&& SamePoint(capturedHull->body->shape.points[0], source.entities[1].body->shape.points[0]);
	if (!captured || capturedSphere == nullptr || capturedMarker == nullptr || !hullKept
		|| capturedSphere->mesh != "builtin:sphere"
		|| !IsNearlyEqual(capturedSphere->tint[0], 0.90f)
		|| !IsNearlyEqual(capturedSphere->tint[1], 0.35f)
		|| !IsNearlyEqual(capturedSphere->tint[2], 0.12f)
		|| !IsNearlyEqual(capturedSphere->tint[3], 1.0f)
		|| !IsNearlyEqual(capturedSphere->transform.position.x, 9.0f)
		|| !IsNearlyEqual(capturedSphere->transform.position.y, 8.0f)
		|| !IsNearlyEqual(capturedSphere->transform.position.z, 7.0f)
		|| capturedMarker->parent != 1)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture should update the local transform and parent without changing the hull");
	}

	world.Destroy(sphere);
	if (CaptureScene(world, source))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture should fail when an editor entity is gone");
	}

	return MakeOk();
}

[[nodiscard]] WorldMaterialParameterBlock MakeTintBlock(const LitMaterialConstants& constants)
{
	WorldMaterialParameterBlock block{};
	block.bindingSlot = 2;
	const auto* bytes = reinterpret_cast<const std::byte*>(&constants);
	block.data.assign(bytes, bytes + sizeof(constants));
	return block;
}

[[nodiscard]] Result<void> TestCaptureMaterialTint()
{
	const SceneDocument source = MakeScene();
	World world{};

	WorldSpawnDesc sphereDesc{};
	sphereDesc.name = "Sphere";
	const EntityId sphere = world.Spawn(std::move(sphereDesc));
	WorldSpawnDesc hullDesc{};
	hullDesc.name = "Hull";
	const EntityId hull = world.Spawn(std::move(hullDesc));
	WorldSpawnDesc markerDesc{};
	markerDesc.name = "Marker";
	const EntityId marker = world.Spawn(std::move(markerDesc));

	LitMaterialConstants sphereTint{};
	sphereTint.tint[0] = 0.1f;
	sphereTint.tint[1] = 0.2f;
	sphereTint.tint[2] = 0.3f;
	sphereTint.tint[3] = 0.4f;
	sphereTint.shininess = 8.0f;
	Renderable sphereRenderable{};
	sphereRenderable.overrides.parameters.push_back(MakeTintBlock(sphereTint));

	LitMaterialConstants ignoredTint{};
	ignoredTint.tint[0] = 0.9f;
	ignoredTint.tint[1] = 0.8f;
	ignoredTint.tint[2] = 0.7f;
	ignoredTint.tint[3] = 0.6f;
	Renderable markerRenderable{};
	WorldMaterialParameterBlock wrongSize{};
	wrongSize.data.assign(4, std::byte{ 0 });
	markerRenderable.overrides.parameters.push_back(std::move(wrongSize));
	markerRenderable.overrides.parameters.push_back(MakeTintBlock(ignoredTint));

	if (!world.Add<Renderable>(sphere, std::move(sphereRenderable))
		|| !world.Add<Renderable>(hull, Renderable{})
		|| !world.Add<Renderable>(marker, std::move(markerRenderable))
		|| !world.Add<DocumentEntityId>(sphere, DocumentEntityId{ 1 })
		|| !world.Add<DocumentEntityId>(hull, DocumentEntityId{ 2 })
		|| !world.Add<DocumentEntityId>(marker, DocumentEntityId{ 3 }))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture tint test should add renderables");
	}

	const Result<SceneDocument> captured = CaptureScene(world, source);
	const SceneEntity* capturedSphere = captured ? FindNamedEntity(captured.value, "Sphere") : nullptr;
	const SceneEntity* capturedHull = captured ? FindNamedEntity(captured.value, "Hull") : nullptr;
	const SceneEntity* capturedMarker = captured ? FindNamedEntity(captured.value, "Marker") : nullptr;
	if (!captured || capturedSphere == nullptr || capturedHull == nullptr || capturedMarker == nullptr
		|| capturedSphere->mesh != "builtin:sphere"
		|| !IsNearlyEqual(capturedSphere->tint[0], 0.1f)
		|| !IsNearlyEqual(capturedSphere->tint[1], 0.2f)
		|| !IsNearlyEqual(capturedSphere->tint[2], 0.3f)
		|| !IsNearlyEqual(capturedSphere->tint[3], 0.4f)
		|| capturedHull->mesh != "builtin:hull"
		|| !IsNearlyEqual(capturedHull->tint[0], source.entities[1].tint[0])
		|| !IsNearlyEqual(capturedHull->tint[1], source.entities[1].tint[1])
		|| !IsNearlyEqual(capturedHull->tint[2], source.entities[1].tint[2])
		|| !IsNearlyEqual(capturedHull->tint[3], source.entities[1].tint[3])
		|| capturedMarker->mesh != "builtin:box"
		|| !IsNearlyEqual(capturedMarker->tint[0], source.entities[2].tint[0])
		|| !IsNearlyEqual(capturedMarker->tint[1], source.entities[2].tint[1])
		|| !IsNearlyEqual(capturedMarker->tint[2], source.entities[2].tint[2])
		|| !IsNearlyEqual(capturedMarker->tint[3], source.entities[2].tint[3]))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture should copy tint only from a leading LitMaterialConstants block");
	}

	return MakeOk();
}

[[nodiscard]] Result<void> TestCaptureLightOnlyEntity()
{
	SceneDocument source{};
	WorldDocumentEntity lightWorld{};
	lightWorld.id = 1;
	lightWorld.name = "PointLight";
	lightWorld.hasRenderable = false;

	SceneEntity lightEntity{};
	lightEntity.id = 1;
	lightEntity.transform.position = { 1.0f, 2.0f, 3.0f };
	SceneLight initialLight{};
	initialLight.type = LightType::Point;
	initialLight.range = 8.0f;
	initialLight.castShadow = false;
	lightEntity.light = initialLight;

	source.world.push_back(lightWorld);
	source.entities.push_back(lightEntity);

	World world{};
	WorldSpawnDesc desc{};
	desc.name = "PointLight";
	desc.transform = ToTransformComponent(lightEntity.transform);
	const EntityId id = world.Spawn(std::move(desc));
	LightComponent updatedLight = ToLightComponent(initialLight);
	updatedLight.type = LightType::Spot;
	updatedLight.range = 16.0f;
	updatedLight.innerConeAngleDegrees = 14.0f;
	updatedLight.outerConeAngleDegrees = 32.0f;
	if (!world.Add<DocumentEntityId>(id, DocumentEntityId{ 1 })
		|| !world.Add<LightComponent>(id, updatedLight))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Light-only capture test should add light component");
	}

	world.GetTransform(id)->position = { 4.0f, 5.0f, 6.0f };
	const Result<SceneDocument> captured = CaptureScene(world, source);
	if (!captured || captured.value.world.size() != 1 || captured.value.entities.size() != 1
		|| captured.value.world[0].hasRenderable
		|| !captured.value.entities[0].mesh.empty()
		|| !captured.value.entities[0].light.has_value()
		|| captured.value.entities[0].light->type != LightType::Spot
		|| !IsNearlyEqual(captured.value.entities[0].light->range, 16.0f)
		|| !IsNearlyEqual(captured.value.entities[0].light->innerConeAngleDegrees, 14.0f)
		|| !IsNearlyEqual(captured.value.entities[0].light->outerConeAngleDegrees, 32.0f)
		|| !IsNearlyEqual(captured.value.entities[0].transform.position.x, 4.0f))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene capture should preserve light-only entities and updated light properties");
	}

	return MakeOk();
}
} // namespace

Result<void> RunSceneCaptureTests()
{
	if (auto captured = TestCaptureScene(); !captured)
	{
		return captured;
	}

	if (auto tint = TestCaptureMaterialTint(); !tint)
	{
		return tint;
	}

	if (auto lightOnly = TestCaptureLightOnlyEntity(); !lightOnly)
	{
		return lightOnly;
	}

	LOG_INFO(LogCategory::ECS, "SceneCaptureTests passed");
	return MakeOk();
}
