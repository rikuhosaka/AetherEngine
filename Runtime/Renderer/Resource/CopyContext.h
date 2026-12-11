#pragma once

#include "Runtime/RHI/Interface/RHICopyCommandList.h"

struct CopyCommandListContext
{
	uint32_t copyListIndex = 0;
	uint64_t fenceValue = 0;

	RHICopyCommandList* copyCommandList = nullptr;
};