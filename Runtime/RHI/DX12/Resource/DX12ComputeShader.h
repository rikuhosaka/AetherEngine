#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Interface/RHIShader.h"

#include <memory>

class ShaderImpl;

class DX12ComputeShader : public RHIComputeShader
{
public:
	~DX12ComputeShader() override;

	[[nodiscard]] bool IsValid() const;

	static Result<std::unique_ptr<DX12ComputeShader>> Create(std::span<const std::byte> bytecode);

private:
	explicit DX12ComputeShader(std::span<const std::byte> bytecode);

	std::unique_ptr<ShaderImpl> m_impl = nullptr;

	ShaderImpl* GetImpl() const { return m_impl.get(); }

	friend class DX12PipelineState;
};
