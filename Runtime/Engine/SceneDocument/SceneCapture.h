#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"

class World;

// Copies live names, local transforms, hierarchy, visibility, layers, submeshes, rigid bodies, cameras, and lights.
// Mesh and model keys stay authored. Tint is copied when the renderable's first parameter block is
// LitMaterialConstants. Otherwise tint stays authored.
[[nodiscard]] Result<SceneDocument> CaptureScene(const World& world, const SceneDocument& authored);
