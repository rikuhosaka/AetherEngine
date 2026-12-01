#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <vector>

enum class TextureColorSpace : uint8_t
{
	Linear,
	Srgb,
	Auto,
};

enum class TextureImageFormat : uint8_t
{
	R8G8B8A8_UNORM,
	R8G8B8A8_UNORM_SRGB,
	R16G16B16A16_FLOAT,
};

// D3D cube-face order: +X, -X, +Y, -Y, +Z, -Z.
inline constexpr uint32_t kEnvironmentCubeFaceCount = 6;

enum class EnvironmentCubeFace : uint32_t
{
	PositiveX = 0,
	NegativeX = 1,
	PositiveY = 2,
	NegativeY = 3,
	PositiveZ = 4,
	NegativeZ = 5,
};

struct TextureImageMip
{
	std::vector<std::byte> pixels{};
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitch = 0;
};

struct TextureImageData
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t mipCount = 0;
	TextureImageFormat format = TextureImageFormat::R8G8B8A8_UNORM;
	std::vector<TextureImageMip> mips{};
	std::filesystem::path sourcePath{};
};

// Equirectangular HDR projected onto a cube. faces are RGBA16F, one mip, D3D face order.
struct EnvironmentCubeImage
{
	uint32_t faceSize = 0;
	TextureImageFormat format = TextureImageFormat::R16G16B16A16_FLOAT;
	std::array<TextureImageMip, kEnvironmentCubeFaceCount> faces{};
	std::filesystem::path sourcePath{};
};
