#include "Runtime/Engine/SceneDocument/Serializer/LightComponentSerializer.h"

#include "Runtime/Core/Json/JsonFields.h"

#include <string>

namespace
{
using Json = nlohmann::json;

[[nodiscard]] bool ReadLightType(const Json& value, LightType& out)
{
	if (!value.is_string())
	{
		return false;
	}

	const std::string type = value.get<std::string>();
	if (type == "directional")
	{
		out = LightType::Directional;
		return true;
	}
	if (type == "point")
	{
		out = LightType::Point;
		return true;
	}
	if (type == "spot")
	{
		out = LightType::Spot;
		return true;
	}

	return false;
}
} // namespace

const char* LightComponentSerializer::TypeName(LightType type)
{
	switch (type)
	{
	case LightType::Directional:
		return "directional";
	case LightType::Point:
		return "point";
	case LightType::Spot:
		return "spot";
	default:
		return nullptr;
	}
}

Result<SceneLight> LightComponentSerializer::Read(const nlohmann::json& value)
{
	if (!value.is_object())
	{
		return FailRuntime<SceneLight>(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document light is invalid");
	}

	const Json* color = JsonFields::FindField(value, "color");
	const Json* intensity = JsonFields::FindField(value, "intensity");
	SceneLight component{};
	if (color == nullptr || intensity == nullptr || !JsonFields::ReadFloats(*color, component.color, 3)
		|| !JsonFields::ReadFloat(*intensity, component.intensity) || component.intensity < 0.0f)
	{
		return FailRuntime<SceneLight>(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document light is invalid");
	}

	if (const Json* type = JsonFields::FindField(value, "type"))
	{
		if (!ReadLightType(*type, component.type))
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light type is invalid");
		}
	}

	component.castShadow = component.type == LightType::Directional;
	if (const Json* castShadow = JsonFields::FindField(value, "castShadow"))
	{
		if (!castShadow->is_boolean())
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light castShadow is invalid");
		}
		component.castShadow = castShadow->get<bool>();
	}

	if (const Json* enabled = JsonFields::FindField(value, "enabled"))
	{
		if (!enabled->is_boolean())
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light enabled is invalid");
		}
		component.enabled = enabled->get<bool>();
	}

	if (const Json* range = JsonFields::FindField(value, "range"))
	{
		if (!JsonFields::ReadFloat(*range, component.range) || component.range <= 0.0f)
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light range is invalid");
		}
	}

	if (const Json* inner = JsonFields::FindField(value, "innerConeAngle"))
	{
		if (!JsonFields::ReadFloat(*inner, component.innerConeAngleDegrees)
			|| component.innerConeAngleDegrees < 0.0f || component.innerConeAngleDegrees >= 90.0f)
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light innerConeAngle is invalid");
		}
	}

	if (const Json* outer = JsonFields::FindField(value, "outerConeAngle"))
	{
		if (!JsonFields::ReadFloat(*outer, component.outerConeAngleDegrees)
			|| component.outerConeAngleDegrees < 0.0f || component.outerConeAngleDegrees >= 90.0f)
		{
			return FailRuntime<SceneLight>(
				LogCategory::ECS,
				ErrorCode::InvalidArgument,
				"Scene document light outerConeAngle is invalid");
		}
	}

	if (component.type == LightType::Spot && component.outerConeAngleDegrees < component.innerConeAngleDegrees)
	{
		return FailRuntime<SceneLight>(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document light outerConeAngle must be >= innerConeAngle");
	}

	return MakeOk(component);
}

nlohmann::json LightComponentSerializer::Write(const SceneLight& light)
{
	Json object = Json::object({
		{ "type", TypeName(light.type) },
		{ "color", Json::array({ light.color[0], light.color[1], light.color[2] }) },
		{ "intensity", light.intensity },
		{ "castShadow", light.castShadow },
		{ "enabled", light.enabled },
	});

	if (light.type == LightType::Point || light.type == LightType::Spot)
	{
		object["range"] = light.range;
	}

	if (light.type == LightType::Spot)
	{
		object["innerConeAngle"] = light.innerConeAngleDegrees;
		object["outerConeAngle"] = light.outerConeAngleDegrees;
	}

	return object;
}
