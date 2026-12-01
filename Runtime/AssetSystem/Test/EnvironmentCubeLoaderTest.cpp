#include "Runtime/AssetSystem/Test/EnvironmentCubeLoaderTest.h"

#include "Runtime/AssetSystem/Texture/Loader/EnvironmentCubeLoader.h"
#include "Runtime/Core/Log/LogMacros.h"

#include <DirectXPackedVector.h>
#include <DirectXTex.h>

#include <cmath>
#include <filesystem>

namespace
{
struct Rgb
{
	float r = 0.0f;
	float g = 0.0f;
	float b = 0.0f;
};

[[nodiscard]] bool Near(float left, float right)
{
	return std::fabs(left - right) <= 0.02f;
}

[[nodiscard]] Rgb ReadHalfPixel(const TextureImageMip& face, uint32_t x, uint32_t y)
{
	const size_t offset = static_cast<size_t>(y) * face.rowPitch + static_cast<size_t>(x) * 8;
	const auto* packed = reinterpret_cast<const uint16_t*>(face.pixels.data() + offset);
	Rgb color{};
	color.r = DirectX::PackedVector::XMConvertHalfToFloat(packed[0]);
	color.g = DirectX::PackedVector::XMConvertHalfToFloat(packed[1]);
	color.b = DirectX::PackedVector::XMConvertHalfToFloat(packed[2]);
	return color;
}

void WritePixel(float* pixels, uint32_t width, uint32_t x, uint32_t y, Rgb color)
{
	float* pixel = pixels + (static_cast<size_t>(y) * width + x) * 4;
	pixel[0] = color.r;
	pixel[1] = color.g;
	pixel[2] = color.b;
	pixel[3] = 1.0f;
}

[[nodiscard]] Result<void> WriteSyntheticHdr(const std::filesystem::path& path)
{
	DirectX::ScratchImage image{};
	const HRESULT created = image.Initialize2D(DXGI_FORMAT_R32G32B32A32_FLOAT, 8, 4, 1, 1);
	if (FAILED(created))
	{
		return FailRuntime(
			LogCategory::Asset,
			ErrorCode::ResourceCreationFailed,
			"Failed to allocate synthetic HDR");
	}

	auto* pixels = reinterpret_cast<float*>(image.GetPixels());
	for (uint32_t y = 0; y < 4; ++y)
	{
		for (uint32_t x = 0; x < 8; ++x)
		{
			WritePixel(pixels, 8, x, y, { 0.0f, 0.0f, 0.0f });
		}
	}

	for (uint32_t x = 0; x < 8; ++x)
	{
		WritePixel(pixels, 8, x, 0, { 0.0f, 0.0f, 1.0f });
		WritePixel(pixels, 8, x, 3, { 0.0f, 1.0f, 0.0f });
	}

	for (uint32_t y = 1; y <= 2; ++y)
	{
		WritePixel(pixels, 8, 3, y, { 1.0f, 0.0f, 0.0f });
		WritePixel(pixels, 8, 4, y, { 1.0f, 0.0f, 0.0f });
		WritePixel(pixels, 8, 5, y, { 1.0f, 1.0f, 0.0f });
		WritePixel(pixels, 8, 6, y, { 1.0f, 1.0f, 0.0f });
	}

	const HRESULT saved = DirectX::SaveToHDRFile(*image.GetImage(0, 0, 0), path.wstring().c_str());
	if (FAILED(saved))
	{
		return FailRuntime(
			LogCategory::Asset,
			ErrorCode::ResourceCreationFailed,
			"Failed to write synthetic HDR");
	}

	return MakeOk();
}

[[nodiscard]] Result<void> ExpectColor(const EnvironmentCubeImage& cube, EnvironmentCubeFace face, Rgb expected)
{
	const TextureImageMip& faceImage = cube.faces[static_cast<uint32_t>(face)];
	const uint32_t center = faceImage.width / 2;
	const Rgb actual = ReadHalfPixel(faceImage, center, center);
	if (!Near(actual.r, expected.r) || !Near(actual.g, expected.g) || !Near(actual.b, expected.b))
	{
		return FailRuntime(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Environment cube face color does not match the equirectangular source");
	}

	return MakeOk();
}
} // namespace

Result<void> RunEnvironmentCubeLoaderTests(const std::filesystem::path& assetsRoot)
{
	const std::filesystem::path syntheticPath =
		std::filesystem::temp_directory_path() / "aether_environment_cube.hdr";
	if (auto written = WriteSyntheticHdr(syntheticPath); !written)
	{
		return written;
	}

	EnvironmentCubeLoadOptions options{};
	options.faceSize = 1;
	const Result<EnvironmentCubeImage> cube = LoadEnvironmentCubeFromEquirectangular(syntheticPath, options);
	std::error_code removeError{};
	std::filesystem::remove(syntheticPath, removeError);
	if (!cube)
	{
		return MakeFail(cube.error.code, cube.error.message);
	}

	if (cube.value.faceSize != 1 || cube.value.format != TextureImageFormat::R16G16B16A16_FLOAT
		|| cube.value.faces.size() != kEnvironmentCubeFaceCount)
	{
		return FailRuntime(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Environment cube should be one RGBA16F texel per face");
	}

	if (auto positiveY = ExpectColor(cube.value, EnvironmentCubeFace::PositiveY, { 0.0f, 0.0f, 1.0f }); !positiveY)
	{
		return positiveY;
	}
	if (auto negativeY = ExpectColor(cube.value, EnvironmentCubeFace::NegativeY, { 0.0f, 1.0f, 0.0f }); !negativeY)
	{
		return negativeY;
	}
	if (auto positiveZ = ExpectColor(cube.value, EnvironmentCubeFace::PositiveZ, { 1.0f, 0.0f, 0.0f }); !positiveZ)
	{
		return positiveZ;
	}
	if (auto positiveX = ExpectColor(cube.value, EnvironmentCubeFace::PositiveX, { 1.0f, 1.0f, 0.0f }); !positiveX)
	{
		return positiveX;
	}

	const Result<EnvironmentCubeImage> missing = LoadEnvironmentCubeFromEquirectangular(
		std::filesystem::temp_directory_path() / "aether_missing_environment.hdr");
	if (missing)
	{
		return FailRuntime(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Missing environment map should fail");
	}

	const std::filesystem::path orchardPath = assetsRoot / "Textures/citrus_orchard_road_puresky_4k.hdr";
	std::error_code orchardError{};
	if (std::filesystem::exists(orchardPath, orchardError) && !orchardError)
	{
		EnvironmentCubeLoadOptions orchardOptions{};
		orchardOptions.faceSize = 4;
		const Result<EnvironmentCubeImage> orchard = LoadEnvironmentCubeFromEquirectangular(
			orchardPath,
			orchardOptions);
		if (!orchard || orchard.value.faceSize != 4)
		{
			return FailRuntime(
				LogCategory::Asset,
				ErrorCode::InvalidArgument,
				"Failed to project citrus_orchard_road_puresky_4k.hdr");
		}
	}

	LOG_INFO(LogCategory::Asset, "EnvironmentCubeLoaderTests passed");
	return MakeOk();
}
