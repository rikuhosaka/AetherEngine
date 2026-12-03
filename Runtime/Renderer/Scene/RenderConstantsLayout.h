#pragma once

#include <cstdint>

struct Material;

namespace RenderRegisters
{
constexpr uint32_t FrameConstants = 0;
constexpr uint32_t ObjectConstants = 1;
constexpr uint32_t MaterialConstants = 2;
constexpr uint32_t ShadowMap = 1;
constexpr uint32_t IrradianceMap = 6;
constexpr uint32_t BrdfLut = 7;
constexpr uint32_t PrefilterMap = 8;
} // namespace RenderRegisters

[[nodiscard]] bool MaterialUsesPassConstantBuffers(const Material& material);

[[nodiscard]] bool IsPassBoundConstantRegister(
	const Material& material,
	uint32_t registerIndex,
	uint32_t space);

[[nodiscard]] bool IsPassBoundShaderResource(uint32_t registerIndex, uint32_t space);
