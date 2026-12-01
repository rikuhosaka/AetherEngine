#pragma once

#include "Runtime/AssetData/TextureData.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"

// Spans in the returned desc reference memory owned by image. image must outlive the upload.
[[nodiscard]] TextureUploadDesc BuildTextureUploadDesc(
	const TextureImageData& image,
	const char* debugName = nullptr);

// Six faces, one mip, RGBA16F. Spans reference image and must outlive the upload.
[[nodiscard]] TextureUploadDesc BuildEnvironmentCubeUploadDesc(
	const EnvironmentCubeImage& image,
	const char* debugName = nullptr);
