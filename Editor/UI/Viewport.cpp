#include "Editor/UI/Viewport.h"

#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Engine/EngineInstance/EngineRender.h"
#include "Runtime/Engine/EngineInstance/Subsystem/EditorUiSubsystem.h"
#include "Runtime/Engine/EngineInstance/Subsystem/Engine.h"

#include "imgui.h"

void DrawViewport(const EditorPanelContext& /*context*/)
{
	ImGui::Begin("Viewport");
	const ImVec2 size = ImGui::GetContentRegionAvail();
	EditorUiSubsystem* editorUi = SubsystemRegistry::FindCurrent<EditorUiSubsystem>();
	if (editorUi != nullptr)
	{
		if (size.x >= 1.0f && size.y >= 1.0f)
		{
			editorUi->SetViewportSize(
				static_cast<uint32_t>(size.x),
				static_cast<uint32_t>(size.y));
		}
	}

	uint64_t textureId = 0;
	if (Engine* engine = SubsystemRegistry::FindCurrent<Engine>())
	{
		if (EngineRender* render = engine->GetRender())
		{
			textureId = render->GetViewportTextureId();
		}
	}

	bool imageHovered = false;
	if (textureId != 0 && size.x >= 1.0f && size.y >= 1.0f)
	{
		ImGui::Image(static_cast<ImTextureID>(textureId), size);
		imageHovered = ImGui::IsItemHovered();
	}

	// 相対マウスはカーソルを中央へ戻すので、ホバーが外れても右ボタンを離すまで維持する。
	// 押下は ImGui で見る。Viewport 上では前フレームの捕獲で InputState の右ボタンが消えている。
	if (editorUi != nullptr)
	{
		if (imageHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			editorUi->SetViewportLooking(true);
		}
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Right))
		{
			editorUi->SetViewportLooking(false);
		}
	}
	ImGui::End();
}
