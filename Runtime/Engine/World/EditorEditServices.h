#pragma once

#include "Runtime/Engine/World/World.h"

#include <cstdint>
#include <vector>

enum class EditorEditKind : uint8_t
{
	Spawn,
	Destroy,
	Duplicate,
	SetParent,
	Reload,
	Save,
};

// 責任: 編集用 World への操作1件を持つ。
// 役割: パネルは希望を積む。生成、削除、複製、親子、再読込、保存の反映は Engine が行う。
// 所有: EditorEditServices の列が値で持つ。
struct EditorEditRequest
{
	EditorEditKind kind = EditorEditKind::Save;
	WorldSpawnDesc spawn{};
	EntityId entity{};
	EntityId parent{};
};

// 責任: まだ反映していない編集依頼を、押された順で持つ。
// 役割: UI は Editor のときだけ積む。再生中と一時停止中の依頼は Engine が捨てる。
// 所有: Engine のメンバ。パネルはポインタを借りる。
struct EditorEditServices
{
	std::vector<EditorEditRequest> requests{};
};

inline void EnqueueEditorEdit(EditorEditServices& edits, EditorEditRequest request)
{
	edits.requests.push_back(std::move(request));
}
