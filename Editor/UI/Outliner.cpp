#include "Editor/UI/Outliner.h"

#include "Editor/UI/WorldSelectionServices.h"
#include "Runtime/Engine/World/World.h"

#include "imgui.h"

#include <string_view>
#include <vector>

namespace
{
constexpr int kMaxOutlinerDepth = 64;

void DrawEntity(const World& world, EntityId id, WorldSelectionServices* selection, int depth)
{
	if (depth >= kMaxOutlinerDepth)
	{
		return;
	}

	std::vector<EntityId> children;
	world.ForEachChild(id, [&children](EntityId child) {
		children.push_back(child);
	});

	const bool leaf = children.empty() || depth + 1 >= kMaxOutlinerDepth;
	ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
	if (leaf)
	{
		flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
	}
	if (selection != nullptr && ContainsSelection(*selection, id))
	{
		flags |= ImGuiTreeNodeFlags_Selected;
	}

	ImGui::PushID(static_cast<int>(id.Index));
	ImGui::PushID(static_cast<int>(id.Generation));

	const std::string_view name = world.GetName(id);
	const bool open = name.empty()
		? ImGui::TreeNodeEx("##entity", flags, "Entity %u:%u", id.Index, id.Generation)
		: ImGui::TreeNodeEx("##entity", flags, "%.*s", static_cast<int>(name.size()), name.data());
	if (selection != nullptr && ImGui::IsItemClicked())
	{
		if (ImGui::GetIO().KeyCtrl)
		{
			ToggleSelected(*selection, id);
		}
		else
		{
			SelectOnly(*selection, id);
		}
	}

	if (open && !leaf)
	{
		for (const EntityId child : children)
		{
			DrawEntity(world, child, selection, depth + 1);
		}
		ImGui::TreePop();
	}

	ImGui::PopID();
	ImGui::PopID();
}
} // namespace

void RemoveDeadSelection(const World* world, WorldSelectionServices& selection)
{
	if (world == nullptr)
	{
		ClearWorldSelection(selection);
		return;
	}

	std::vector<EntityId> alive;
	alive.reserve(selection.selected.size());
	for (const EntityId id : selection.selected)
	{
		if (world->IsAlive(id))
		{
			alive.push_back(id);
		}
	}

	selection.selected = std::move(alive);
	if (!ContainsSelection(selection, selection.primary))
	{
		selection.primary = selection.selected.empty() ? EntityId{} : selection.selected.back();
	}
}

void DrawOutliner(const EditorPanelContext& context)
{
	const World* world = context.world;
	WorldSelectionServices* selection = context.selection;
	if (selection != nullptr)
	{
		RemoveDeadSelection(world, *selection);
	}

	ImGui::Begin("Outliner");
	if (world != nullptr)
	{
		world->ForEachRoot([&world, selection](EntityId id) {
			DrawEntity(*world, id, selection, 0);
		});
	}
	ImGui::End();
}
