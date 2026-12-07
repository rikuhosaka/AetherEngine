#pragma once

#include "Runtime/Renderer/Scene/ExtractedView.h"
#include "Runtime/Renderer/Scene/RenderLightingTypes.h"

#include <cstddef>
#include <cstdint>

struct GpuLight
{
	float positionAndType[4]{};   // xyz: world position, w: RenderLightType
	float directionAndRange[4]{}; // xyz: normalized direction, w: range
	float colorAndIntensity[4]{}; // rgb: color, a: intensity
	float spotAndShadow[4]{};     // x: cosInner, y: cosOuter, z: shadowIndex (>=0 for shadow map, <0 for none), w: pad
};

static_assert(sizeof(GpuLight) == 64);

struct alignas(256) FrameConstants
{
	float viewMatrix[16]{};
	float projectionMatrix[16]{};
	float viewProjectionMatrix[16]{};
	float cameraPosition[4]{};
	float ambientColor[4]{};
	float lightViewProjection[16]{};
	float shadowParams[4]{};
	uint32_t lightCount = 0;
	uint32_t lightPadding[3]{};
	GpuLight lights[kMaxRenderLights]{};
	float framePadding[48]{};
};

static_assert(offsetof(FrameConstants, lightCount) == 304);
static_assert(offsetof(FrameConstants, lights) == 320);
static_assert(sizeof(FrameConstants) == 1536);

struct alignas(256) ObjectConstants
{
	float worldMatrix[16]{};
	float worldInverseTranspose[16]{};
	float padding[32]{};
};

static_assert(sizeof(ObjectConstants) == 256);
