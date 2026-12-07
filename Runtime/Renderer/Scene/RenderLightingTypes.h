#pragma once

#include <cstdint>
#include <vector>

inline constexpr uint32_t kMaxRenderLights = 16;

enum class RenderLightType : uint32_t
{
	Directional = 0,
	Point = 1,
	Spot = 2,
};

struct ExtractedLight
{
	RenderLightType type = RenderLightType::Directional;
	float position[3]{ 0.0f, 0.0f, 0.0f };
	float direction[3]{ 0.3f, -1.0f, 0.2f };
	float color[3]{ 1.0f, 0.97f, 0.92f };
	float intensity = 1.2f;
	float range = 10.0f;
	float innerConeAngleDegrees = 15.0f;
	float outerConeAngleDegrees = 30.0f;
	bool castShadow = false;
};

struct ExtractedLighting
{
	float ambientColor[3]{ 0.15f, 0.15f, 0.18f };
	float ambientIntensity = 1.0f;
	std::vector<ExtractedLight> lights{};
};
