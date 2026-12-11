#pragma once

#include "Runtime/RHI/Interface/RHICommandList.h"

// Copy-queue command list. Recording is limited to the operations on RHICommandList.
class RHICopyCommandList : public RHICommandList
{
protected:
	RHICopyCommandList() = default;
};
