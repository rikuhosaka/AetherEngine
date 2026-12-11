#pragma once

#include "Runtime/Engine/World/EntityId.h"

#include <cstddef>
#include <cstdint>
#include <vector>

// 責任: エディタが選んでいるエンティティの並びと、Details が描く1件を持つ。
// 役割: primary は Details が描く対象。selected は選ばれている並びで、Outliner が強調する。
//       世代が変わったときと、選んだエンティティが死んだときに空になる。
// 所有: EditorUiSubsystem がメンバとして持つ。パネルは EditorPanelContext から借りる。
struct WorldSelectionServices
{
	EntityId primary{};
	std::vector<EntityId> selected{};
	uint32_t worldGeneration = 0;
};

inline void ClearWorldSelection(WorldSelectionServices& selection)
{
	selection.primary = {};
	selection.selected.clear();
}

inline bool ContainsSelection(const WorldSelectionServices& selection, EntityId id)
{
	for (const EntityId selected : selection.selected)
	{
		if (selected == id)
		{
			return true;
		}
	}

	return false;
}

// 並びをこの1件だけにし、Details の対象もこれに合わせる。
inline void SelectOnly(WorldSelectionServices& selection, EntityId id)
{
	selection.selected.clear();
	selection.selected.push_back(id);
	selection.primary = id;
}

// 並びにあれば外し、無ければ足す。外した対象が primary なら、残りの最後か空へ移す。
inline void ToggleSelected(WorldSelectionServices& selection, EntityId id)
{
	for (size_t index = 0; index < selection.selected.size(); ++index)
	{
		if (selection.selected[index] != id)
		{
			continue;
		}

		selection.selected.erase(selection.selected.begin() + static_cast<std::ptrdiff_t>(index));
		if (selection.primary == id)
		{
			selection.primary = selection.selected.empty() ? EntityId{} : selection.selected.back();
		}
		return;
	}

	selection.selected.push_back(id);
	selection.primary = id;
}
