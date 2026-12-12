#include "Runtime/Engine/EngineInstance/Subsystem/EditorUiSubsystem.h"

#include "Editor/UI/Details.h"
#include "Editor/UI/EditorPanel.h"

#include "Runtime/Engine/Application/Subsystem/SubsystemContext.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Engine/EngineInstance/Subsystem/Engine.h"
#include "Runtime/Engine/EngineInstance/Subsystem/SceneDocumentSubsystem.h"
#include "Runtime/Engine/EngineInstance/Subsystem/UiSubsystem.h"
#include "Runtime/Engine/World/World.h"

namespace
{
constexpr const char* kDependencies[] = { "UI" };
} // namespace

std::unique_ptr<ISubsystem> CreateEditorUiSubsystem()
{
	return std::make_unique<EditorUiSubsystem>();
}

std::span<const char* const> EditorUiSubsystem::GetDependencies() const
{
	return kDependencies;
}

Result<void> EditorUiSubsystem::Initialize(SubsystemContext& /*ctx*/)
{
	RegisterDefaultDetailsDrawers();
	RegisterDefaultEditorPanels();
	return MakeOk();
}

void EditorUiSubsystem::Tick(SubsystemContext& ctx, float /*deltaSeconds*/)
{
	UiSubsystem* ui = SubsystemRegistry::FindCurrent<UiSubsystem>();
	const UiServices* uiServices = ui != nullptr ? &ui->GetUi() : nullptr;
	if (uiServices == nullptr || !uiServices->frameStarted)
	{
		return;
	}

	Engine* engine = SubsystemRegistry::FindCurrent<Engine>();
	WorldServices* worldServices = engine != nullptr ? &engine->GetWorldServices() : nullptr;
	const uint32_t worldGeneration = worldServices != nullptr ? worldServices->generation : 0;
	if (m_selection.worldGeneration != worldGeneration)
	{
		ClearWorldSelection(m_selection);
		m_selection.worldGeneration = worldGeneration;
	}

	SessionServices* session = engine != nullptr ? &engine->GetSession() : nullptr;
	EditorEditServices* edits = engine != nullptr ? &engine->GetEdits() : nullptr;
	const bool editable = session != nullptr && session->mode == SessionMode::Editor;
	World* world = worldServices != nullptr ? worldServices->world : nullptr;
	SceneDocumentSubsystem* sceneDocument = SubsystemRegistry::FindCurrent<SceneDocumentSubsystem>();
	const SceneDocument* document = sceneDocument != nullptr ? sceneDocument->GetPublishedDocument() : nullptr;
	const EditorPanelContext panel{ &ctx, world, &m_selection, document, session, edits, editable };
	DrawEditorPanels(panel);
}

void EditorUiSubsystem::SetViewportSize(uint32_t width, uint32_t height) noexcept
{
	if (width == 0 || height == 0)
	{
		return;
	}

	m_viewportWidth = width;
	m_viewportHeight = height;
}

void EditorUiSubsystem::Shutdown(SubsystemContext& /*ctx*/)
{
	m_selection = {};
	m_viewportWidth = 0;
	m_viewportHeight = 0;
	m_viewportLooking = false;
}
