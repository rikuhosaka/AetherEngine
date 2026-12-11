#include "Runtime/Renderer/Texture/TextureSystemServices.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHICommandList.h"

Result<std::unique_ptr<TextureSystemServices>> TextureSystemServices::Create(
	RHIDevice* device,
	RHIBindlessTextureAllocator* bindlessTextures)
{
	if (device == nullptr || bindlessTextures == nullptr)
	{
		return FailInternal<std::unique_ptr<TextureSystemServices>>(
			LogCategory::Renderer,
			ErrorCode::InvalidArgument,
			"TextureSystemServices requires a device and bindless texture allocator");
	}
	return MakeOk(std::unique_ptr<TextureSystemServices>(
		new TextureSystemServices(device, bindlessTextures)));
}

TextureSystemServices::TextureSystemServices(
	RHIDevice* device,
	RHIBindlessTextureAllocator* bindlessTextures)
	: m_upload(device, bindlessTextures)
{
}

Result<TextureHandle> TextureSystemServices::UploadTexture(
	const TextureUploadDesc& desc,
	RHIStagingUploader* stagingUploader,
	RHICopyCommandList* copyCommandList,
	RHIFence* copyFence,
	std::string_view cacheKey)
{
	if (!cacheKey.empty())
	{
		if (const TextureHandle cached = m_loadCache.Find(cacheKey); cached.IsValid())
		{
			return MakeOk(cached);
		}
	}
	
	auto textureResult = m_upload.CreateTexture(desc, stagingUploader, copyCommandList, copyFence);
	if (!textureResult)
	{
		return MakeFail<TextureHandle>(textureResult.error.code, textureResult.error.message);
	}

	const TextureHandle handle = m_pool.Add(std::move(textureResult.value));
	m_loadCache.Store(cacheKey, handle);
	return MakeOk(handle);
}
