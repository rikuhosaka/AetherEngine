#pragma once

class EngineRender;
class SubsystemContext;
class World;
struct EditorEditServices;
struct SceneContentServices;
struct SessionServices;

// 編集依頼を編集用 World へ順に反映する。セッションが Editor でなければ列を捨てる。
// 失敗した件で止め、残りの依頼も捨てる。プレイセッションの切替より前に呼ぶ。
void ApplyEditorEdits(
	World& editorWorld,
	EditorEditServices& edits,
	SessionServices& session,
	SceneContentServices& content,
	SubsystemContext& ctx,
	EngineRender* render);
