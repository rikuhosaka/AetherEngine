#include "Runtime/Engine/EngineInstance/Subsystem/UiSubsystem.h"

#include "Runtime/Engine/Application/Subsystem/SubsystemContext.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Engine/EngineInstance/Subsystem/EditorUiSubsystem.h"
#include "Runtime/Engine/EngineInstance/Subsystem/Engine.h"
#include "Runtime/Engine/EngineInstance/Subsystem/InputSubsystem.h"

namespace
{
constexpr const char* kDependencies[] = { "Window" };
constexpr const char* kPresentDependencies[] = { "UI" };
} // namespace

UiSubsystem::UiSubsystem() = default;

UiSubsystem::~UiSubsystem() = default;

std::unique_ptr<ISubsystem> CreateUiSubsystem()
{
	return std::make_unique<UiSubsystem>();
}

std::unique_ptr<ISubsystem> CreateUiPresentSubsystem()
{
	return std::make_unique<UiPresentSubsystem>();
}

std::span<const char* const> UiSubsystem::GetDependencies() const
{
	return kDependencies;
}

Result<void> UiSubsystem::Initialize(SubsystemContext& /*ctx*/)
{
	return MakeOk();
}

void UiSubsystem::Tick(SubsystemContext& /*ctx*/, float /*deltaSeconds*/)
{
}

void UiSubsystem::Shutdown(SubsystemContext& /*ctx*/)
{
	m_services = {};
}

std::span<const char* const> UiPresentSubsystem::GetDependencies() const
{
	return kPresentDependencies;
}

Result<void> UiPresentSubsystem::Initialize(SubsystemContext& /*ctx*/)
{
	return MakeOk();
}

void UiPresentSubsystem::Tick(SubsystemContext& /*ctx*/, float /*deltaSeconds*/)
{
	UiSubsystem* ui = SubsystemRegistry::FindCurrent<UiSubsystem>();
	const UiServices* uiServices = ui != nullptr ? &ui->GetUi() : nullptr;
	if (uiServices == nullptr || !uiServices->frameStarted)
	{
		return;
	}

	if (InputSubsystem* input = SubsystemRegistry::FindCurrent<InputSubsystem>())
	{
		InputServices& inputServices = input->GetInput();
		const SessionServices* session = nullptr;
		if (Engine* engine = SubsystemRegistry::FindCurrent<Engine>())
		{
			session = &engine->GetSession();
		}
		// 視点操作中は Viewport 上のホバーを UI のマウス捕獲にしない。キーボードはそのまま。
		bool viewportLooking = false;
		if (EditorUiSubsystem* editorUi = SubsystemRegistry::FindCurrent<EditorUiSubsystem>())
		{
			viewportLooking = editorUi->IsViewportLooking();
		}
		if (session != nullptr && session->mode != SessionMode::Editor)
		{
			inputServices.mouseCaptured = uiServices->anyWindowHovered && !viewportLooking;
			inputServices.keyboardCaptured = uiServices->anyWindowHovered;
		}
		else
		{
			inputServices.mouseCaptured = uiServices->wantCaptureMouse && !viewportLooking;
			inputServices.keyboardCaptured = uiServices->wantCaptureKeyboard;
		}
	}
}

void UiPresentSubsystem::Shutdown(SubsystemContext& /*ctx*/)
{
}
