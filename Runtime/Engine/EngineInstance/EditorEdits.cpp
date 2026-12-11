#include "Runtime/Engine/EngineInstance/EditorEdits.h"

#include "Editor/UI/WorldSelectionServices.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemContext.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Engine/EngineInstance/EngineRender.h"
#include "Runtime/Engine/EngineInstance/Subsystem/EditorUiSubsystem.h"
#include "Runtime/Engine/EngineInstance/Subsystem/SceneDocumentSubsystem.h"
#include "Runtime/Engine/World/Component/CameraComponent.h"
#include "Runtime/Engine/World/Component/DocumentEntityId.h"
#include "Runtime/Engine/World/Component/LightComponent.h"
#include "Runtime/Engine/World/Component/Renderable.h"
#include "Runtime/Engine/World/Component/RigidBody.h"
#include "Runtime/Engine/World/EditorEditServices.h"
#include "Runtime/Engine/World/SceneContentServices.h"
#include "Runtime/Engine/World/SessionServices.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"

#include <filesystem>
#include <utility>
#include <vector>

namespace
{
[[nodiscard]] WorldSelectionServices* FindEditorSelection()
{
	EditorUiSubsystem* editorUi = SubsystemRegistry::FindCurrent<EditorUiSubsystem>();
	return editorUi != nullptr ? &editorUi->GetSelection() : nullptr;
}

void SelectSpawned(EntityId id)
{
	if (!id.IsValid())
	{
		return;
	}

	if (WorldSelectionServices* selection = FindEditorSelection())
	{
		SelectOnly(*selection, id);
	}
}

template<typename T>
[[nodiscard]] bool CopyComponent(World& world, EntityId source, EntityId destination)
{
	const T* component = world.Get<T>(source);
	if (component == nullptr)
	{
		return true;
	}

	return world.Add<T>(destination, *component);
}

[[nodiscard]] Result<void> ApplySpawn(World& world, WorldSpawnDesc spawn)
{
	const EntityId id = world.Spawn(std::move(spawn));
	if (!id.IsValid())
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::RuntimeError, "Editor spawn was rejected");
	}

	SelectSpawned(id);
	return MakeOk();
}

[[nodiscard]] Result<void> ApplyDestroy(World& world, EntityId entity)
{
	if (!world.IsAlive(entity))
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor destroy requires a live entity");
	}

	world.Destroy(entity);
	return MakeOk();
}

[[nodiscard]] Result<void> ApplyDuplicate(World& world, EntityId source)
{
	if (!world.IsAlive(source))
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor duplicate requires a live entity");
	}

	const TransformComponent* transform = world.GetTransform(source);
	if (transform == nullptr)
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor duplicate requires a transform");
	}

	WorldSpawnDesc spawn{};
	spawn.name = std::string(world.GetName(source));
	spawn.transform = *transform;
	spawn.parent = world.GetParent(source);
	const EntityId spawned = world.Spawn(std::move(spawn));
	if (!spawned.IsValid())
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::RuntimeError, "Editor duplicate was rejected");
	}

	const bool copied = CopyComponent<Renderable>(world, source, spawned)
		&& CopyComponent<RigidBody>(world, source, spawned)
		&& CopyComponent<CameraComponent>(world, source, spawned)
		&& CopyComponent<LightComponent>(world, source, spawned);
	if (!copied)
	{
		world.Destroy(spawned);
		return FailRuntime(LogCategory::ECS, ErrorCode::RuntimeError, "Editor duplicate was rejected");
	}

	SelectSpawned(spawned);
	return MakeOk();
}

[[nodiscard]] Result<void> ApplySetParent(World& world, EntityId entity, EntityId parent)
{
	if (!world.SetParent(entity, parent))
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor parent change was rejected");
	}

	return MakeOk();
}

void DestroyDocumentEntities(World& world, const std::vector<EntityId>& entities)
{
	for (const EntityId entity : entities)
	{
		if (world.IsAlive(entity))
		{
			world.Destroy(entity);
		}
	}
}

[[nodiscard]] Result<void> ApplyReload(
	World& editorWorld,
	SceneContentServices& content,
	SubsystemContext& ctx,
	EngineRender* render)
{
	SceneDocumentSubsystem* scene = SubsystemRegistry::FindCurrent<SceneDocumentSubsystem>();
	if (scene == nullptr || render == nullptr)
	{
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor reload requires the open scene");
	}

	const std::filesystem::path path = scene->GetOpenScenePath();
	if (auto read = scene->ReadScene(path); !read)
	{
		return read;
	}

	std::vector<EntityId> previous{};
	editorWorld.ForEach<DocumentEntityId>([&previous](EntityId entity, const DocumentEntityId&) {
		previous.push_back(entity);
	});

	auto recording = render->BeginRecording();
	if (!recording)
	{
		scene->DiscardPending();
		return MakeFail(recording.error.code, recording.error.message);
	}

	ctx.SetFrameSlot(recording.value);
	Result<std::vector<WorldDocumentBinding>> instantiated = render->UploadPendingScene(*scene, editorWorld);
	if (!instantiated)
	{
		render->AbortRecording();
		scene->DiscardPending();
		return MakeFail(instantiated.error.code, instantiated.error.message);
	}

	if (auto submitted = render->SubmitAndWait(); !submitted)
	{
		std::vector<EntityId> spawned{};
		spawned.reserve(instantiated.value.size());
		for (const WorldDocumentBinding& binding : instantiated.value)
		{
			spawned.push_back(binding.entity);
		}

		DestroyDocumentEntities(editorWorld, spawned);
		scene->DiscardPending();
		return submitted;
	}

	DestroyDocumentEntities(editorWorld, previous);
	scene->CommitPending();
	content.loaded = true;
	return MakeOk();
}

[[nodiscard]] Result<void> ApplyRequest(World& editorWorld, EditorEditRequest& request, SceneContentServices& content, SubsystemContext& ctx, EngineRender* render)
{
	switch (request.kind)
	{
	case EditorEditKind::Spawn:
		return ApplySpawn(editorWorld, std::move(request.spawn));
	case EditorEditKind::Destroy:
		return ApplyDestroy(editorWorld, request.entity);
	case EditorEditKind::Duplicate:
		return ApplyDuplicate(editorWorld, request.entity);
	case EditorEditKind::SetParent:
		return ApplySetParent(editorWorld, request.entity, request.parent);
	case EditorEditKind::Reload:
		return ApplyReload(editorWorld, content, ctx, render);
	case EditorEditKind::Save:
		if (SceneDocumentSubsystem* scene = SubsystemRegistry::FindCurrent<SceneDocumentSubsystem>())
		{
			return scene->Save(editorWorld);
		}
		return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor save requires the open scene");
	}

	return FailRuntime(LogCategory::ECS, ErrorCode::InvalidArgument, "Editor edit request is unknown");
}
} // namespace

void ApplyEditorEdits(
	World& editorWorld,
	EditorEditServices& edits,
	SessionServices& session,
	SceneContentServices& content,
	SubsystemContext& ctx,
	EngineRender* render)
{
	if (edits.requests.empty())
	{
		return;
	}

	if (session.mode != SessionMode::Editor)
	{
		edits.requests.clear();
		return;
	}

	std::vector<EditorEditRequest> requests = std::move(edits.requests);
	edits.requests.clear();
	for (EditorEditRequest& request : requests)
	{
		const Result<void> applied = ApplyRequest(editorWorld, request, content, ctx, render);
		if (!applied)
		{
			LogResult(applied, LogCategory::ECS);
			return;
		}
	}
}
