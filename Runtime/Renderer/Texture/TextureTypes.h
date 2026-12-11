#pragma once

#include "Runtime/Core/Handle/Handle.h"
#include "Runtime/RHI/Common/RHIDescriptor.h"
#include "Runtime/RHI/Common/RHIFormat.h"
#include "Runtime/RHI/Common/RHITexture.h"
#include "Runtime/RHI/Interface/RHIBindlessTextureAllocator.h"
#include "Runtime/RHI/Interface/RHITexture.h"

#include <cstdint>
#include <memory>
#include <span>
#include <vector>

struct TextureMipData
{
	std::span<const std::byte> pixels{};
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitch = 0;
};

struct TextureUploadDesc
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t mipLevels = 1;
	uint32_t arraySize = 1;
	// When set, arraySize is 6 and mips are one entry per face in D3D order (+X -X +Y -Y +Z -Z).
	bool cubeMap = false;
	ERHITextureUsage usage = ERHITextureUsage::ShaderResource;
	ERHIFormat format = ERHIFormat::R8G8B8A8_UNORM;
	std::vector<TextureMipData> mips{};

	// Optional label forwarded to RHITextureDesc::DebugName. UTF-8.
	const char* DebugName = nullptr;
};

struct Texture
{
	std::unique_ptr<RHITexture> resource{};
	RHITextureDesc desc{};
	CbvSrvUavHandle srv{};
	bool srvValid = false;
	uint32_t bindlessIndex = 0;
	RHIBindlessTextureAllocator* bindlessAllocator = nullptr;
	// Copy queue fence that must complete before the graphics queue samples this texture. 0 when no copy is pending.
	uint64_t copyFenceValue = 0;

	Texture() = default;
	Texture(const Texture&) = delete;
	Texture& operator=(const Texture&) = delete;
	Texture(Texture&&) = delete;
	Texture& operator=(Texture&&) = delete;

	~Texture()
	{
		if (bindlessAllocator != nullptr && bindlessIndex != 0)
		{
			bindlessAllocator->Release(bindlessIndex);
			bindlessIndex = 0;
			bindlessAllocator = nullptr;
		}
	}
};

using TextureHandle = Handle<Texture>;
