#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Resource/FrameContext.h"
#include "Runtime/Renderer/Texture/TextureTypes.h"

#include <memory>

class RHIBindlessTextureAllocator;
class RHIDevice;
class RHIStagingUploader;
class RHICopyCommandList;
class RHIFence;

class TextureUpload
{
public:
	TextureUpload(RHIDevice* device, RHIBindlessTextureAllocator* bindlessTextures);

	[[nodiscard]] Result<std::unique_ptr<Texture>> CreateTexture(
		const TextureUploadDesc& desc,
		RHIStagingUploader* stagingUploader,
		RHICopyCommandList* copyCommandList,
		RHIFence* copyFence) const;

private:
	RHIDevice* m_device = nullptr;
	RHIBindlessTextureAllocator* m_bindlessTextures = nullptr;
};
