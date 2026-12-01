#include "DX12ComputeShader.h"

#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Resource/ShaderImpl.h"

namespace
{
bool CreateBlobFromBytecode(std::span<const std::byte> bytecode, ComPtr<ID3DBlob>& outBlob)
{
	if (bytecode.empty())
	{
		return false;
	}
	const HRESULT hr = D3DCreateBlob(bytecode.size(), &outBlob);
	if (FAILED(hr))
	{
		return false;
	}
	std::memcpy(outBlob->GetBufferPointer(), bytecode.data(), bytecode.size());
	return true;
}
} // namespace

bool DX12ComputeShader::IsValid() const
{
	return m_impl != nullptr && m_impl->blob != nullptr;
}

Result<std::unique_ptr<DX12ComputeShader>> DX12ComputeShader::Create(std::span<const std::byte> bytecode)
{
	return MakeResourceResult(
		std::unique_ptr<DX12ComputeShader>(new DX12ComputeShader(bytecode)),
		"Failed to create compute shader");
}

DX12ComputeShader::DX12ComputeShader(std::span<const std::byte> bytecode)
	: m_impl(std::make_unique<ShaderImpl>())
{
	ComPtr<ID3DBlob> blob;
	if (!CreateBlobFromBytecode(bytecode, blob))
	{
		return;
	}
	m_impl->blob = blob;
}

DX12ComputeShader::~DX12ComputeShader() = default;
