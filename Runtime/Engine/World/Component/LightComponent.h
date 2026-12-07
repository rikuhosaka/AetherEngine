#pragma once

#include "Runtime/Engine/World/Component/Component.h"

#include <cstdint>

enum class LightType : uint8_t
{
	Directional = 0,
	Point = 1,
	Spot = 2,
};

// Light component. Position and forward direction come from the entity world matrix.
// Ambient stays on the world.
struct LightComponent : Component
{
	LightType type = LightType::Directional;
	float color[3]{ 1.0f, 0.97f, 0.92f };
	float intensity = 1.2f;
	float range = 10.0f;
	float innerConeAngleDegrees = 15.0f;
	float outerConeAngleDegrees = 30.0f;
	bool castShadow = true;
	bool enabled = true;
};
