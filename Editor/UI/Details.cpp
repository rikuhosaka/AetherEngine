#include "Editor/UI/Details.h"

#include "Editor/UI/WorldSelectionServices.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"
#include "Runtime/Engine/World/Component/CameraComponent.h"
#include "Runtime/Engine/World/Component/DocumentEntityId.h"
#include "Runtime/Engine/World/Component/LightComponent.h"
#include "Runtime/Engine/World/Component/Renderable.h"
#include "Runtime/Engine/World/Component/RigidBody.h"
#include "Runtime/Engine/World/Component/TransformComponent.h"
#include "Runtime/Engine/World/World.h"
#include "Runtime/Renderer/Scene/FbxSceneAssets.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string_view>

namespace
{
struct EulerDisplay
{
	EntityId entity{};
	float degrees[3]{};
	bool valid = false;
	bool wasEditable = false;
};

EulerDisplay& EulerDisplayState()
{
	static EulerDisplay display{};
	return display;
}

void EulerDegreesFromQuaternion(const DirectX::XMFLOAT4& rotation, float outDegrees[3])
{
	const DirectX::XMMATRIX matrix = DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&rotation));
	DirectX::XMFLOAT4X4 stored{};
	DirectX::XMStoreFloat4x4(&stored, matrix);

	const float pitch = std::asinf(std::clamp(-stored._32, -1.0f, 1.0f));
	float yaw = 0.0f;
	float roll = 0.0f;
	if (std::fabs(stored._32) > 0.9999f)
	{
		yaw = std::atan2f(-stored._13, stored._11);
	}
	else
	{
		yaw = std::atan2f(stored._31, stored._33);
		roll = std::atan2f(stored._12, stored._22);
	}

	constexpr float kRadiansToDegrees = 180.0f / DirectX::XM_PI;
	outDegrees[0] = pitch * kRadiansToDegrees;
	outDegrees[1] = yaw * kRadiansToDegrees;
	outDegrees[2] = roll * kRadiansToDegrees;
}

void QuaternionFromEulerDegrees(const float degrees[3], DirectX::XMFLOAT4& rotation)
{
	constexpr float kDegreesToRadians = DirectX::XM_PI / 180.0f;
	const DirectX::XMVECTOR quaternion = DirectX::XMQuaternionRotationRollPitchYaw(
		degrees[0] * kDegreesToRadians,
		degrees[1] * kDegreesToRadians,
		degrees[2] * kDegreesToRadians);
	DirectX::XMStoreFloat4(&rotation, quaternion);
}

void DrawTransform(TransformComponent& transform, EntityId id, bool editable)
{
	EulerDisplay& euler = EulerDisplayState();
	const bool refreshEuler = !editable || !euler.wasEditable || !euler.valid || euler.entity != id;
	if (refreshEuler)
	{
		EulerDegreesFromQuaternion(transform.rotation, euler.degrees);
		euler.entity = id;
		euler.valid = true;
	}

	float position[3] = { transform.position.x, transform.position.y, transform.position.z };
	float scale[3] = { transform.scale.x, transform.scale.y, transform.scale.z };

	ImGui::BeginDisabled(!editable);
	const bool positionChanged = ImGui::DragFloat3("Position", position, 0.01f);
	ImGui::TextUnformatted("Pitch, yaw, roll (degrees)");
	const bool rotationChanged = ImGui::DragFloat3("Rotation", euler.degrees, 1.0f);
	const bool scaleChanged = ImGui::DragFloat3("Scale", scale, 0.01f);
	ImGui::EndDisabled();

	if (positionChanged)
	{
		transform.position = { position[0], position[1], position[2] };
	}
	if (rotationChanged)
	{
		QuaternionFromEulerDegrees(euler.degrees, transform.rotation);
	}
	if (scaleChanged)
	{
		transform.scale = { scale[0], scale[1], scale[2] };
	}

	euler.wasEditable = editable;
}

void DrawLight(LightComponent& light, const DetailsDrawContext& context)
{
	if (!ImGui::CollapsingHeader("Light", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}

	bool enabled = light.enabled;
	int typeIndex = static_cast<int>(light.type);
	const char* typeNames[] = { "Directional", "Point", "Spot" };
	float color[3] = { light.color[0], light.color[1], light.color[2] };
	float intensity = light.intensity;
	float range = light.range;
	float innerCone = light.innerConeAngleDegrees;
	float outerCone = light.outerConeAngleDegrees;
	bool castShadow = light.castShadow;

	bool rangeChanged = false;
	bool innerChanged = false;
	bool outerChanged = false;
	bool castShadowChanged = false;

	ImGui::BeginDisabled(!context.editable);
	const bool enabledChanged = ImGui::Checkbox("Enabled", &enabled);
	const bool typeChanged = ImGui::Combo("Type", &typeIndex, typeNames, 3);
	const bool colorChanged = ImGui::ColorEdit3("Color", color);
	const bool intensityChanged = ImGui::DragFloat("Intensity", &intensity, 0.01f, 0.0f, 100000.0f);
	if (light.type == LightType::Directional)
	{
		castShadowChanged = ImGui::Checkbox("Cast shadow", &castShadow);
	}
	if (light.type == LightType::Point || light.type == LightType::Spot)
	{
		rangeChanged = ImGui::DragFloat("Range", &range, 0.1f, 0.01f, 100000.0f);
	}
	if (light.type == LightType::Spot)
	{
		innerChanged = ImGui::DragFloat("Inner cone angle", &innerCone, 0.5f, 0.0f, 89.0f);
		outerChanged = ImGui::DragFloat("Outer cone angle", &outerCone, 0.5f, 0.0f, 89.0f);
	}
	ImGui::EndDisabled();

	if (enabledChanged)
	{
		light.enabled = enabled;
	}
	if (typeChanged && typeIndex >= 0 && typeIndex <= static_cast<int>(LightType::Spot))
	{
		light.type = static_cast<LightType>(typeIndex);
		if (light.type != LightType::Directional)
		{
			light.castShadow = false;
		}
	}
	if (colorChanged)
	{
		light.color[0] = color[0];
		light.color[1] = color[1];
		light.color[2] = color[2];
	}
	if (intensityChanged)
	{
		light.intensity = intensity < 0.0f ? 0.0f : intensity;
	}
	if (castShadowChanged)
	{
		light.castShadow = castShadow;
	}
	if (rangeChanged)
	{
		light.range = std::max(range, 0.01f);
	}
	if (innerChanged || outerChanged)
	{
		innerCone = std::clamp(innerCone, 0.0f, 89.0f);
		outerCone = std::clamp(outerCone, 0.0f, 89.0f);
		if (innerChanged && outerCone < innerCone)
		{
			outerCone = innerCone;
		}
		else if (outerChanged && innerCone > outerCone)
		{
			innerCone = outerCone;
		}
		light.innerConeAngleDegrees = innerCone;
		light.outerConeAngleDegrees = outerCone;
	}
}

void DrawCamera(CameraComponent& camera, const DetailsDrawContext& context)
{
	if (!ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}

	float fovYDegrees = camera.fovYDegrees;
	float nearPlane = camera.nearPlane;
	float farPlane = camera.farPlane;

	ImGui::BeginDisabled(!context.editable);
	const bool fovChanged = ImGui::DragFloat("Field of view", &fovYDegrees, 0.1f, 1.0f, 179.0f);
	const bool nearChanged = ImGui::DragFloat("Near", &nearPlane, 0.01f, 0.001f, 100000.0f);
	const bool farChanged = ImGui::DragFloat("Far", &farPlane, 1.0f, 0.01f, 1000000.0f);
	ImGui::EndDisabled();

	if (fovChanged)
	{
		camera.fovYDegrees = std::clamp(fovYDegrees, 1.0f, 179.0f);
	}
	if (nearChanged || farChanged)
	{
		nearPlane = std::max(nearPlane, 0.001f);
		if (farPlane <= nearPlane)
		{
			farPlane = nearPlane + 0.01f;
		}
		camera.nearPlane = nearPlane;
		camera.farPlane = farPlane;
	}
}

[[nodiscard]] bool IsPrimitiveShape(PhysicsShapeType type)
{
	return type == PhysicsShapeType::Box
		|| type == PhysicsShapeType::Sphere
		|| type == PhysicsShapeType::Capsule;
}

void ResetPrimitiveShape(RigidBodyShape& shape, PhysicsShapeType type)
{
	shape = {};
	shape.type = type;
}

void DrawRigidBody(RigidBody& body, const DetailsDrawContext& context)
{
	if (!ImGui::CollapsingHeader("Rigid Body", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}

	int motion = static_cast<int>(body.motion);
	float friction = body.friction;
	float restitution = body.restitution;
	float mass = body.mass;
	const char* motionNames[] = { "Static", "Dynamic", "Kinematic" };

	ImGui::BeginDisabled(!context.editable);
	const bool motionChanged = ImGui::Combo("Motion", &motion, motionNames, 3);
	const bool frictionChanged = ImGui::DragFloat("Friction", &friction, 0.01f);
	const bool restitutionChanged = ImGui::DragFloat("Restitution", &restitution, 0.01f);
	const bool massChanged = ImGui::DragFloat("Mass", &mass, 0.01f);

	bool shapeChanged = false;
	int shapeIndex = static_cast<int>(body.shape.type);
	float halfExtent[3] = { body.shape.halfExtent.x, body.shape.halfExtent.y, body.shape.halfExtent.z };
	float radius = body.shape.radius;
	float halfHeight = body.shape.halfHeight;
	const bool primitive = IsPrimitiveShape(body.shape.type);
	if (primitive)
	{
		const char* shapeNames[] = { "Box", "Sphere", "Capsule" };
		shapeChanged = ImGui::Combo("Shape", &shapeIndex, shapeNames, 3);
		if (body.shape.type == PhysicsShapeType::Box)
		{
			shapeChanged = ImGui::DragFloat3("Half extent", halfExtent, 0.01f, 0.001f, 100000.0f) || shapeChanged;
		}
		else if (body.shape.type == PhysicsShapeType::Sphere)
		{
			shapeChanged = ImGui::DragFloat("Radius", &radius, 0.01f, 0.001f, 100000.0f) || shapeChanged;
		}
		else
		{
			shapeChanged = ImGui::DragFloat("Radius", &radius, 0.01f, 0.001f, 100000.0f) || shapeChanged;
			shapeChanged = ImGui::DragFloat("Half height", &halfHeight, 0.01f, 0.001f, 100000.0f) || shapeChanged;
		}
	}
	ImGui::EndDisabled();

	if (!primitive)
	{
		const char* shapeLabel = body.shape.type == PhysicsShapeType::Mesh ? "Mesh" : "Convex hull";
		ImGui::Text("Shape %s", shapeLabel);
		if (!body.shape.mesh.empty())
		{
			ImGui::Text("Asset %s", body.shape.mesh.c_str());
		}
	}

	if (motionChanged && motion >= 0 && motion <= static_cast<int>(PhysicsMotion::Kinematic))
	{
		body.motion = static_cast<PhysicsMotion>(motion);
	}
	if (frictionChanged)
	{
		body.friction = friction < 0.0f ? 0.0f : friction;
	}
	if (restitutionChanged)
	{
		body.restitution = restitution < 0.0f ? 0.0f : restitution;
	}
	if (massChanged)
	{
		body.mass = mass < 0.0f ? 0.0f : mass;
	}
	if (shapeChanged && primitive)
	{
		const PhysicsShapeType nextType = static_cast<PhysicsShapeType>(shapeIndex);
		if (nextType != body.shape.type && IsPrimitiveShape(nextType))
		{
			ResetPrimitiveShape(body.shape, nextType);
		}
		else if (body.shape.type == PhysicsShapeType::Box)
		{
			body.shape.halfExtent = {
				std::max(halfExtent[0], 0.001f),
				std::max(halfExtent[1], 0.001f),
				std::max(halfExtent[2], 0.001f),
			};
		}
		else if (body.shape.type == PhysicsShapeType::Sphere)
		{
			body.shape.radius = std::max(radius, 0.001f);
		}
		else if (body.shape.type == PhysicsShapeType::Capsule)
		{
			body.shape.radius = std::max(radius, 0.001f);
			body.shape.halfHeight = std::max(halfHeight, 0.001f);
		}
	}
}

[[nodiscard]] const SceneEntity* FindDocumentEntity(const SceneDocument* document, uint32_t id)
{
	if (document == nullptr || id == 0)
	{
		return nullptr;
	}

	for (const SceneEntity& entity : document->entities)
	{
		if (entity.id == id)
		{
			return &entity;
		}
	}

	return nullptr;
}

void DrawAssetName(const SceneDocument* document, const DocumentEntityId* documentId)
{
	if (documentId == nullptr)
	{
		return;
	}

	const SceneEntity* entity = FindDocumentEntity(document, documentId->id);
	if (entity == nullptr)
	{
		return;
	}

	if (!entity->model.empty())
	{
		ImGui::Text("Model %s", entity->model.c_str());
	}
	else if (!entity->mesh.empty())
	{
		ImGui::Text("Mesh %s", entity->mesh.c_str());
	}
}

void DrawRenderable(Renderable& renderable, const DetailsDrawContext& context)
{
	if (!ImGui::CollapsingHeader("Renderable", ImGuiTreeNodeFlags_DefaultOpen))
	{
		return;
	}

	const DocumentEntityId* documentId = context.world != nullptr
		? context.world->Get<DocumentEntityId>(context.entity)
		: nullptr;
	DrawAssetName(context.document, documentId);

	bool visible = renderable.visible;
	bool opaque = (renderable.layerMask & WorldLayer::Opaque) != 0;
	bool shadow = (renderable.layerMask & WorldLayer::Shadow) != 0;
	bool transparent = (renderable.layerMask & WorldLayer::Transparent) != 0;
	int submeshIndex = static_cast<int>(renderable.submeshIndex);

	WorldMaterialParameterBlock* tintBlock = nullptr;
	LitMaterialConstants tintConstants{};
	if (!renderable.overrides.parameters.empty()
		&& renderable.overrides.parameters.front().data.size() == sizeof(LitMaterialConstants))
	{
		tintBlock = &renderable.overrides.parameters.front();
		std::memcpy(&tintConstants, tintBlock->data.data(), sizeof(tintConstants));
	}
	float tint[3] = { tintConstants.tint[0], tintConstants.tint[1], tintConstants.tint[2] };

	ImGui::BeginDisabled(!context.editable);
	const bool visibleChanged = ImGui::Checkbox("Visible", &visible);
	const bool opaqueChanged = ImGui::Checkbox("Opaque", &opaque);
	const bool shadowChanged = ImGui::Checkbox("Shadow", &shadow);
	const bool transparentChanged = ImGui::Checkbox("Transparent", &transparent);
	const bool submeshChanged = ImGui::DragInt("Submesh", &submeshIndex, 0.1f, 0, 1000000);
	const bool tintChanged = tintBlock != nullptr && ImGui::ColorEdit3("Tint", tint);
	ImGui::EndDisabled();

	if (visibleChanged)
	{
		renderable.visible = visible;
	}
	if (opaqueChanged || shadowChanged || transparentChanged)
	{
		uint8_t layerMask = 0;
		if (opaque)
		{
			layerMask |= WorldLayer::Opaque;
		}
		if (shadow)
		{
			layerMask |= WorldLayer::Shadow;
		}
		if (transparent)
		{
			layerMask |= WorldLayer::Transparent;
		}
		renderable.layerMask = layerMask;
	}
	if (submeshChanged)
	{
		renderable.submeshIndex = static_cast<uint32_t>(std::max(submeshIndex, 0));
	}
	if (tintChanged && tintBlock != nullptr)
	{
		tintConstants.tint[0] = tint[0];
		tintConstants.tint[1] = tint[1];
		tintConstants.tint[2] = tint[2];
		std::memcpy(tintBlock->data.data(), &tintConstants, sizeof(tintConstants));
	}
}

struct DetailsDrawerEntry
{
	std::type_index type;
	std::unique_ptr<DetailsDrawer> drawer;
};

std::vector<DetailsDrawerEntry>& DetailsDrawerEntries()
{
	static std::vector<DetailsDrawerEntry> entries;
	return entries;
}

void DrawRegisteredDetails(const DetailsDrawContext& context)
{
	if (context.world == nullptr)
	{
		return;
	}

	for (const DetailsDrawerEntry& entry : DetailsDrawerEntries())
	{
		if (entry.drawer != nullptr && entry.drawer->Has(*context.world, context.entity))
		{
			entry.drawer->Draw(context);
		}
	}
}
} // namespace

bool AddDetailsDrawer(std::type_index type, std::unique_ptr<DetailsDrawer> drawer)
{
	if (drawer == nullptr)
	{
		return false;
	}

	std::vector<DetailsDrawerEntry>& entries = DetailsDrawerEntries();
	for (const DetailsDrawerEntry& entry : entries)
	{
		if (entry.type == type)
		{
			return false;
		}
	}

	entries.push_back(DetailsDrawerEntry{ type, std::move(drawer) });
	return true;
}

void RegisterDefaultDetailsDrawers()
{
	(void)RegisterDetailsDrawer<LightComponent>(&DrawLight);
	(void)RegisterDetailsDrawer<CameraComponent>(&DrawCamera);
	(void)RegisterDetailsDrawer<RigidBody>(&DrawRigidBody);
	(void)RegisterDetailsDrawer<Renderable>(&DrawRenderable);
}

void DrawDetails(const EditorPanelContext& panel)
{
	RegisterDefaultDetailsDrawers();
	World* world = panel.world;
	WorldSelectionServices* selection = panel.selection;
	const SceneDocument* document = panel.document;
	const bool editable = panel.editable;

	ImGui::Begin("Details");

	const bool hasSelection = world != nullptr && selection != nullptr && world->IsAlive(selection->primary);
	if (!hasSelection)
	{
		EulerDisplayState() = {};
		ImGui::TextUnformatted("Nothing selected");
		ImGui::End();
		return;
	}

	const EntityId id = selection->primary;
	TransformComponent* transform = world->GetTransform(id);
	if (transform == nullptr)
	{
		EulerDisplayState() = {};
		ImGui::TextUnformatted("Nothing selected");
		ImGui::End();
		return;
	}

	const std::string_view name = world->GetName(id);
	if (name.empty())
	{
		ImGui::Text("Entity %u:%u", id.Index, id.Generation);
	}
	else
	{
		ImGui::Text("%.*s", static_cast<int>(name.size()), name.data());
	}

	DrawTransform(*transform, id, editable);
	const DetailsDrawContext context{ world, id, document, editable };
	DrawRegisteredDetails(context);

	ImGui::End();
}
