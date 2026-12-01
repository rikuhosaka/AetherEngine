#include "Runtime/AssetSystem/Texture/Loader/EnvironmentCubeLoader.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"

#include <DirectXPackedVector.h>
#include <DirectXTex.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <system_error>

namespace
{
constexpr float kPi = 3.14159265358979323846f;
constexpr uint32_t kMaxFaceSize = 2048;
constexpr uint32_t kHalfPixelBytes = 8;

struct EquirectangularImage
{
	const float* pixels = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitch = 0;
};

struct Float3
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
};

[[nodiscard]] int WrapCoord(int coord, int size)
{
	const int wrapped = coord % size;
	return wrapped < 0 ? wrapped + size : wrapped;
}

[[nodiscard]] Float3 CubeDirection(EnvironmentCubeFace face, float px, float py)
{
	switch (face)
	{
	case EnvironmentCubeFace::PositiveX:
		return { 1.0f, -py, -px };
	case EnvironmentCubeFace::NegativeX:
		return { -1.0f, -py, px };
	case EnvironmentCubeFace::PositiveY:
		return { px, 1.0f, py };
	case EnvironmentCubeFace::NegativeY:
		return { px, -1.0f, -py };
	case EnvironmentCubeFace::PositiveZ:
		return { px, -py, 1.0f };
	case EnvironmentCubeFace::NegativeZ:
		return { -px, -py, -1.0f };
	}

	return { 0.0f, 0.0f, 1.0f };
}

[[nodiscard]] Float3 Normalize(Float3 direction)
{
	const float length = std::sqrt(
		direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
	if (length <= 0.0f)
	{
		return { 0.0f, 0.0f, 1.0f };
	}

	const float invLength = 1.0f / length;
	direction.x *= invLength;
	direction.y *= invLength;
	direction.z *= invLength;
	return direction;
}

[[nodiscard]] Float3 SampleEquirectangular(const EquirectangularImage& image, Float3 direction)
{
	float u = std::atan2(direction.x, direction.z) / (2.0f * kPi) + 0.5f;
	float v = std::acos(std::clamp(direction.y, -1.0f, 1.0f)) / kPi;
	u -= std::floor(u);
	v = std::clamp(v, 0.0f, 1.0f);

	const float su = u * static_cast<float>(image.width) - 0.5f;
	const float sv = v * static_cast<float>(image.height) - 0.5f;
	const int x0 = static_cast<int>(std::floor(su));
	const int y0 = static_cast<int>(std::floor(sv));
	const float fx = su - static_cast<float>(x0);
	const float fy = sv - static_cast<float>(y0);

	const int x1 = x0 + 1;
	int yTop = y0;
	int yBottom = y0 + 1;
	float sampleFy = fy;
	if (y0 < 0)
	{
		yTop = 0;
		yBottom = 0;
		sampleFy = 0.0f;
	}
	else if (yBottom >= static_cast<int>(image.height))
	{
		yTop = static_cast<int>(image.height) - 1;
		yBottom = yTop;
		sampleFy = 0.0f;
	}

	const int wrappedX0 = WrapCoord(x0, static_cast<int>(image.width));
	const int wrappedX1 = WrapCoord(x1, static_cast<int>(image.width));

	auto load = [&](int x, int y) -> Float3 {
		const size_t offset = static_cast<size_t>(y) * image.rowPitch
			+ static_cast<size_t>(x) * sizeof(float) * 4;
		const float* pixel = reinterpret_cast<const float*>(
			reinterpret_cast<const std::byte*>(image.pixels) + offset);
		return { pixel[0], pixel[1], pixel[2] };
	};

	const Float3 c00 = load(wrappedX0, yTop);
	const Float3 c10 = load(wrappedX1, yTop);
	const Float3 c01 = load(wrappedX0, yBottom);
	const Float3 c11 = load(wrappedX1, yBottom);

	auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
	Float3 sample{};
	sample.x = lerp(lerp(c00.x, c10.x, fx), lerp(c01.x, c11.x, fx), sampleFy);
	sample.y = lerp(lerp(c00.y, c10.y, fx), lerp(c01.y, c11.y, fx), sampleFy);
	sample.z = lerp(lerp(c00.z, c10.z, fx), lerp(c01.z, c11.z, fx), sampleFy);
	return sample;
}

void StoreHalfPixel(std::byte* dest, Float3 color)
{
	const uint16_t packed[4] = {
		DirectX::PackedVector::XMConvertFloatToHalf(color.x),
		DirectX::PackedVector::XMConvertFloatToHalf(color.y),
		DirectX::PackedVector::XMConvertFloatToHalf(color.z),
		DirectX::PackedVector::XMConvertFloatToHalf(1.0f),
	};
	std::memcpy(dest, packed, sizeof(packed));
}

[[nodiscard]] Result<uint32_t> ResolveFaceSize(uint32_t requested, uint32_t sourceWidth)
{
	const uint32_t faceSize = requested != 0 ? requested : std::max(1u, sourceWidth / 4u);
	if (faceSize == 0 || faceSize > kMaxFaceSize)
	{
		return FailRuntime<uint32_t>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Environment cube face size must be between 1 and "
			+ std::to_string(kMaxFaceSize));
	}

	return MakeOk(faceSize);
}
} // namespace

Result<EnvironmentCubeImage> LoadEnvironmentCubeFromEquirectangular(
	const std::filesystem::path& absolutePath,
	const EnvironmentCubeLoadOptions& options)
{
	if (absolutePath.empty())
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"Environment map path is empty");
	}

	std::error_code errorCode{};
	if (!std::filesystem::exists(absolutePath, errorCode) || errorCode)
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::FileNotFound,
			"Environment map not found: " + absolutePath.string());
	}

	DirectX::ScratchImage scratch{};
	const HRESULT hr = DirectX::LoadFromHDRFile(absolutePath.wstring().c_str(), nullptr, scratch);
	if (FAILED(hr))
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::ResourceCreationFailed,
			"Failed to decode HDR environment map (HRESULT=0x"
			+ std::format("{:08X}", static_cast<unsigned long>(hr))
			+ "): "
			+ absolutePath.string());
	}

	const DirectX::TexMetadata metadata = scratch.GetMetadata();
	const DirectX::Image* image = scratch.GetImage(0, 0, 0);
	if (image == nullptr || image->pixels == nullptr || metadata.width == 0 || metadata.height == 0)
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"HDR environment map has no image data: " + absolutePath.string());
	}

	if (metadata.format != DXGI_FORMAT_R32G32B32A32_FLOAT)
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"HDR environment map must decode to RGBA32F: " + absolutePath.string());
	}

	if (metadata.width != metadata.height * 2)
	{
		return FailRuntime<EnvironmentCubeImage>(
			LogCategory::Asset,
			ErrorCode::InvalidArgument,
			"HDR environment map must be equirectangular (2:1): " + absolutePath.string());
	}

	auto faceSizeResult = ResolveFaceSize(
		options.faceSize,
		static_cast<uint32_t>(metadata.width));
	if (!faceSizeResult)
	{
		return MakeFail<EnvironmentCubeImage>(faceSizeResult.error.code, faceSizeResult.error.message);
	}

	const uint32_t faceSize = faceSizeResult.value;
	EquirectangularImage source{};
	source.pixels = reinterpret_cast<const float*>(image->pixels);
	source.width = static_cast<uint32_t>(metadata.width);
	source.height = static_cast<uint32_t>(metadata.height);
	source.rowPitch = static_cast<uint32_t>(image->rowPitch);

	EnvironmentCubeImage cube{};
	cube.faceSize = faceSize;
	cube.format = TextureImageFormat::R16G16B16A16_FLOAT;
	cube.sourcePath = absolutePath;

	for (uint32_t faceIndex = 0; faceIndex < kEnvironmentCubeFaceCount; ++faceIndex)
	{
		const auto face = static_cast<EnvironmentCubeFace>(faceIndex);
		TextureImageMip& faceImage = cube.faces[faceIndex];
		faceImage.width = faceSize;
		faceImage.height = faceSize;
		faceImage.rowPitch = faceSize * kHalfPixelBytes;
		faceImage.pixels.resize(static_cast<size_t>(faceImage.rowPitch) * faceSize);

		for (uint32_t y = 0; y < faceSize; ++y)
		{
			const float py = (static_cast<float>(y) + 0.5f) / static_cast<float>(faceSize) * 2.0f - 1.0f;
			std::byte* row = faceImage.pixels.data() + static_cast<size_t>(y) * faceImage.rowPitch;
			for (uint32_t x = 0; x < faceSize; ++x)
			{
				const float px = (static_cast<float>(x) + 0.5f) / static_cast<float>(faceSize) * 2.0f - 1.0f;
				const Float3 direction = Normalize(CubeDirection(face, px, py));
				const Float3 color = SampleEquirectangular(source, direction);
				StoreHalfPixel(row + static_cast<size_t>(x) * kHalfPixelBytes, color);
			}
		}
	}

	LOG_INFO_F(LogCategory::Asset,
		"Projected environment cube {}x{} from {}",
		faceSize,
		faceSize,
		absolutePath.string());
	return MakeOk(std::move(cube));
}
