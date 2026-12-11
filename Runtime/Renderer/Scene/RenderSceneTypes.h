#pragma once

#include "Runtime/Renderer/Material/MaterialTypes.h"
#include "Runtime/Renderer/Mesh/MeshTypes.h"
#include "Runtime/Renderer/RenderItem/RenderItem.h"
#include "Runtime/Renderer/Scene/RenderLightingTypes.h"
#include "Runtime/Renderer/Scene/RenderObjectId.h"
#include "Runtime/Renderer/Scene/RenderViewTypes.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"

#include <cstdint>
#include <vector>

namespace RenderLayer
{
constexpr uint8_t Opaque = 1u << 0;
constexpr uint8_t Shadow = 1u << 1;
constexpr uint8_t Transparent = 1u << 2;
} // namespace RenderLayer

struct StoredMaterialParameterBlock
{
	std::vector<std::byte> data{};
	uint32_t bindingSlot = 0;
};

struct StoredMaterialParameterOverrides
{
	TextureHandle baseColor{};
	TextureHandle normal{};
	TextureHandle specular{};
	TextureHandle roughness{};
	TextureHandle metallic{};
	std::vector<StoredMaterialParameterBlock> parameters{};
};

struct ExtractedObjectSnapshot
{
	RenderObjectId objectId{};
	MeshHandle mesh{};
	MaterialHandle material{};
	StoredMaterialParameterOverrides overrides{};
	uint32_t submeshIndex = 0;
	float worldMatrix[16]{};
	uint8_t layerMask = RenderLayer::Opaque;
	bool visible = true;
};

// 1フレーム分の描画入力。パラメータのバイト列はこのフレームが所有する。
struct RenderFrame
{
	ExtractedView view{};
	ExtractedLighting lighting{};
	std::vector<ExtractedObjectSnapshot> objects{};
};

struct RenderFrameSnapshot
{
	uint32_t frameIndex = 0;
	ExtractedView view{};
	ExtractedLighting lighting{};
	FrameConstants frameConstants{};
	bool hasView = false;
	bool hasLighting = false;
	bool hasShadowLight = false;
	std::vector<RenderItem> opaqueItems{};
	std::vector<RenderItem> shadowItems{};
	std::vector<RenderItem> transparentItems{};
	std::vector<ObjectConstants> objectConstants{};
	// Highest copy fence among meshes and textures this frame's draw lists will read.
	uint64_t copyFenceValue = 0;
};
