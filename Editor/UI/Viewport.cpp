#include "Editor/UI/Viewport.h"

#include "Runtime/Core/Math/Camera.h"
#include "Runtime/Core/Math/Matrix.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Engine/EngineInstance/EngineRender.h"
#include "Runtime/Engine/EngineInstance/Subsystem/EditorUiSubsystem.h"
#include "Runtime/Engine/EngineInstance/Subsystem/Engine.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Engine/World/WorldExtract.h"

#include "imgui.h"
#include "ImGuizmo.h"

#include <cstring>

namespace
{
struct ScreenRect
{
	ImVec2 origin{};
	ImVec2 size{};
};

[[nodiscard]] bool HasGizmoTarget(const EditorPanelContext& context)
{
	if (!context.editable || context.world == nullptr || context.selection == nullptr)
	{
		return false;
	}

	const EntityId target = context.selection->primary;
	return target.IsValid() && context.world->IsAlive(target);
}

// 今フレームのシーンは、SetViewportSize を呼ぶ前のビューサイズで描かれる。
// 内容領域の縦横比がそれと違うときは、画像とギズモがそのビューの矩形を中央で共有する。
[[nodiscard]] ScreenRect ImageRectForRenderedView(
	ImVec2 contentOrigin,
	ImVec2 contentSize,
	uint32_t renderedWidth,
	uint32_t renderedHeight)
{
	ScreenRect rect{ contentOrigin, contentSize };
	if (renderedWidth == 0 || renderedHeight == 0 || contentSize.x < 1.0f || contentSize.y < 1.0f)
	{
		return rect;
	}

	const float renderedAspect = static_cast<float>(renderedWidth) / static_cast<float>(renderedHeight);
	const float contentAspect = contentSize.x / contentSize.y;
	constexpr float kAspectEpsilon = 0.0001f;
	if (contentAspect > renderedAspect + kAspectEpsilon)
	{
		rect.size.x = contentSize.y * renderedAspect;
		rect.origin.x += (contentSize.x - rect.size.x) * 0.5f;
	}
	else if (contentAspect + kAspectEpsilon < renderedAspect)
	{
		rect.size.y = contentSize.x / renderedAspect;
		rect.origin.y += (contentSize.y - rect.size.y) * 0.5f;
	}

	return rect;
}

void AlignGizmoToImage(const EditorPanelContext& context)
{
	const ImVec2 origin = ImGui::GetItemRectMin();
	const ImVec2 drawn = ImGui::GetItemRectSize();
	ImGuizmo::SetDrawlist(ImGui::GetWindowDrawList());
	ImGuizmo::SetOrthographic(false);
	ImGuizmo::SetRect(origin.x, origin.y, drawn.x, drawn.y);
	ImGuizmo::Enable(HasGizmoTarget(context));
}

// DirectXMath の行優先。平行移動は最後の行。
void StoreRowMajor(float destination[16], DirectX::FXMMATRIX matrix)
{
	DirectX::XMFLOAT4X4 stored{};
	DirectX::XMStoreFloat4x4(&stored, matrix);
	std::memcpy(destination, stored.m, sizeof(stored.m));
}

struct GizmoOperationState
{
	ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
	ImGuizmo::MODE mode = ImGuizmo::WORLD;
};

GizmoOperationState& GizmoOperation()
{
	static GizmoOperationState state{};
	return state;
}

void UpdateGizmoOperation()
{
	if (!ImGui::IsWindowHovered() || ImGui::GetIO().WantTextInput)
	{
		return;
	}

	GizmoOperationState& state = GizmoOperation();
	if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
	{
		state.operation = ImGuizmo::TRANSLATE;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_E, false))
	{
		state.operation = ImGuizmo::ROTATE;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_R, false))
	{
		state.operation = ImGuizmo::SCALE;
	}
	if (ImGui::IsKeyPressed(ImGuiKey_X, false))
	{
		state.mode = state.mode == ImGuizmo::LOCAL ? ImGuizmo::WORLD : ImGuizmo::LOCAL;
	}
}

void ApplyManipulatedWorld(const EditorPanelContext& context, const float worldMatrix[16]);

// BuildExtractedView と同じ LookAt と PerspectiveFovLH。幅と高さはそのビューのもの。
void DrawObjectGizmo(const EditorPanelContext& context, uint32_t viewWidth, uint32_t viewHeight)
{
	if (!HasGizmoTarget(context))
	{
		return;
	}
	if (viewWidth == 0 || viewHeight == 0)
	{
		ImGuizmo::Enable(false);
		return;
	}

	WorldCameraSample camera{};
	ExtractView(*context.world, camera);
	if (!camera.found)
	{
		// Manipulate を呼ばないとドラッグ状態が残る。視点操作を止め続けないよう解除する。
		ImGuizmo::Enable(false);
		return;
	}

	using namespace DirectX;
	const CameraState& state = camera.state;
	const XMVECTOR eye = XMLoadFloat3(&state.position);
	const XMVECTOR focus = XMVectorAdd(eye, XMLoadFloat3(&state.forward));
	const XMVECTOR up = XMLoadFloat3(&state.up);
	const float aspect = static_cast<float>(viewWidth) / static_cast<float>(viewHeight);

	float view[16]{};
	float projection[16]{};
	StoreRowMajor(view, Aether::Math::LookAt(eye, focus, up));
	StoreRowMajor(
		projection,
		Aether::Math::PerspectiveFovLH(
			XMConvertToRadians(state.lens.fovYDegrees),
			aspect,
			state.lens.nearPlane,
			state.lens.farPlane));

	float objectMatrix[16]{};
	StoreRowMajor(objectMatrix, context.world->GetWorldMatrix(context.selection->primary));

	const GizmoOperationState& operation = GizmoOperation();
	if (ImGuizmo::Manipulate(view, projection, operation.operation, operation.mode, objectMatrix))
	{
		ApplyManipulatedWorld(context, objectMatrix);
	}
}

// ワールド行列は local * parent。親がいるときは右から親の逆行列を掛け、ローカル TRS に分解する。
void ApplyManipulatedWorld(const EditorPanelContext& context, const float worldMatrix[16])
{
	using namespace DirectX;

	const EntityId target = context.selection->primary;
	TransformComponent* transform = context.world->GetTransform(target);
	if (transform == nullptr)
	{
		return;
	}

	XMFLOAT4X4 loaded{};
	std::memcpy(loaded.m, worldMatrix, sizeof(loaded.m));
	XMMATRIX local = XMLoadFloat4x4(&loaded);

	const EntityId parent = context.world->GetParent(target);
	if (parent.IsValid() && context.world->IsAlive(parent))
	{
		local = XMMatrixMultiply(local, Aether::Math::Inverse(context.world->GetWorldMatrix(parent)));
	}

	XMVECTOR scale{};
	XMVECTOR rotation{};
	XMVECTOR translation{};
	if (!XMMatrixDecompose(&scale, &rotation, &translation, local))
	{
		return;
	}

	XMStoreFloat3(&transform->position, translation);
	XMStoreFloat4(&transform->rotation, rotation);
	XMStoreFloat3(&transform->scale, scale);
}
} // namespace

void DrawViewport(const EditorPanelContext& context)
{
	ImGui::Begin("Viewport");
	const ImVec2 size = ImGui::GetContentRegionAvail();
	EditorUiSubsystem* editorUi = SubsystemRegistry::FindCurrent<EditorUiSubsystem>();
	const uint32_t renderedWidth = editorUi != nullptr ? editorUi->GetViewportWidth() : 0;
	const uint32_t renderedHeight = editorUi != nullptr ? editorUi->GetViewportHeight() : 0;
	if (editorUi != nullptr && size.x >= 1.0f && size.y >= 1.0f)
	{
		editorUi->SetViewportSize(
			static_cast<uint32_t>(size.x),
			static_cast<uint32_t>(size.y));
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
		const ImVec2 contentOrigin = ImGui::GetCursorScreenPos();
		const ScreenRect image = ImageRectForRenderedView(contentOrigin, size, renderedWidth, renderedHeight);
		const bool fitted = image.origin.x != contentOrigin.x || image.origin.y != contentOrigin.y
			|| image.size.x != size.x || image.size.y != size.y;
		if (fitted)
		{
			ImGui::Dummy(size);
			ImGui::SetCursorScreenPos(image.origin);
		}

		ImGui::Image(static_cast<ImTextureID>(textureId), image.size);
		imageHovered = ImGui::IsItemHovered();
		AlignGizmoToImage(context);
		const uint32_t viewWidth = renderedWidth != 0 ? renderedWidth : static_cast<uint32_t>(image.size.x);
		const uint32_t viewHeight = renderedHeight != 0 ? renderedHeight : static_cast<uint32_t>(image.size.y);
		DrawObjectGizmo(context, viewWidth, viewHeight);
	}
	else
	{
		ImGuizmo::Enable(false);
	}

	// 相対マウスはカーソルを中央へ戻すので、ホバーが外れても右ボタンを離すまで維持する。
	// 押下は ImGui で見る。Viewport 上では前フレームの捕獲で InputState の右ボタンが消えている。
	// ギズモのドラッグ中は視点を始めず、進行中の視点操作も離す。UiPresent は視点中だけマウスをカメラへ渡す。
	UpdateGizmoOperation();

	if (editorUi != nullptr)
	{
		const bool gizmoUsing = ImGuizmo::IsUsing();
		if (!gizmoUsing && imageHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			editorUi->SetViewportLooking(true);
		}
		if (gizmoUsing || !ImGui::IsMouseDown(ImGuiMouseButton_Right))
		{
			editorUi->SetViewportLooking(false);
		}
	}
	ImGui::End();
}
