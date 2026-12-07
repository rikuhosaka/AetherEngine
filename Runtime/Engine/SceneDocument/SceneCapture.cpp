#include "Runtime/Engine/SceneDocument/SceneCapture.h"

#include "Runtime/Engine/SceneDocument/SceneComponentMap.h"
#include "Runtime/Engine/World/Component/DocumentEntityId.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Renderer/Scene/FbxSceneAssets.h"

#include <cstring>
#include <string>
#include <utility>

namespace
{
[[nodiscard]] bool SameIds(const SceneDocument& document)
{
	if (document.world.size() != document.entities.size())
	{
		return false;
	}

	for (size_t index = 0; index < document.world.size(); ++index)
	{
		if (document.world[index].id != document.entities[index].id)
		{
			return false;
		}
	}

	return true;
}

void CopyLiveTint(const Renderable& renderable, float tint[4])
{
	if (renderable.overrides.parameters.empty())
	{
		return;
	}

	const WorldMaterialParameterBlock& block = renderable.overrides.parameters.front();
	if (block.data.size() != sizeof(LitMaterialConstants))
	{
		return;
	}

	LitMaterialConstants constants{};
	std::memcpy(&constants, block.data.data(), sizeof(constants));
	std::memcpy(tint, constants.tint, sizeof(float) * 4);
}

[[nodiscard]] EntityId FindDocumentEntity(const World& world, uint32_t id)
{
	EntityId found{};
	world.ForEach<DocumentEntityId>([&found, id](EntityId entity, const DocumentEntityId& component) {
		if (!found.IsValid() && component.id == id)
		{
			found = entity;
		}
	});
	return found;
}
} // namespace

Result<SceneDocument> CaptureScene(const World& world, const SceneDocument& authored)
{
	if (!SameIds(authored))
	{
		return FailRuntime<SceneDocument>(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document entities must match the world document");
	}

	SceneDocument captured{};
	captured.world.reserve(authored.world.size());
	captured.entities.reserve(authored.entities.size());

	for (size_t index = 0; index < authored.world.size(); ++index)
	{
		const WorldDocumentEntity& authoredWorld = authored.world[index];
		const EntityId entity = FindDocumentEntity(world, authoredWorld.id);
		if (!world.IsAlive(entity))
		{
			return FailRuntime<SceneDocument>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene capture requires a live editor entity");
		}

		const bool model = !authored.entities[index].model.empty();
		const bool hasMesh = !authored.entities[index].mesh.empty();
		const bool expectRenderable = !model && hasMesh;
		const TransformComponent* transform = world.GetTransform(entity);
		const Renderable* renderable = world.Get<Renderable>(entity);
		const LightComponent* liveLight = world.Get<LightComponent>(entity);
		if (transform == nullptr
			|| (expectRenderable && renderable == nullptr)
			|| (!expectRenderable && renderable != nullptr)
			|| (!model && !hasMesh && liveLight == nullptr))
		{
			return FailRuntime<SceneDocument>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene capture requires a live editor entity");
		}

		WorldDocumentEntity capturedWorld = authoredWorld;
		capturedWorld.name = std::string(world.GetName(entity));
		capturedWorld.hasRenderable = expectRenderable;
		if (expectRenderable)
		{
			capturedWorld.submeshIndex = renderable->submeshIndex;
			capturedWorld.layerMask = renderable->layerMask;
			capturedWorld.visible = renderable->visible;
		}

		const EntityId parent = world.GetParent(entity);
		if (!parent.IsValid())
		{
			capturedWorld.parent = 0;
		}
		else
		{
			const DocumentEntityId* parentId = world.Get<DocumentEntityId>(parent);
			if (parentId == nullptr)
			{
				return FailRuntime<SceneDocument>(
					LogCategory::ECS,
					ErrorCode::InvalidArgument,
					"Scene capture parent is missing from the document");
			}

			capturedWorld.parent = parentId->id;
		}

		SceneEntity capturedEntity = authored.entities[index];
		capturedEntity.transform = ToSceneTransform(*transform);
		if (renderable != nullptr)
		{
			CopyLiveTint(*renderable, capturedEntity.tint);
		}
		if (const RigidBody* body = world.Get<RigidBody>(entity))
		{
			capturedEntity.body = ToSceneRigidBody(*body);
		}
		else
		{
			capturedEntity.body.reset();
		}

		if (const CameraComponent* camera = world.Get<CameraComponent>(entity))
		{
			capturedEntity.camera = ToSceneCamera(*camera);
		}
		else
		{
			capturedEntity.camera.reset();
		}

		if (const LightComponent* light = world.Get<LightComponent>(entity))
		{
			capturedEntity.light = ToSceneLight(*light);
		}
		else
		{
			capturedEntity.light.reset();
		}

		captured.world.push_back(std::move(capturedWorld));
		captured.entities.push_back(std::move(capturedEntity));
	}

	return MakeOk(std::move(captured));
}
