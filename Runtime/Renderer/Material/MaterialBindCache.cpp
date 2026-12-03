#include "Runtime/Renderer/Material/MaterialBindCache.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Renderer/Scene/RenderConstantsLayout.h"
#include "Runtime/Renderer/Texture/TextureSystemServices.h"
#include "Runtime/RHI/Common/RHIRootSignatureLayout.h"
#include "Runtime/RHI/Interface/RHICommandList.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHITexture.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"
#include "Runtime/RHI/Interface/RHIUploadBuffer.h"

#include <cstring>
#include <optional>

namespace
{
std::optional<size_t> FindConstantLayoutIndex(
	const Material& material,
	uint32_t registerIndex,
	uint32_t space)
{
	for (size_t layoutIndex = 0; layoutIndex < material.constantLayout.size(); ++layoutIndex)
	{
		const ShaderConstantBuffer& layout = material.constantLayout[layoutIndex];
		if (layout.Register == registerIndex && layout.Space == space)
		{
			return layoutIndex;
		}
	}

	return std::nullopt;
}

uint32_t ResolveRootConstantCount(const Material& material, const ShaderRootBindingSlot& slot)
{
	if (slot.RootParameterIndex < material.rootSignatureLayout.parameters.size())
	{
		const RHIRootParameterDesc& parameter =
			material.rootSignatureLayout.parameters[slot.RootParameterIndex];
		if (parameter.kind == RHIRootParameterKind::Constants)
		{
			return parameter.constants.num32BitValues;
		}
	}

	return slot.BindCount;
}

bool ShaderResourceParameterAlreadyBound(
	const Material& material,
	size_t slotIndex,
	uint32_t rootParameterIndex)
{
	for (size_t earlierIndex = 0; earlierIndex < slotIndex; ++earlierIndex)
	{
		const ShaderRootBindingSlot& earlier = material.bindingSlots[earlierIndex];
		if (earlier.RootType == RHIRootParamType::SRV && earlier.RootParameterIndex == rootParameterIndex)
		{
			return true;
		}
	}

	return false;
}

bool BindShaderResourceTable(
	RHIDevice* device,
	FrameContext& frameContext,
	RHICommandList* commandList,
	const Material& material,
	const MaterialInstance& instance,
	TextureSystemServices& textureServices,
	RHITexture* shadowMap,
	RHITexture* irradianceMap,
	RHITexture* brdfLut,
	RHITexture* prefilterMap,
	uint32_t rootParameterIndex,
	size_t& textureIndex)
{
	if (rootParameterIndex >= material.rootSignatureLayout.parameters.size())
	{
		LOG_ERROR(LogCategory::Renderer, "Material shader resource table is outside the root signature");
		return false;
	}

	const RHIRootParameterDesc& parameter = material.rootSignatureLayout.parameters[rootParameterIndex];
	const RHIRootDescriptorRange* range = nullptr;
	for (const ShaderRootBindingSlot& slot : material.bindingSlots)
	{
		if (slot.RootType != RHIRootParamType::SRV || slot.RootParameterIndex != rootParameterIndex)
		{
			continue;
		}

		if (parameter.kind != RHIRootParameterKind::DescriptorTable || slot.RangeIndex >= parameter.ranges.size())
		{
			LOG_ERROR(LogCategory::Renderer, "Material shader resource is not in a descriptor table");
			return false;
		}

		const RHIRootDescriptorRange& candidate = parameter.ranges[slot.RangeIndex];
		if (range == nullptr)
		{
			range = &candidate;
			continue;
		}

		if (range != &candidate)
		{
			LOG_ERROR(LogCategory::Renderer, "Material shader resources span more than one descriptor range");
			return false;
		}
	}

	if (range == nullptr || range->unbounded || range->count == 0)
	{
		LOG_ERROR(LogCategory::Renderer, "Material shader resource table has no bounded descriptor range");
		return false;
	}

	uint32_t firstDescriptorIndex = UINT32_MAX;
	for (uint32_t element = 0; element < range->count; ++element)
	{
		const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
		if (descriptorIndex == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::RHI, "Transient descriptor allocation failed during material bind");
			return false;
		}

		if (element == 0)
		{
			firstDescriptorIndex = descriptorIndex;
		}
		else if (descriptorIndex != firstDescriptorIndex + element)
		{
			LOG_ERROR(LogCategory::RHI, "Material shader resource descriptors are not contiguous");
			return false;
		}

		const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
		const uint32_t tableOffset = range->offset + element;
		const ShaderRootBindingSlot* elementSlot = nullptr;
		for (const ShaderRootBindingSlot& slot : material.bindingSlots)
		{
			if (slot.RootType != RHIRootParamType::SRV || slot.RootParameterIndex != rootParameterIndex)
			{
				continue;
			}

			if (slot.TableOffset != tableOffset)
			{
				continue;
			}

			if (elementSlot != nullptr)
			{
				LOG_ERROR(LogCategory::Renderer, "Material shader resource table has overlapping bindings");
				return false;
			}

			elementSlot = &slot;
		}

		if (elementSlot == nullptr)
		{
			device->WriteNullShaderResourceView(cpuHandle);
			continue;
		}

		if (IsPassBoundShaderResource(elementSlot->Register, elementSlot->Space))
		{
			if (elementSlot->Register == RenderRegisters::IrradianceMap)
			{
				if (irradianceMap == nullptr)
				{
					device->WriteNullCubeShaderResourceView(cpuHandle);
				}
				else
				{
					device->WriteShaderResourceView(irradianceMap, cpuHandle);
				}
				continue;
			}

			if (elementSlot->Register == RenderRegisters::PrefilterMap)
			{
				if (prefilterMap == nullptr)
				{
					device->WriteNullCubeShaderResourceView(cpuHandle);
				}
				else
				{
					device->WriteShaderResourceView(prefilterMap, cpuHandle);
				}
				continue;
			}

			if (elementSlot->Register == RenderRegisters::BrdfLut)
			{
				if (brdfLut == nullptr)
				{
					device->WriteNullShaderResourceView(cpuHandle);
				}
				else
				{
					device->WriteShaderResourceView(brdfLut, cpuHandle);
				}
				continue;
			}

			if (shadowMap == nullptr)
			{
				LOG_ERROR(LogCategory::Renderer, "Material requires a shadow map that was not provided");
				return false;
			}

			device->WriteShaderResourceView(shadowMap, cpuHandle);
			continue;
		}

		if (textureIndex >= instance.boundTextures.size())
		{
			LOG_FATAL(LogCategory::Renderer, "Material instance missing bound texture");
			return false;
		}

		Texture* texture = textureServices.GetTexture(instance.boundTextures[textureIndex]);
		if (texture == nullptr || texture->resource == nullptr)
		{
			LOG_ERROR(LogCategory::Renderer, "Material bound texture is invalid");
			return false;
		}

		device->WriteShaderResourceView(texture->resource.get(), cpuHandle);
		++textureIndex;
	}

	const GpuDescHandle tableGpuHandle = frameContext.transientDescriptors->GetGpuHandle(firstDescriptorIndex);
	commandList->SetGraphicsRootDescriptorTable(rootParameterIndex, tableGpuHandle.ptr);
	return true;
}
} // namespace

MaterialBindCache::MaterialBindCache(RHIDevice* device)
	: m_device(device)
{
}

bool MaterialBindCache::Bind(
	FrameContext& frameContext,
	RHICommandList* commandList,
	const Material& material,
	const MaterialInstance& instance,
	TextureSystemServices& textureServices,
	RHITexture* shadowMap,
	RHITexture* irradianceMap,
	RHITexture* brdfLut,
	RHITexture* prefilterMap) const
{
	if (m_device == nullptr || commandList == nullptr || frameContext.transientDescriptors == nullptr)
	{
		LOG_FATAL(LogCategory::Renderer, "MaterialBindCache::Bind called with invalid dependencies");
		return false;
	}

	commandList->SetTransientDescriptorHeap(frameContext.transientDescriptors);

	size_t textureIndex = 0;

	for (size_t slotIndex = 0; slotIndex < material.bindingSlots.size(); ++slotIndex)
	{
		const ShaderRootBindingSlot& slot = material.bindingSlots[slotIndex];
		// Frame/object constants are bound by the pass; binding material data here would overwrite them.
		if (slot.RootType == RHIRootParamType::CBV
			&& IsPassBoundConstantRegister(material, slot.Register, slot.Space))
		{
			continue;
		}

		if (slot.IsRootConstants)
		{
			const std::optional<size_t> layoutIndex =
				FindConstantLayoutIndex(material, slot.Register, slot.Space);
			if (!layoutIndex.has_value())
			{
				LOG_ERROR(LogCategory::Renderer,
					"Material bind failed: root constants layout not found");
				return false;
			}

			if (*layoutIndex >= instance.constantBuffers.size())
			{
				LOG_ERROR(LogCategory::Renderer,
					"Material bind failed: root constants data missing from material instance");
				return false;
			}

			const std::vector<std::byte>& constantData = instance.constantBuffers[*layoutIndex];
			if (constantData.empty())
			{
				LOG_ERROR(LogCategory::Renderer,
					"Material bind failed: root constants data is empty");
				return false;
			}

			const uint32_t num32BitValues = ResolveRootConstantCount(material, slot);
			const size_t requiredBytes = static_cast<size_t>(num32BitValues) * sizeof(uint32_t);
			if (constantData.size() < requiredBytes)
			{
				LOG_ERROR(LogCategory::Renderer,
					"Material bind failed: root constants data is too small");
				return false;
			}

			commandList->SetGraphicsRoot32BitConstants(
				slot.RootParameterIndex,
				num32BitValues,
				constantData.data(),
				0);
			continue;
		}

		if (slot.RootType == RHIRootParamType::SRV)
		{
			if (ShaderResourceParameterAlreadyBound(material, slotIndex, slot.RootParameterIndex))
			{
				continue;
			}

			if (!BindShaderResourceTable(
				m_device,
				frameContext,
				commandList,
				material,
				instance,
				textureServices,
				shadowMap,
				irradianceMap,
				brdfLut,
				prefilterMap,
				slot.RootParameterIndex,
				textureIndex))
			{
				return false;
			}
			continue;
		}

		if (slot.RootType != RHIRootParamType::CBV)
		{
			continue;
		}

		const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
		if (descriptorIndex == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::RHI, "Transient descriptor allocation failed during material bind");
			return false;
		}

		const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
		const GpuDescHandle gpuHandle = frameContext.transientDescriptors->GetGpuHandle(descriptorIndex);

		const std::optional<size_t> layoutIndex =
			FindConstantLayoutIndex(material, slot.Register, slot.Space);
		if (!layoutIndex.has_value()
			|| *layoutIndex >= instance.constantBuffers.size()
			|| frameContext.uploadBuffer == nullptr)
		{
			LOG_FATAL(LogCategory::Renderer, "Material instance missing constant buffer data");
			return false;
		}

		const std::vector<std::byte>& constantData = instance.constantBuffers[*layoutIndex];
		if (constantData.empty())
		{
			LOG_ERROR(LogCategory::Renderer, "Material constant buffer data is empty");
			return false;
		}

		const size_t constantSize = constantData.size();
		RHIUploadAllocation allocation = frameContext.uploadBuffer->Allocate(constantSize, 256);
		if (allocation.cpuAddress == nullptr)
		{
			LOG_ERROR(LogCategory::RHI, "Upload buffer allocation failed during material bind");
			return false;
		}

		std::memcpy(allocation.cpuAddress, constantData.data(), constantSize);
		m_device->WriteConstantBufferView(
			frameContext.uploadBuffer,
			allocation.offset,
			static_cast<uint32_t>(constantSize),
			cpuHandle);

		commandList->SetGraphicsRootDescriptorTable(slot.RootParameterIndex, gpuHandle.ptr);
	}

	return true;
}
