#include "Runtime/Engine/SceneDocument/SceneDocumentTest.h"

#include "Runtime/AssetSystem/AssetCache.h"
#include "Runtime/Engine/SceneDocument/EditorSceneServices.h"
#include "Runtime/Engine/SceneDocument/SceneAssetLoader.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"

#include "Runtime/Engine/SceneDocument/SceneComponentMap.h"
#include "Runtime/Engine/EngineInstance/Subsystem/SceneDocumentSubsystem.h"
#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Physics/PhysicsLibrary.h"
#include "Runtime/Engine/World/PhysicsScene.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Renderer/Scene/FbxSceneAssets.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
[[nodiscard]] bool IsNearlyEqual(float left, float right, float epsilon = 0.0001f)
{
	return std::fabs(left - right) <= epsilon;
}

[[nodiscard]] size_t CountAlive(const World& world)
{
	size_t count = 0;
	world.ForEachAlive([&count](EntityId, const TransformComponent&) {
		++count;
	});
	return count;
}

[[nodiscard]] const WorldDocumentBinding* FindBinding(
	const std::vector<WorldDocumentBinding>& bindings,
	uint32_t id)
{
	for (const WorldDocumentBinding& binding : bindings)
	{
		if (binding.id == id)
		{
			return &binding;
		}
	}

	return nullptr;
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

[[nodiscard]] Result<void> TestPhysicsDropDocument(const std::filesystem::path& assetsRoot)
{
	const std::filesystem::path scenePath = assetsRoot / "Scenes" / "PhysicsDrop.json";
	Result<SceneDocument> document = LoadSceneDocument(scenePath);
	const SceneEntity* floorEntity = document ? FindNamedEntity(document.value, "Floor") : nullptr;
	const SceneEntity* boxEntity = document ? FindNamedEntity(document.value, "Box") : nullptr;
	const SceneEntity* sphereEntity = document ? FindNamedEntity(document.value, "Sphere") : nullptr;
	const SceneEntity* capsuleEntity = document ? FindNamedEntity(document.value, "Capsule") : nullptr;
	const SceneEntity* hullEntity = document ? FindNamedEntity(document.value, "Hull") : nullptr;
	const bool shapesMatch = floorEntity != nullptr && boxEntity != nullptr && sphereEntity != nullptr
		&& capsuleEntity != nullptr && hullEntity != nullptr && floorEntity->body.has_value()
		&& boxEntity->body.has_value() && sphereEntity->body.has_value() && capsuleEntity->body.has_value()
		&& hullEntity->body.has_value() && floorEntity->body->shape.type == PhysicsShapeType::Mesh
		&& floorEntity->body->shape.mesh == "builtin:floor" && floorEntity->body->shape.points.empty()
		&& floorEntity->body->shape.indices.empty() && boxEntity->body->shape.type == PhysicsShapeType::Box
		&& IsNearlyEqual(boxEntity->body->shape.halfExtent.x, 2.0f)
		&& IsNearlyEqual(boxEntity->body->shape.halfExtent.y, 0.5f)
		&& IsNearlyEqual(boxEntity->body->shape.halfExtent.z, 2.0f)
		&& sphereEntity->body->shape.type == PhysicsShapeType::Sphere
		&& IsNearlyEqual(sphereEntity->body->shape.radius, 0.5f)
		&& capsuleEntity->body->shape.type == PhysicsShapeType::Capsule
		&& IsNearlyEqual(capsuleEntity->body->shape.radius, 0.22f)
		&& IsNearlyEqual(capsuleEntity->body->shape.halfHeight, 0.55f)
		&& hullEntity->body->shape.type == PhysicsShapeType::ConvexHull
		&& hullEntity->body->shape.mesh == "builtin:hull" && hullEntity->body->shape.points.empty();
	const bool placed = floorEntity != nullptr && boxEntity != nullptr && sphereEntity != nullptr
		&& capsuleEntity != nullptr && hullEntity != nullptr
		&& IsNearlyEqual(floorEntity->transform.position.x, 0.0f) && IsNearlyEqual(boxEntity->transform.position.y, 0.5f)
		&& IsNearlyEqual(sphereEntity->transform.position.y, 4.0f) && IsNearlyEqual(capsuleEntity->transform.position.x, -1.15f)
		&& IsNearlyEqual(capsuleEntity->transform.position.y, 4.4f) && IsNearlyEqual(capsuleEntity->transform.position.z, 0.85f)
		&& IsNearlyEqual(hullEntity->transform.position.x, 1.15f) && IsNearlyEqual(hullEntity->transform.position.y, 3.6f)
		&& IsNearlyEqual(hullEntity->transform.position.z, -0.7f)
		&& IsNearlyEqual(hullEntity->transform.rotation.x, 0.264575481f)
		&& IsNearlyEqual(hullEntity->transform.rotation.y, 0.0840957165f)
		&& IsNearlyEqual(hullEntity->transform.rotation.z, 0.292659938f)
		&& IsNearlyEqual(hullEntity->transform.rotation.w, 0.91502887f);
	const SceneEntity* paladinEntity = document ? FindNamedEntity(document.value, "Paladin") : nullptr;
	const WorldDocumentEntity* paladin = document ? FindNamedWorld(document.value, "Paladin") : nullptr;
	const bool paladinKept = paladinEntity != nullptr && paladin != nullptr
		&& paladinEntity->model == "Models/Paladin J Nordstrom.fbx" && paladinEntity->mesh.empty()
		&& !paladinEntity->body.has_value() && !paladin->hasRenderable
		&& IsNearlyEqual(paladinEntity->transform.position.x, 2.4992654f)
		&& IsNearlyEqual(paladinEntity->transform.position.y, 1.7999816f)
		&& IsNearlyEqual(paladinEntity->transform.position.z, 2.49905f)
		&& IsNearlyEqual(paladinEntity->transform.scale.x, 1.0432115f);
	const Result<std::string> written = document ? WriteSceneDocument(document.value) : MakeFail<std::string>(ErrorCode::InvalidArgument, "Scene did not load");
	const Result<SceneDocument> readBack = written
		? ReadSceneDocument(written.value)
		: MakeFail<SceneDocument>(written.error.code, written.error.message);
	const SceneEntity* writtenPaladin = readBack ? FindNamedEntity(readBack.value, "Paladin") : nullptr;
	const SceneEntity* watchEntity = document ? FindNamedEntity(document.value, "PocketWatch") : nullptr;
	const SceneEntity* writtenWatch = readBack ? FindNamedEntity(readBack.value, "PocketWatch") : nullptr;
	const WorldDocumentEntity* watch = document ? FindNamedWorld(document.value, "PocketWatch") : nullptr;
	const bool watchKept = watchEntity != nullptr && watch != nullptr
		&& watchEntity->model == "Models/pocket_watch_2k.gltf/pocket_watch_2k.gltf"
		&& watchEntity->mesh.empty() && !watchEntity->body.has_value() && !watch->hasRenderable
		&& IsNearlyEqual(watchEntity->transform.position.x, -2.5f)
		&& watchEntity->transform.scale.x > 0.0f
		&& IsNearlyEqual(watchEntity->transform.scale.x, watchEntity->transform.scale.y)
		&& IsNearlyEqual(watchEntity->transform.scale.y, watchEntity->transform.scale.z);
	const bool modelRoundTrip = written && readBack && paladinEntity != nullptr && readBack.value.entities.size() == 12
		&& writtenPaladin != nullptr && writtenPaladin->model == paladinEntity->model
		&& writtenWatch != nullptr
		&& IsNearlyEqual(writtenWatch->transform.scale.x, watchEntity->transform.scale.x)
		&& written.value.find("Paladin J Nordstrom.fbx") != std::string::npos
		&& written.value.find("pocket_watch_2k.gltf") != std::string::npos;
	const SceneEntity* sun = document ? FindNamedEntity(document.value, "Sun") : nullptr;
	const SceneEntity* pointA = document ? FindNamedEntity(document.value, "PointLightA") : nullptr;
	const SceneEntity* pointB = document ? FindNamedEntity(document.value, "PointLightB") : nullptr;
	const SceneEntity* spotA = document ? FindNamedEntity(document.value, "SpotLightA") : nullptr;
	const SceneEntity* spotB = document ? FindNamedEntity(document.value, "SpotLightB") : nullptr;
	const bool lightsKept = sun != nullptr && pointA != nullptr && pointB != nullptr && spotA != nullptr && spotB != nullptr
		&& sun->light.has_value() && sun->light->type == LightType::Directional && sun->light->castShadow
		&& pointA->light.has_value() && pointA->light->type == LightType::Point
		&& pointB->light.has_value() && pointB->light->type == LightType::Point
		&& spotA->light.has_value() && spotA->light->type == LightType::Spot
		&& spotB->light.has_value() && spotB->light->type == LightType::Spot
		&& IsNearlyEqual(spotA->transform.position.y, 5.5f)
		&& IsNearlyEqual(spotB->transform.position.z, -3.0f);
	if (!document || document.value.entities.size() != 12 || !shapesMatch || !placed || !paladinKept || !watchKept || !lightsKept
		|| !modelRoundTrip)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Physics drop scene document should keep the five shapes and positions");
	}

	for (size_t index = document.value.entities.size(); index > 0; --index)
	{
		if (document.value.entities[index - 1].model.empty())
		{
			continue;
		}

		document.value.entities.erase(document.value.entities.begin() + static_cast<std::ptrdiff_t>(index - 1));
		document.value.world.erase(document.value.world.begin() + static_cast<std::ptrdiff_t>(index - 1));
	}

	AssetCache cache{};
	const Result<void> loaded = cache.LoadDirectory(assetsRoot);
	const Result<void> collision = loaded
		? ApplyMeshCollision(document.value, cache)
		: MakeFail(loaded.error.code, loaded.error.message);
	if (!loaded || !collision || floorEntity->body->shape.indices.size() != 6
		|| floorEntity->body->shape.indices[0] != 0 || hullEntity->body->shape.points.size() != 8)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			loaded && collision
				? "Physics drop scene should copy collision from mesh assets"
				: (loaded ? collision.error.message : loaded.error.message));
	}

	World world{};
	const SceneMeshRef meshes[] = {
		{ "builtin:floor", WorldMeshId{ 1, 1 } },
		{ "builtin:box", WorldMeshId{ 2, 1 } },
		{ "builtin:sphere", WorldMeshId{ 3, 1 } },
		{ "builtin:capsule", WorldMeshId{ 4, 1 } },
		{ "builtin:hull", WorldMeshId{ 5, 1 } },
	};
	const Result<std::vector<WorldDocumentBinding>> instantiated = InstantiateScene(
		world,
		document.value,
		meshes,
		SceneRenderResources{});
	const WorldDocumentBinding* sphereBinding = instantiated ? FindBinding(instantiated.value, sphereEntity->id) : nullptr;
	Result<PhysicsScene> created = instantiated ? BindRigidBodies(world) : MakeFail<PhysicsScene>(ErrorCode::InvalidArgument, "Scene did not instantiate");
	if (!instantiated || !created || sphereBinding == nullptr)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Physics drop scene document should instantiate");
	}

	constexpr float kFixedDeltaSeconds = 1.0f / 60.0f;
	for (int stepIndex = 0; stepIndex < 30; ++stepIndex)
	{
		if (auto step = created.value.Step(world, kFixedDeltaSeconds); !step)
		{
			return step;
		}
	}

	created.value.CommitTransforms(world);
	const TransformComponent* fallen = world.GetTransform(sphereBinding->entity);
	if (fallen == nullptr || !(fallen->position.y < 4.0f))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Physics drop scene sphere should fall");
	}

	return MakeOk();
}

[[nodiscard]] Result<void> TestBindScenePhysics()
{
	const SceneDocument source = MakeScene();
	World world{};
	const Result<std::vector<WorldDocumentBinding>> spawned = Instantiate(world, source.world);
	if (!spawned)
	{
		return MakeFail(spawned.error.code, spawned.error.message);
	}

	for (const SceneEntity& entity : source.entities)
	{
		if (!entity.body.has_value())
		{
			continue;
		}

		const WorldDocumentBinding* binding = FindBinding(spawned.value, entity.id);
		if (binding == nullptr || !world.Add<RigidBody>(binding->entity, ToRigidBody(*entity.body)))
		{
			return FailRuntime(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"BindRigidBodies test should add authored bodies");
		}
	}

	Result<PhysicsScene> physics = BindRigidBodies(world);
	const WorldDocumentBinding* sphere = spawned ? FindBinding(spawned.value, 1) : nullptr;
	const WorldDocumentBinding* hull = spawned ? FindBinding(spawned.value, 2) : nullptr;
	const WorldDocumentBinding* marker = spawned ? FindBinding(spawned.value, 3) : nullptr;
	if (!physics || sphere == nullptr || hull == nullptr || marker == nullptr
		|| !physics.value.Unbind(sphere->entity) || !physics.value.Unbind(hull->entity)
		|| physics.value.Unbind(marker->entity))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"BindRigidBodies should bind only entities with rigid body components");
	}

	return MakeOk();
}

[[nodiscard]] Result<void> TestWriteScene()
{
	const SceneDocument source = MakeScene();
	const Result<std::string> written = WriteSceneDocument(source);
	if (!written || written.value.find("builtin:hull") == std::string::npos
		|| written.value.find("builtin:sphere") == std::string::npos
		|| written.value.find("builtin:box") == std::string::npos)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document JSON should keep mesh keys");
	}

	return MakeOk();
}

[[nodiscard]] Result<void> TestLightOnlyEntities()
{
	const char* lightSceneJson =
		R"({"version":1,"entities":[)"
		R"({"id":1,"name":"Sun","parent":null,"transform":{"position":[0,10,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"light":{"type":"directional","color":[1,0.95,0.9],"intensity":2.0,"castShadow":true,"enabled":true}},)"
		R"({"id":2,"name":"Lamp","parent":null,"transform":{"position":[2,3,4],"rotation":[0,0,0,1],"scale":[1,1,1]},"light":{"type":"point","color":[1,0.6,0.2],"intensity":5.0,"range":12.5,"castShadow":false,"enabled":true}},)"
		R"({"id":3,"name":"Flashlight","parent":null,"transform":{"position":[-1,2,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"light":{"type":"spot","color":[0.7,0.8,1],"intensity":8.0,"range":20.0,"innerConeAngle":10.0,"outerConeAngle":25.0,"castShadow":false,"enabled":false}})"
		R"(]})";

	const Result<SceneDocument> parsed = ReadSceneDocument(lightSceneJson);
	if (!parsed || parsed.value.entities.size() != 3
		|| parsed.value.world[0].hasRenderable || parsed.value.world[1].hasRenderable || parsed.value.world[2].hasRenderable
		|| !parsed.value.entities[0].light.has_value() || parsed.value.entities[0].light->type != LightType::Directional
		|| !parsed.value.entities[1].light.has_value() || parsed.value.entities[1].light->type != LightType::Point
		|| !IsNearlyEqual(parsed.value.entities[1].light->range, 12.5f)
		|| !parsed.value.entities[2].light.has_value() || parsed.value.entities[2].light->type != LightType::Spot
		|| !IsNearlyEqual(parsed.value.entities[2].light->innerConeAngleDegrees, 10.0f)
		|| !IsNearlyEqual(parsed.value.entities[2].light->outerConeAngleDegrees, 25.0f)
		|| parsed.value.entities[2].light->enabled)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Light-only entities should parse directional, point, and spot lights");
	}

	const Result<std::string> written = WriteSceneDocument(parsed.value);
	const Result<SceneDocument> readBack = written
		? ReadSceneDocument(written.value)
		: MakeFail<SceneDocument>(written.error.code, written.error.message);
	if (!written || !readBack || readBack.value.entities.size() != 3
		|| readBack.value.world[1].hasRenderable
		|| !readBack.value.entities[2].light.has_value()
		|| readBack.value.entities[2].light->type != LightType::Spot)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Light-only entities should round-trip through WriteSceneDocument");
	}

	World world{};
	const Result<std::vector<WorldDocumentBinding>> instantiated = InstantiateScene(
		world,
		readBack.value,
		{},
		SceneRenderResources{});
	const WorldDocumentBinding* sunBinding = instantiated ? FindBinding(instantiated.value, 1) : nullptr;
	const WorldDocumentBinding* lampBinding = instantiated ? FindBinding(instantiated.value, 2) : nullptr;
	const WorldDocumentBinding* spotBinding = instantiated ? FindBinding(instantiated.value, 3) : nullptr;
	const LightComponent* sunLight = sunBinding == nullptr ? nullptr : world.Get<LightComponent>(sunBinding->entity);
	const LightComponent* lampLight = lampBinding == nullptr ? nullptr : world.Get<LightComponent>(lampBinding->entity);
	const LightComponent* spotLight = spotBinding == nullptr ? nullptr : world.Get<LightComponent>(spotBinding->entity);
	if (!instantiated || sunLight == nullptr || lampLight == nullptr || spotLight == nullptr
		|| world.Get<Renderable>(sunBinding->entity) != nullptr
		|| world.Get<Renderable>(lampBinding->entity) != nullptr
		|| world.Get<Renderable>(spotBinding->entity) != nullptr
		|| sunLight->type != LightType::Directional || !sunLight->castShadow
		|| lampLight->type != LightType::Point || !IsNearlyEqual(lampLight->range, 12.5f)
		|| spotLight->type != LightType::Spot || spotLight->enabled)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"InstantiateScene should spawn light-only entities without renderables");
	}

	const char* emptyEntity =
		R"({"version":1,"entities":[{"id":1,"name":"Empty","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]}}]})";
	const char* badLightType =
		R"({"version":1,"entities":[{"id":1,"name":"Bad","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"light":{"type":"area","color":[1,1,1],"intensity":1.0}}]})";
	const char* badSpotAngles =
		R"({"version":1,"entities":[{"id":1,"name":"BadSpot","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"light":{"type":"spot","color":[1,1,1],"intensity":1.0,"innerConeAngle":40.0,"outerConeAngle":20.0}}]})";
	if (ReadSceneDocument(emptyEntity) || ReadSceneDocument(badLightType) || ReadSceneDocument(badSpotAngles))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Invalid light or empty entities should be rejected");
	}

	return MakeOk();
}

} // namespace

Result<void> RunSceneDocumentLoadTests(const std::filesystem::path& assetsRoot)
{
	if (auto lightOnly = TestLightOnlyEntities(); !lightOnly)
	{
		return lightOnly;
	}

	if (auto written = TestWriteScene(); !written)
	{
		return written;
	}

	if (auto library = InitializePhysicsLibrary(); !library)
	{
		return library;
	}

	if (auto bound = TestBindScenePhysics(); !bound)
	{
		return bound;
	}

	const SceneDocument source = MakeScene();
	World world{};
	WorldSpawnDesc existingDesc{};
	existingDesc.name = "Existing";
	const EntityId existing = world.Spawn(std::move(existingDesc));

	const SceneMeshRef meshes[] = {
		{ "builtin:sphere", WorldMeshId{ 7, 1 } },
		{ "builtin:hull", WorldMeshId{ 8, 1 } },
		{ "builtin:box", WorldMeshId{ 9, 1 } },
	};
	SceneRenderResources render{};
	render.material = WorldMaterialId{ 3, 2 };
	render.baseColor = WorldTextureId{ 4, 1 };
	render.materialConstantsSlot = 5;

	const Result<std::vector<WorldDocumentBinding>> instantiated = InstantiateScene(
		world,
		source,
		meshes,
		render);
	const WorldDocumentBinding* sphereBinding = instantiated ? FindBinding(instantiated.value, 1) : nullptr;
	const WorldDocumentBinding* hullBinding = instantiated ? FindBinding(instantiated.value, 2) : nullptr;
	const WorldDocumentBinding* markerBinding = instantiated ? FindBinding(instantiated.value, 3) : nullptr;
	const Renderable* sphereRenderable = sphereBinding == nullptr ? nullptr : world.Get<Renderable>(sphereBinding->entity);
	const Renderable* markerRenderable = markerBinding == nullptr ? nullptr : world.Get<Renderable>(markerBinding->entity);
	const RigidBody* sphereBody = sphereBinding == nullptr ? nullptr : world.Get<RigidBody>(sphereBinding->entity);
	const RigidBody* hullBody = hullBinding == nullptr ? nullptr : world.Get<RigidBody>(hullBinding->entity);
	const RigidBody* markerBody = markerBinding == nullptr ? nullptr : world.Get<RigidBody>(markerBinding->entity);
	Result<PhysicsScene> created = instantiated ? BindRigidBodies(world) : MakeFail<PhysicsScene>(ErrorCode::InvalidArgument, "Scene did not instantiate");
	LitMaterialConstants sphereConstants{};
	const bool tintCopied = sphereRenderable != nullptr && sphereRenderable->overrides.parameters.size() == 1
		&& sphereRenderable->overrides.parameters[0].data.size() == sizeof(sphereConstants)
		&& sphereRenderable->overrides.parameters[0].bindingSlot == 5;
	if (tintCopied)
	{
		std::memcpy(&sphereConstants, sphereRenderable->overrides.parameters[0].data.data(), sizeof(sphereConstants));
	}

	if (!instantiated || sphereBinding == nullptr || hullBinding == nullptr || markerBinding == nullptr
		|| sphereRenderable == nullptr || markerRenderable == nullptr || !tintCopied
		|| sphereRenderable->mesh.Index != 7 || sphereRenderable->mesh.Generation != 1
		|| sphereRenderable->material.Index != 3 || sphereRenderable->overrides.baseColor.Index != 4
		|| !IsNearlyEqual(sphereConstants.tint[0], 0.90f) || !IsNearlyEqual(sphereConstants.tint[1], 0.35f)
		|| !IsNearlyEqual(sphereConstants.tint[2], 0.12f)
		|| !IsNearlyEqual(sphereConstants.shininess, 32.0f) || markerRenderable->mesh.Index != 9
		|| sphereBody == nullptr || hullBody == nullptr || markerBody != nullptr
		|| !created || !created.value.Unbind(sphereBinding->entity) || !created.value.Unbind(hullBinding->entity)
		|| created.value.Unbind(markerBinding->entity) || CountAlive(world) != 4 || !world.IsAlive(existing))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"InstantiateScene should resolve meshes, copy tint, and store rigid bodies");
	}

	const size_t aliveBeforeReject = CountAlive(world);
	SceneDocument missingMesh = source;
	missingMesh.world.resize(1);
	missingMesh.entities.resize(1);
	missingMesh.entities[0].mesh = "builtin:missing";
	const SceneMeshRef knownMeshes[] = {
		{ "builtin:sphere", WorldMeshId{ 7, 1 } },
	};
	const Result<std::vector<WorldDocumentBinding>> missingMeshResult = InstantiateScene(
		world,
		missingMesh,
		knownMeshes,
		render);

	const char* childPhysics =
		R"({"version":1,"entities":[{"id":1,"name":"Parent","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"renderable":{"mesh":"builtin:box","submesh":0,"layerMask":1,"visible":true,"tint":[1,1,1,1]}},{"id":2,"name":"Child","parent":1,"transform":{"position":[0,1,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"renderable":{"mesh":"builtin:sphere","submesh":0,"layerMask":1,"visible":true,"tint":[1,1,1,1]},"physics":{"motion":"dynamic","friction":0.2,"restitution":0,"mass":0,"shape":{"type":"sphere","radius":0.5}}}]})";
	const Result<SceneDocument> childResult = ReadSceneDocument(childPhysics);

	const char* unknownShape =
		R"({"version":1,"entities":[{"id":1,"name":"Bad","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"renderable":{"mesh":"builtin:sphere","submesh":0,"layerMask":1,"visible":true,"tint":[1,1,1,1]},"physics":{"motion":"dynamic","friction":0.2,"restitution":0,"mass":0,"shape":{"type":"cylinder","radius":0.5}}}]})";
	const Result<SceneDocument> shapeResult = ReadSceneDocument(unknownShape);
	const char* badCamera =
		R"({"version":1,"entities":[{"id":1,"name":"Bad","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"renderable":{"mesh":"builtin:sphere","submesh":0,"layerMask":1,"visible":true,"tint":[1,1,1,1]},"camera":{"fovY":"wide"}}]})";
	const Result<SceneDocument> cameraResult = ReadSceneDocument(badCamera);
	const char* embeddedMesh =
		R"({"version":1,"entities":[{"id":1,"name":"Bad","parent":null,"transform":{"position":[0,0,0],"rotation":[0,0,0,1],"scale":[1,1,1]},"renderable":{"mesh":"builtin:floor","submesh":0,"layerMask":1,"visible":true,"tint":[1,1,1,1]},"physics":{"motion":"static","friction":0.2,"restitution":0,"mass":0,"shape":{"type":"mesh","mesh":"builtin:floor","points":[[0,0,0],[1,0,0],[0,1,0]],"indices":[0,1,2]}}}]})";
	const Result<SceneDocument> embeddedResult = ReadSceneDocument(embeddedMesh);
	if (missingMeshResult || childResult || shapeResult || cameraResult || embeddedResult
		|| CountAlive(world) != aliveBeforeReject || !world.IsAlive(existing))
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"A rejected scene document should leave existing entities unchanged");
	}

	if (auto drop = TestPhysicsDropDocument(assetsRoot); !drop)
	{
		return drop;
	}

	SceneDocumentSubsystem fresh(assetsRoot);
	const std::filesystem::path scenePath = assetsRoot / "Scenes" / "PhysicsDrop.json";
	const std::filesystem::path missingPath = assetsRoot / "Scenes" / "Missing.json";
	const Result<void> read = fresh.ReadScene(scenePath);
	EditorSceneServices unpublished{};
	fresh.Publish(unpublished);
	const Result<void> failedPending = read ? fresh.ReadScene(missingPath) : read;
	EditorSceneServices stillUnpublished{};
	fresh.Publish(stillUnpublished);
	if (!read || failedPending || fresh.HasDocument() || !fresh.HasPending()
		|| unpublished.document != nullptr || stillUnpublished.document != nullptr)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"ReadScene should keep the document unpublished");
	}

	fresh.CommitPending();
	EditorSceneServices published{};
	fresh.Publish(published);
	const Result<void> failedPublished = fresh.ReadScene(missingPath);
	EditorSceneServices stillPublished{};
	fresh.Publish(stillPublished);
	if (fresh.HasPending() || !fresh.HasDocument() || failedPublished
		|| published.document == nullptr || published.document->entities.size() != 12
		|| published.path != scenePath || stillPublished.document != published.document
		|| stillPublished.path != scenePath)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"CommitPending should publish the scene, and a failed read should leave it");
	}

	SceneDocumentSubsystem kept(assetsRoot);
	SceneDocument original{};
	original.world.push_back({});
	original.world.back().name = "Kept";
	kept.SetDocument(std::move(original));
	kept.SetPath("Scenes/Kept.json");
	const Result<void> missing = kept.ReadScene(missingPath);
	EditorSceneServices keptServices{};
	kept.Publish(keptServices);
	if (missing || !kept.HasDocument() || kept.HasPending() || keptServices.document == nullptr
		|| keptServices.path != std::filesystem::path("Scenes/Kept.json")
		|| keptServices.document->world.empty() || keptServices.document->world.front().name != "Kept")
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"A failed scene read should leave the published document");
	}

	LOG_INFO(LogCategory::ECS, "SceneDocumentLoadTests passed");
	return MakeOk();
}
