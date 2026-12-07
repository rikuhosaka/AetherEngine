#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Core/Renderer.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Scene/RenderLightingTypes.h"
#include "Runtime/Renderer/Scene/RenderSceneTypes.h"
#include "Runtime/Renderer/Scene/RenderViewTypes.h"

#include <cstddef>
#include <filesystem>
#include <string>

struct RendererResourceSmokeMaterialConstants
{
	float tint[4]{ 0.26f, 0.52f, 0.96f, 1.0f };
	float shininess = 32.0f;
	float pad[3]{};
	uint32_t albedoIndex = 0;
	uint32_t normalIndex = 0;
	uint32_t roughnessIndex = 0;
	uint32_t metallicIndex = 0;
};

static_assert(sizeof(RendererResourceSmokeMaterialConstants) == 48);
static_assert(offsetof(RendererResourceSmokeMaterialConstants, shininess) == 16);
static_assert(offsetof(RendererResourceSmokeMaterialConstants, albedoIndex) == 32);

struct RendererResourceSmokeResult
{
	bool success = false;
	ExtractedView view{};
	ExtractedLighting lighting{};
	FrameConstants frameConstants{};
	ExtractedObjectSnapshot extractedObject{};
	RendererResourceSmokeMaterialConstants materialConstants{};
	std::string error{};
};

[[nodiscard]] Result<void> RunRendererResourceSmokeLayoutTests();

[[nodiscard]] RendererResourceSmokeResult BuildRendererResourceSmokeScene(
	Renderer& renderer,
	FrameContext& frameContext,
	RHICommandList* commandList,
	const std::filesystem::path& shaderRoot);
