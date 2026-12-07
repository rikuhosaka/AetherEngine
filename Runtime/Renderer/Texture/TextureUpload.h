#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"

#include <memory>

class RHIBindlessTextureAllocator;
class RHIDevice;

class TextureUpload
{
public:
	TextureUpload(RHIDevice* device, RHIBindlessTextureAllocator* bindlessTextures);

	[[nodiscard]] Result<std::unique_ptr<Texture>> CreateTexture(
		const TextureUploadDesc& desc,
		FrameContext& frameContext,
		RHICommandList* commandList) const;

private:
	RHIDevice* m_device = nullptr;
	RHIBindlessTextureAllocator* m_bindlessTextures = nullptr;
};
