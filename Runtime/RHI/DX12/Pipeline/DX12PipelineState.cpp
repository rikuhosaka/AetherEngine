#include "DX12PipelineState.h"

#include "Runtime/RHI/DX12/Common/DX12Result.h"
#include "Runtime/RHI/DX12/Device/DX12Device.h"
#include "Runtime/RHI/DX12/Device/DeviceImpl.h"
#include "Runtime/RHI/DX12/Resource/DX12VertexShader.h"
#include "Runtime/RHI/DX12/Resource/DX12PixelShader.h"
#include "Runtime/RHI/DX12/Resource/DX12ComputeShader.h"
#include "Runtime/RHI/DX12/Resource/ShaderImpl.h"
#include "Runtime/RHI/DX12/Pipeline/PipelineImpl.h"
#include "Runtime/RHI/DX12/Pipeline/DX12RootSignature.h"
#include "Runtime/RHI/DX12/Debug/DX12GpuNaming.h"
#include "Runtime/Core/Log/LogMacros.h"


PipelineStateImpl*
DX12PipelineState::GetImpl() const
{
	return m_impl.get();
}

bool DX12PipelineState::IsValid() const
{
	return m_impl != nullptr && m_impl->pipelineState != nullptr;
}

Result<std::unique_ptr<DX12PipelineState>> DX12PipelineState::Create(
	const RHIPipelineDesc& pipelineDesc,
	const DX12Device* dxDevice)
{
	return MakeResourceResult(
		std::unique_ptr<DX12PipelineState>(new DX12PipelineState(pipelineDesc, dxDevice)),
		"Failed to create pipeline state");
}

Result<std::unique_ptr<DX12PipelineState>> DX12PipelineState::Create(
	const RHIComputePipelineDesc& pipelineDesc,
	const DX12Device* dxDevice)
{
	return MakeResourceResult(
		std::unique_ptr<DX12PipelineState>(new DX12PipelineState(pipelineDesc, dxDevice)),
		"Failed to create compute pipeline state");
}

DX12PipelineState::DX12PipelineState(const RHIPipelineDesc& pipelineDesc, const DX12Device* dxDevice)
	: m_impl(std::make_unique<PipelineStateImpl>())
{
	ID3D12Device* device = dxDevice->GetImpl()->device.Get();
	D3D12_GRAPHICS_PIPELINE_STATE_DESC gpipeline = {};

	if (pipelineDesc.vertexShader != nullptr)
	{
		auto vs = static_cast<DX12VertexShader*>(pipelineDesc.vertexShader);
		gpipeline.VS = { vs->GetImpl()->blob->GetBufferPointer(), vs->GetImpl()->blob->GetBufferSize() };
	}
	if (pipelineDesc.pixelShader != nullptr)
	{
		auto ps = static_cast<DX12PixelShader*>(pipelineDesc.pixelShader);
		gpipeline.PS = { ps->GetImpl()->blob->GetBufferPointer(), ps->GetImpl()->blob->GetBufferSize() };
	}

	if (pipelineDesc.rootSignature != nullptr)
	{
		const auto* dxRootSignature = static_cast<const DX12RootSignature*>(pipelineDesc.rootSignature);
		gpipeline.pRootSignature = dxRootSignature->GetImpl()->rootSignature.Get();
	}

	// Keep input layouts alive until CreateGraphicsPipelineState returns.
	const D3D12_INPUT_ELEMENT_DESC positionTexLayout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	const D3D12_INPUT_ELEMENT_DESC basicLayout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 24, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	const D3D12_INPUT_ELEMENT_DESC skinnedLayout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 16, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 28, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 36, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, 48, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 64, D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};
	const D3D12_INPUT_ELEMENT_DESC imguiLayout[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImGuiVertex, position), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(ImGuiVertex, uv), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
		{ "COLOR", 0, DXGI_FORMAT_R8G8B8A8_UNORM, 0, offsetof(ImGuiVertex, color), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0 },
	};

	if (pipelineDesc.inputLayout == InputLayoutType::PositionTex)
	{
		gpipeline.InputLayout.pInputElementDescs = positionTexLayout;
		gpipeline.InputLayout.NumElements = _countof(positionTexLayout);
	}
	else if (pipelineDesc.inputLayout == InputLayoutType::Basic)
	{
		gpipeline.InputLayout.pInputElementDescs = basicLayout;
		gpipeline.InputLayout.NumElements = _countof(basicLayout);
	}
	else if (pipelineDesc.inputLayout == InputLayoutType::Skinned)
	{
		gpipeline.InputLayout.pInputElementDescs = skinnedLayout;
		gpipeline.InputLayout.NumElements = _countof(skinnedLayout);
	}
	else if (pipelineDesc.inputLayout == InputLayoutType::ImGui)
	{
		gpipeline.InputLayout.pInputElementDescs = imguiLayout;
		gpipeline.InputLayout.NumElements = _countof(imguiLayout);
	}
	else if (pipelineDesc.inputLayout == InputLayoutType::None)
	{
		gpipeline.InputLayout.pInputElementDescs = nullptr;
		gpipeline.InputLayout.NumElements = 0;
	}

	gpipeline.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
	if (pipelineDesc.blend == BlendState::AlphaBlend)
	{
		D3D12_RENDER_TARGET_BLEND_DESC& target = gpipeline.BlendState.RenderTarget[0];
		target.BlendEnable = TRUE;
		target.SrcBlend = D3D12_BLEND_SRC_ALPHA;
		target.DestBlend = D3D12_BLEND_INV_SRC_ALPHA;
		target.BlendOp = D3D12_BLEND_OP_ADD;
		target.SrcBlendAlpha = D3D12_BLEND_ONE;
		target.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
		target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
		target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
	}
	gpipeline.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
	gpipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
	gpipeline.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
	gpipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS;
	if (pipelineDesc.depth == DepthStencilState::DepthNone)
	{
		gpipeline.DepthStencilState.DepthEnable = FALSE;
		gpipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	}
	else if (pipelineDesc.depth == DepthStencilState::DepthReadOnly)
	{
		gpipeline.DepthStencilState.DepthEnable = TRUE;
		gpipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ZERO;
	}

	gpipeline.IBStripCutValue = D3D12_INDEX_BUFFER_STRIP_CUT_VALUE_DISABLED;
	gpipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
	if (pipelineDesc.numRT == 0)
	{
		gpipeline.NumRenderTargets = 0;
		gpipeline.RTVFormats[0] = DXGI_FORMAT_UNKNOWN;
	}
	else
	{
		const uint8_t renderTargetCount = pipelineDesc.numRT > 8 ? 8 : pipelineDesc.numRT;
		gpipeline.NumRenderTargets = renderTargetCount;
		for (uint8_t targetIndex = 0; targetIndex < renderTargetCount; ++targetIndex)
		{
			switch (pipelineDesc.rtvFormats[targetIndex])
			{
			case RTV_FORMAT::R16G16B16A16_FLOAT:
				gpipeline.RTVFormats[targetIndex] = DXGI_FORMAT_R16G16B16A16_FLOAT;
				break;
			case RTV_FORMAT::R32G32B32A32_FLOAT:
				gpipeline.RTVFormats[targetIndex] = DXGI_FORMAT_R32G32B32A32_FLOAT;
				break;
			case RTV_FORMAT::R8G8B8A8_UNORM:
			default:
				gpipeline.RTVFormats[targetIndex] = DXGI_FORMAT_R8G8B8A8_UNORM;
				break;
			}
		}
	}
	switch (pipelineDesc.dsvFormat)
	{
	case DSV_FORMAT::Unknown:
		gpipeline.DSVFormat = DXGI_FORMAT_UNKNOWN;
		break;
	case DSV_FORMAT::D24_UNORM_S8_UINT:
		gpipeline.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT;
		break;
	case DSV_FORMAT::D32_FLOAT:
	default:
		gpipeline.DSVFormat = DXGI_FORMAT_D32_FLOAT;
		break;
	}
	gpipeline.SampleDesc = { 1, 0 };
	gpipeline.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;
	gpipeline.NodeMask = 0;
	gpipeline.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

	ComPtr<ID3D12PipelineState> pipelineState;
	HRESULT result = device->CreateGraphicsPipelineState(&gpipeline, IID_PPV_ARGS(&pipelineState));
	if (FAILED(result))
	{
		LOG_ERROR(
			LogCategory::RHI,
			"CreateGraphicsPipelineState failed (HRESULT=0x" +
			std::to_string(static_cast<std::uint32_t>(result)) + ")");
		return;
	}
	m_impl->pipelineState = pipelineState;
	DX12GpuNaming::SetResourceName(pipelineState.Get(), "PSO", pipelineDesc.DebugName);
}

DX12PipelineState::DX12PipelineState(const RHIComputePipelineDesc& pipelineDesc, const DX12Device* dxDevice)
	: m_impl(std::make_unique<PipelineStateImpl>())
{
	if (dxDevice == nullptr || pipelineDesc.computeShader == nullptr)
	{
		LOG_ERROR(LogCategory::RHI, "Compute pipeline state requires a device and compute shader");
		return;
	}

	ID3D12Device* device = dxDevice->GetImpl()->device.Get();
	auto* computeShader = static_cast<DX12ComputeShader*>(pipelineDesc.computeShader);
	if (computeShader->GetImpl() == nullptr || computeShader->GetImpl()->blob == nullptr)
	{
		LOG_ERROR(LogCategory::RHI, "Compute shader bytecode is invalid");
		return;
	}

	D3D12_COMPUTE_PIPELINE_STATE_DESC computePipeline = {};
	computePipeline.CS = {
		computeShader->GetImpl()->blob->GetBufferPointer(),
		computeShader->GetImpl()->blob->GetBufferSize()
	};

	if (pipelineDesc.rootSignature != nullptr)
	{
		const auto* dxRootSignature = static_cast<const DX12RootSignature*>(pipelineDesc.rootSignature);
		computePipeline.pRootSignature = dxRootSignature->GetImpl()->rootSignature.Get();
	}

	computePipeline.NodeMask = 0;
	computePipeline.Flags = D3D12_PIPELINE_STATE_FLAG_NONE;

	ComPtr<ID3D12PipelineState> pipelineState;
	const HRESULT result = device->CreateComputePipelineState(&computePipeline, IID_PPV_ARGS(&pipelineState));
	if (FAILED(result))
	{
		LOG_ERROR(
			LogCategory::RHI,
			"CreateComputePipelineState failed (HRESULT=0x" +
			std::to_string(static_cast<std::uint32_t>(result)) + ")");
		return;
	}
	m_impl->pipelineState = pipelineState;
	DX12GpuNaming::SetResourceName(pipelineState.Get(), "ComputePSO", pipelineDesc.DebugName);
}

DX12PipelineState::~DX12PipelineState()
{
	// ComPtr owns the COM object lifetime; avoid manual Release() (double-release).
	if (m_impl != nullptr)
	{
		m_impl->pipelineState.Reset();
	}
}