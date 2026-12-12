#pragma once

class SubsystemContext;
class World;
struct SceneDocument;
struct SessionServices;
struct WorldSelectionServices;
struct EditorEditServices;

// 責任: 1フレームのエディタパネルが共有する選択、文書、編集可否を持つ。
// 役割: EditorUi が ImGui フレームのあいだに作り、登録順に各パネルへ渡す。
// 所有: EditorUiSubsystem::Tick がスタックに作る。ポインタは借りる。
struct EditorPanelContext
{
	SubsystemContext* subsystem = nullptr;
	World* world = nullptr;
	WorldSelectionServices* selection = nullptr;
	const SceneDocument* document = nullptr;
	SessionServices* session = nullptr;
	EditorEditServices* edits = nullptr;
	bool editable = false;
};

// 同じ関数は一度だけ登録する。二度目と null は false。
[[nodiscard]] bool RegisterEditorPanel(void (*draw)(const EditorPanelContext& context));

// Viewport、Stats、Outliner、Details をこの順で一度だけ登録する。
void RegisterDefaultEditorPanels();

void DrawEditorPanels(const EditorPanelContext& context);
