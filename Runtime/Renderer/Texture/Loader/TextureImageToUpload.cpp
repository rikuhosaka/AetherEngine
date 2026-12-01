#include "Runtime/Renderer/Texture/Loader/TextureImageToUpload.h"

namespace
{
[[nodiscard]] ERHIFormat ToRhiFormat(TextureImageFormat format)
{
	switch (format)
	{
	case TextureImageFormat::R8G8B8A8_UNORM_SRGB:
		return ERHIFormat::R8G8B8A8_UNORM_SRGB;
	case TextureImageFormat::R8G8B8A8_UNORM:
		return ERHIFormat::R8G8B8A8_UNORM;
	case TextureImageFormat::R16G16B16A16_FLOAT:
		return ERHIFormat::R16G16B16A16_FLOAT;
	}

	return ERHIFormat::Unknown;
}
} // namespace

TextureUploadDesc BuildTextureUploadDesc(
	const TextureImageData& image,
	const char* debugName)
{
	TextureUploadDesc uploadDesc{};
	uploadDesc.width = image.width;
	uploadDesc.height = image.height;
	uploadDesc.mipLevels = image.mipCount;
	uploadDesc.format = ToRhiFormat(image.format);
	uploadDesc.DebugName = debugName;

	uploadDesc.mips.reserve(image.mips.size());
	for (const TextureImageMip& sourceMip : image.mips)
	{
		TextureMipData mip{};
		mip.width = sourceMip.width;
		mip.height = sourceMip.height;
		mip.rowPitch = sourceMip.rowPitch;
		mip.pixels = sourceMip.pixels;
		uploadDesc.mips.push_back(mip);
	}

	return uploadDesc;
}

TextureUploadDesc BuildEnvironmentCubeUploadDesc(
	const EnvironmentCubeImage& image,
	const char* debugName)
{
	TextureUploadDesc uploadDesc{};
	uploadDesc.width = image.faceSize;
	uploadDesc.height = image.faceSize;
	uploadDesc.mipLevels = 1;
	uploadDesc.arraySize = kEnvironmentCubeFaceCount;
	uploadDesc.cubeMap = true;
	uploadDesc.format = ToRhiFormat(image.format);
	uploadDesc.DebugName = debugName;
	uploadDesc.mips.reserve(kEnvironmentCubeFaceCount);
	for (const TextureImageMip& face : image.faces)
	{
		TextureMipData mip{};
		mip.width = face.width;
		mip.height = face.height;
		mip.rowPitch = face.rowPitch;
		mip.pixels = face.pixels;
		uploadDesc.mips.push_back(mip);
	}

	return uploadDesc;
}
