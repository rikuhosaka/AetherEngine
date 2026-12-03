#pragma once

#include "Runtime/RHI/Common/RHIRootSignatureLayout.h"

inline void AppendStandardRootParameters(RHIRootSignatureLayout& layout)
{
	const auto addTable = [&](
		RHIRootParamType type,
		std::uint32_t shaderRegister,
		std::uint32_t count)
	{
		RHIRootParameterDesc parameter{};
		parameter.kind = RHIRootParameterKind::DescriptorTable;
		parameter.visibility = RHIShaderVisibility::All;

		RHIRootDescriptorRange range{};
		range.type = type;
		range.count = count;
		range.baseRegister = shaderRegister;
		range.space = 0;
		range.offset = 0;
		parameter.ranges.push_back(range);
		layout.parameters.push_back(std::move(parameter));
	};

	addTable(RHIRootParamType::CBV, 0, 1);
	addTable(RHIRootParamType::CBV, 1, 1);
	addTable(RHIRootParamType::CBV, 2, 1);
	addTable(RHIRootParamType::SRV, 0, 16);
	addTable(RHIRootParamType::UAV, 0, 8);

	RHIRootStaticSampler sampler{};
	sampler.shaderRegister = 0;
	sampler.space = 0;
	sampler.filter = RHIFilterMode::Linear;
	sampler.addressU = RHIAddressMode::Wrap;
	sampler.addressV = RHIAddressMode::Wrap;
	sampler.addressW = RHIAddressMode::Wrap;
	sampler.visibility = RHIShaderVisibility::All;
	layout.staticSamplers.push_back(sampler);

	RHIRootStaticSampler lutSampler{};
	lutSampler.shaderRegister = 1;
	lutSampler.space = 0;
	lutSampler.filter = RHIFilterMode::Linear;
	lutSampler.addressU = RHIAddressMode::Clamp;
	lutSampler.addressV = RHIAddressMode::Clamp;
	lutSampler.addressW = RHIAddressMode::Clamp;
	lutSampler.visibility = RHIShaderVisibility::All;
	layout.staticSamplers.push_back(lutSampler);
}

// Graphics PSO 用。入力レイアウトを使うため AllowInputAssembler が付く。
// そのフラグ付きのルートシグネチャはコンピュート PSO には渡せない。
[[nodiscard]] inline RHIRootSignatureLayout MakeGraphicsRootSignatureLayout()
{
	RHIRootSignatureLayout layout{};
	layout.flags = RHIRootSignatureFlags::AllowInputAssembler;
	layout.DebugName = "Graphics";
	AppendStandardRootParameters(layout);
	return layout;
}

// 標準パラメータと同じレジスタ並びで、コンピュート PSO に渡せるルートシグネチャ。
[[nodiscard]] inline RHIRootSignatureLayout MakeComputeRootSignatureLayout()
{
	RHIRootSignatureLayout layout{};
	layout.flags = RHIRootSignatureFlags::None;
	layout.DebugName = "Compute";
	AppendStandardRootParameters(layout);
	return layout;
}

[[nodiscard]] inline bool IsComputeRootSignatureLayout(const RHIRootSignatureLayout& layout)
{
	const auto flags = static_cast<std::uint32_t>(layout.flags);
	const auto blocked =
		static_cast<std::uint32_t>(RHIRootSignatureFlags::AllowInputAssembler) |
		static_cast<std::uint32_t>(RHIRootSignatureFlags::DenyComputeShaderAccess);
	if ((flags & blocked) != 0)
	{
		return false;
	}

	for (const RHIRootParameterDesc& parameter : layout.parameters)
	{
		if (parameter.visibility != RHIShaderVisibility::All &&
			parameter.visibility != RHIShaderVisibility::Compute)
		{
			return false;
		}
	}

	for (const RHIRootStaticSampler& sampler : layout.staticSamplers)
	{
		if (sampler.visibility != RHIShaderVisibility::All &&
			sampler.visibility != RHIShaderVisibility::Compute)
		{
			return false;
		}
	}

	return true;
}
