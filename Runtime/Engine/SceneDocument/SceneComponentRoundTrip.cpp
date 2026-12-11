#include "Runtime/Engine/SceneDocument/SceneComponentRoundTrip.h"

#include "Runtime/Core/Json/JsonFields.h"
#include "Runtime/Engine/SceneDocument/SceneComponentMap.h"
#include "Runtime/Engine/SceneDocument/Serializer/CameraComponentSerializer.h"
#include "Runtime/Engine/SceneDocument/Serializer/LightComponentSerializer.h"
#include "Runtime/Engine/SceneDocument/Serializer/RigidBodySerializer.h"
#include "Runtime/Engine/World/Component/CameraComponent.h"
#include "Runtime/Engine/World/Component/LightComponent.h"
#include "Runtime/Engine/World/Component/RigidBody.h"

#include <utility>
#include <vector>

namespace
{
using Json = nlohmann::json;

struct RegisteredRoundTrip
{
	std::string_view key{};
	SceneComponentRoundTrip roundTrip{};
};

std::vector<RegisteredRoundTrip>& RoundTrips()
{
	static std::vector<RegisteredRoundTrip> roundTrips;
	return roundTrips;
}

[[nodiscard]] bool HasKey(std::string_view key)
{
	for (const RegisteredRoundTrip& registered : RoundTrips())
	{
		if (registered.key == key)
		{
			return true;
		}
	}

	return false;
}

[[nodiscard]] Result<void> ReadRigidBody(SceneEntity& entity, const Json& value)
{
	Result<SceneRigidBody> body = RigidBodySerializer::Read(value);
	if (!body)
	{
		return MakeFail(body.error.code, body.error.message);
	}

	entity.body = std::move(body.value);
	return MakeOk();
}

void WriteRigidBody(Json& item, const SceneEntity& entity)
{
	if (entity.body.has_value())
	{
		item[RigidBodySerializer::kKey] = RigidBodySerializer::Write(*entity.body);
	}
}

[[nodiscard]] bool InstantiateRigidBody(World& world, EntityId entity, const SceneEntity& sceneEntity)
{
	return !sceneEntity.body.has_value()
		|| world.Add<RigidBody>(entity, ToRigidBody(*sceneEntity.body));
}

void CaptureRigidBody(SceneEntity& entity, const World& world, EntityId entityId)
{
	if (const RigidBody* body = world.Get<RigidBody>(entityId))
	{
		entity.body = ToSceneRigidBody(*body);
	}
	else
	{
		entity.body.reset();
	}
}

[[nodiscard]] Result<void> ReadCamera(SceneEntity& entity, const Json& value)
{
	Result<SceneCamera> camera = CameraComponentSerializer::Read(value);
	if (!camera)
	{
		return MakeFail(camera.error.code, camera.error.message);
	}

	entity.camera = std::move(camera.value);
	return MakeOk();
}

void WriteCamera(Json& item, const SceneEntity& entity)
{
	if (entity.camera.has_value())
	{
		item[CameraComponentSerializer::kKey] = CameraComponentSerializer::Write(*entity.camera);
	}
}

[[nodiscard]] bool InstantiateCamera(World& world, EntityId entity, const SceneEntity& sceneEntity)
{
	return !sceneEntity.camera.has_value()
		|| world.Add<CameraComponent>(entity, ToCameraComponent(*sceneEntity.camera));
}

void CaptureCamera(SceneEntity& entity, const World& world, EntityId entityId)
{
	if (const CameraComponent* camera = world.Get<CameraComponent>(entityId))
	{
		entity.camera = ToSceneCamera(*camera);
	}
	else
	{
		entity.camera.reset();
	}
}

[[nodiscard]] Result<void> ReadLight(SceneEntity& entity, const Json& value)
{
	Result<SceneLight> light = LightComponentSerializer::Read(value);
	if (!light)
	{
		return MakeFail(light.error.code, light.error.message);
	}

	entity.light = std::move(light.value);
	return MakeOk();
}

void WriteLight(Json& item, const SceneEntity& entity)
{
	if (entity.light.has_value())
	{
		item[LightComponentSerializer::kKey] = LightComponentSerializer::Write(*entity.light);
	}
}

[[nodiscard]] bool InstantiateLight(World& world, EntityId entity, const SceneEntity& sceneEntity)
{
	return !sceneEntity.light.has_value()
		|| world.Add<LightComponent>(entity, ToLightComponent(*sceneEntity.light));
}

void CaptureLight(SceneEntity& entity, const World& world, EntityId entityId)
{
	if (const LightComponent* light = world.Get<LightComponent>(entityId))
	{
		entity.light = ToSceneLight(*light);
	}
	else
	{
		entity.light.reset();
	}
}
} // namespace

bool RegisterSceneComponentRoundTrip(const SceneComponentRoundTrip& roundTrip)
{
	if (roundTrip.key.empty() || roundTrip.read == nullptr || roundTrip.write == nullptr
		|| roundTrip.instantiate == nullptr || roundTrip.capture == nullptr || HasKey(roundTrip.key))
	{
		return false;
	}

	RoundTrips().push_back(RegisteredRoundTrip{ roundTrip.key, roundTrip });
	return true;
}

void RegisterDefaultSceneComponentRoundTrips()
{
	(void)RegisterSceneComponentRoundTrip(SceneComponentRoundTrip{
		RigidBodySerializer::kKey,
		&ReadRigidBody,
		&WriteRigidBody,
		&InstantiateRigidBody,
		&CaptureRigidBody,
	});
	(void)RegisterSceneComponentRoundTrip(SceneComponentRoundTrip{
		CameraComponentSerializer::kKey,
		&ReadCamera,
		&WriteCamera,
		&InstantiateCamera,
		&CaptureCamera,
	});
	(void)RegisterSceneComponentRoundTrip(SceneComponentRoundTrip{
		LightComponentSerializer::kKey,
		&ReadLight,
		&WriteLight,
		&InstantiateLight,
		&CaptureLight,
	});
}

Result<void> ReadSceneComponents(SceneEntity& entity, const nlohmann::json& object)
{
	RegisterDefaultSceneComponentRoundTrips();
	for (const RegisteredRoundTrip& registered : RoundTrips())
	{
		const Json* field = object.is_object() ? JsonFields::FindField(object, registered.key) : nullptr;
		if (field == nullptr)
		{
			continue;
		}

		const Result<void> read = registered.roundTrip.read(entity, *field);
		if (!read)
		{
			return MakeFail(read.error.code, read.error.message);
		}
	}

	return MakeOk();
}

void WriteSceneComponents(nlohmann::json& item, const SceneEntity& entity)
{
	RegisterDefaultSceneComponentRoundTrips();
	for (const RegisteredRoundTrip& registered : RoundTrips())
	{
		registered.roundTrip.write(item, entity);
	}
}

bool InstantiateSceneComponents(World& world, EntityId entity, const SceneEntity& sceneEntity)
{
	RegisterDefaultSceneComponentRoundTrips();
	bool added = true;
	for (const RegisteredRoundTrip& registered : RoundTrips())
	{
		added = registered.roundTrip.instantiate(world, entity, sceneEntity) && added;
	}

	return added;
}

void CaptureSceneComponents(SceneEntity& entity, const World& world, EntityId entityId)
{
	RegisterDefaultSceneComponentRoundTrips();
	for (const RegisteredRoundTrip& registered : RoundTrips())
	{
		registered.roundTrip.capture(entity, world, entityId);
	}
}
