#pragma once

#include "Runtime/Renderer/Pipeline/GraphicsRootSignature.h"
#include "Runtime/RHI/Interface/RHIBindlessTextureAllocator.h"
#include "Runtime/RHI/Interface/RHICommandList.h"

inline void BindBindlessTextureTable(
	RHICommandList* commandList,
	const RHIBindlessTextureAllocator* bindlessTextures)
{
	if (commandList == nullptr || bindlessTextures == nullptr)
	{
		return;
	}

	const GpuDescHandle tableHandle = bindlessTextures->GetTableGpuHandle();
	if (tableHandle.ptr == 0)
	{
		return;
	}

	commandList->SetGraphicsRootDescriptorTable(kBindlessTextureRootParameter, tableHandle.ptr);
}
