#include "Runtime/Renderer/Pass/FrameConstantsBinder.h"

#include "Runtime/Renderer/Pass/ObjectConstantsBinder.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <cstring>

namespace
{
[[nodiscard]] const ShaderRootBindingSlot* FindCbvBindingSlot(
	const Material& material,
	uint32_t registerIndex,
	uint32_t space)
{
	for (const ShaderRootBindingSlot& slot : material.bindingSlots)
	{
		if (slot.IsRootConstants)
		{
			continue;
		}

		if (slot.RootType != RHIRootParamType::CBV)
		{
			continue;
		}

		if (slot.Register == registerIndex && slot.Space == space)
		{
			return &slot;
		}
	}

	return nullptr;
}

[[nodiscard]] bool BindConstantBufferAtRegister(
	FrameContext& frameContext,
	RHIGraphicsCommandList* commandList,
	const Material& material,
	uint32_t registerIndex,
	uint32_t space,
	const void* data,
	size_t dataSize)
{
	if (commandList == nullptr || data == nullptr || dataSize == 0)
	{
		LOG_FATAL(LogCategory::Renderer, "Pass constant bind called with invalid arguments");
		return false;
	}

	if (frameContext.uploadBuffer == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "Pass constant bind requires an upload buffer");
		return false;
	}

	const ShaderRootBindingSlot* bindingSlot = FindCbvBindingSlot(material, registerIndex, space);
	if (bindingSlot == nullptr)
	{
		return false;
	}

	if (bindingSlot->RootParameterIndex >= material.rootSignatureLayout.parameters.size()
		|| material.rootSignatureLayout.parameters[bindingSlot->RootParameterIndex].kind
			!= RHIRootParameterKind::RootCBV)
	{
		LOG_ERROR(LogCategory::Renderer, "Pass constant buffer is not a root CBV");
		return false;
	}

	RHIUploadAllocation allocation = frameContext.uploadBuffer->Allocate(dataSize, 256);
	if (allocation.cpuAddress == nullptr || allocation.gpuVirtualAddress == 0)
	{
		LOG_ERROR(LogCategory::RHI, "Upload buffer allocation failed during pass constant bind");
		return false;
	}

	std::memcpy(allocation.cpuAddress, data, dataSize);
	commandList->SetGraphicsRootConstantBufferView(
		bindingSlot->RootParameterIndex,
		allocation.gpuVirtualAddress);
	return true;
}
} // namespace

FrameConstantsBinder::FrameConstantsBinder(RHIDevice* device)
	: m_device(device)
{
}

bool FrameConstantsBinder::Bind(
	FrameContext& frameContext,
	RHIGraphicsCommandList* commandList,
	const Material& material,
	const FrameConstants& constants) const
{
	if (m_device == nullptr || commandList == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "FrameConstantsBinder::Bind called with null command list");
		return false;
	}

	return BindConstantBufferAtRegister(
		frameContext,
		commandList,
		material,
		RenderRegisters::FrameConstants,
		0,
		&constants,
		sizeof(FrameConstants));
}

ObjectConstantsBinder::ObjectConstantsBinder(RHIDevice* device)
	: m_device(device)
{
}

bool ObjectConstantsBinder::Bind(
	FrameContext& frameContext,
	RHIGraphicsCommandList* commandList,
	const Material& material,
	const ObjectConstants& constants) const
{
	if (m_device == nullptr || commandList == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "ObjectConstantsBinder::Bind called with null command list");
		return false;
	}

	return BindConstantBufferAtRegister(
		frameContext,
		commandList,
		material,
		RenderRegisters::ObjectConstants,
		0,
		&constants,
		sizeof(ObjectConstants));
}
