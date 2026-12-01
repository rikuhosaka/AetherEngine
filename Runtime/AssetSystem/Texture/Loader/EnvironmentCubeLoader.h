#pragma once

#include "Runtime/AssetData/TextureData.h"
#include "Runtime/Core/Log/Result.h"

#include <filesystem>

struct EnvironmentCubeLoadOptions
{
	// 0 selects equirectangular width / 4.
	uint32_t faceSize = 0;
};

// Projects a latitude-longitude HDR onto a cube.
// The source row 0 is +Y. The source center looks down +Z.
// Face texels use the Direct3D cube-map direction so TextureCube sampling matches.
[[nodiscard]] Result<EnvironmentCubeImage> LoadEnvironmentCubeFromEquirectangular(
	const std::filesystem::path& absolutePath,
	const EnvironmentCubeLoadOptions& options = {});
