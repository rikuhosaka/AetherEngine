#include "Editor/UI/EditorPanel.h"

#include "Editor/UI/Details.h"
#include "Editor/UI/Outliner.h"
#include "Editor/UI/Stats.h"
#include "Editor/UI/Viewport.h"

#include "imgui.h"
#include "ImGuizmo.h"

#include <vector>

namespace
{
using EditorPanelDraw = void (*)(const EditorPanelContext&);

std::vector<EditorPanelDraw>& EditorPanels()
{
	static std::vector<EditorPanelDraw> panels;
	return panels;
}

[[nodiscard]] bool HasPanel(EditorPanelDraw draw)
{
	for (const EditorPanelDraw panel : EditorPanels())
	{
		if (panel == draw)
		{
			return true;
		}
	}

	return false;
}
} // namespace

bool RegisterEditorPanel(void (*draw)(const EditorPanelContext& context))
{
	if (draw == nullptr || HasPanel(draw))
	{
		return false;
	}

	EditorPanels().push_back(draw);
	return true;
}

void RegisterDefaultEditorPanels()
{
	(void)RegisterEditorPanel(&DrawViewport);
	(void)RegisterEditorPanel(&DrawStats);
	(void)RegisterEditorPanel(&DrawOutliner);
	(void)RegisterEditorPanel(&DrawDetails);
}

void DrawEditorPanels(const EditorPanelContext& context)
{
	// ImGui::NewFrame のあと、各パネルの Manipulate より前に一度だけ呼ぶ。
	ImGuizmo::BeginFrame();
	RegisterDefaultEditorPanels();
	for (const EditorPanelDraw draw : EditorPanels())
	{
		draw(context);
	}
}
