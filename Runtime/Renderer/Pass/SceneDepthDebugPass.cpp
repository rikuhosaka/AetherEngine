#include "Runtime/Renderer/Pass/SceneDepthDebugPass.h"

#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Renderer/Pipeline/BindlessTextureTable.h"
#include "Runtime/Renderer/Pipeline/GraphicsRootSignature.h"
#include "Runtime/Renderer/Pipeline/PipelineStateCache.h"
#include "Runtime/Renderer/Pipeline/RootSignatureCache.h"
#include "Runtime/Renderer/Pipeline/ShaderRootLayoutBuilder.h"
#include "Runtime/Renderer/ShaderSystem/Cache/ShaderBytecodeCache.h"
#include "Runtime/Renderer/ShaderSystem/Cache/ShaderReflectionCache.h"
#include "Runtime/Renderer/ShaderSystem/Compiler/ShaderCompileDesc.h"
#include "Runtime/Renderer/ShaderSystem/Compiler/ShaderType.h"
#include "Runtime/Renderer/ShaderSystem/ShaderSystemServices.h"
#include "Runtime/RHI/Common/RHIPipelineStateLayout.h"
#include "Runtime/RHI/Interface/RHIGraphicsCommandList.h"
#include "Runtime/RHI/Common/RHIScopedDebugEvent.h"
#include "Runtime/RHI/Interface/RHIDevice.h"
#include "Runtime/RHI/Interface/RHIShader.h"
#include "Runtime/RHI/Interface/RHITransientDescriptorAllocator.h"

#include <algorithm>
#include <cctype>

namespace
{
constexpr uint32_t kTriangleListTopology = 4;

struct ResolvedShaderAsset
{
	std::filesystem::path path{};
	bool isPrecompiled = false;
};

bool IsPrecompiledShaderExtension(const std::filesystem::path& path)
{
	std::string extension = path.extension().string();
	std::ranges::transform(extension, extension.begin(), [](unsigned char ch) {
		return static_cast<char>(std::tolower(ch));
	});
	return extension == ".cso";
}

bool PathExists(const std::filesystem::path& path)
{
	std::error_code errorCode{};
	return std::filesystem::exists(path, errorCode);
}

ResolvedShaderAsset ResolveShaderAssetPath(
	const std::filesystem::path& sourcePath,
	const std::filesystem::path& compiledShaderRoot,
	ShaderSourcePolicy policy)
{
	if (IsPrecompiledShaderExtension(sourcePath))
	{
		return { sourcePath, true };
	}

	const std::filesystem::path csoPath = compiledShaderRoot.empty()
		? std::filesystem::path{}
		: compiledShaderRoot / (sourcePath.stem().string() + ".cso");
	const bool csoExists = !csoPath.empty() && PathExists(csoPath);
	const bool hlslExists = PathExists(sourcePath);

	switch (policy)
	{
	case ShaderSourcePolicy::PrecompiledOnly:
		return { csoPath, true };

	case ShaderSourcePolicy::SourceOnly:
		return { sourcePath, false };

	case ShaderSourcePolicy::PreferPrecompiled:
		if (csoExists)
		{
			return { csoPath, true };
		}
		return { sourcePath, false };

	case ShaderSourcePolicy::PreferSource:
		if (hlslExists)
		{
			return { sourcePath, false };
		}
		if (csoExists)
		{
			return { csoPath, true };
		}
		return { sourcePath, false };
	}

	return { sourcePath, false };
}
} // namespace

void SceneDepthDebugPass::Configure(
	RHIDevice* device,
	ShaderSystemServices* shaderServices,
	RootSignatureCache* rootSignatureCache,
	PipelineStateCache* pipelineStateCache,
	const std::filesystem::path& shaderRoot,
	const std::filesystem::path& compiledShaderRoot,
	ShaderSourcePolicy shaderSourcePolicy)
{
	m_device = device;
	m_shaderServices = shaderServices;
	m_rootSignatureCache = rootSignatureCache;
	m_pipelineStateCache = pipelineStateCache;
	m_shaderRoot = shaderRoot;
	m_compiledShaderRoot = compiledShaderRoot;
	m_shaderSourcePolicy = shaderSourcePolicy;
}

void SceneDepthDebugPass::Execute(FrameContext& frameContext, RHIGraphicsCommandList* commandList)
{
	if (commandList == nullptr || frameContext.depthTexture == nullptr)
	{
		return;
	}

	if (!EnsureReady())
	{
		return;
	}

	if (frameContext.transientDescriptors == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug pass requires transient descriptors");
		return;
	}

	const RHIScopedDebugEvent passEvent(commandList, "SceneDepthDebug");
	commandList->SetTransientDescriptorHeap(frameContext.transientDescriptors);

	if (m_srvTableCount == 0)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug shader resource table is empty");
		return;
	}

	uint32_t firstDescriptorIndex = UINT32_MAX;
	for (uint32_t element = 0; element < m_srvTableCount; ++element)
	{
		const uint32_t descriptorIndex = frameContext.transientDescriptors->Allocate();
		if (descriptorIndex == UINT32_MAX)
		{
			LOG_ERROR(LogCategory::Renderer, "Failed to allocate a scene depth shader resource view");
			return;
		}

		if (element == 0)
		{
			firstDescriptorIndex = descriptorIndex;
		}
		else if (descriptorIndex != firstDescriptorIndex + element)
		{
			LOG_ERROR(LogCategory::Renderer, "Scene depth shader resource descriptors are not contiguous");
			return;
		}

		const CpuDescHandle cpuHandle = frameContext.transientDescriptors->GetCpuHandle(descriptorIndex);
		if (element == m_srvTableOffset)
		{
			m_device->WriteShaderResourceView(frameContext.depthTexture, cpuHandle);
		}
		else
		{
			m_device->WriteNullShaderResourceView(cpuHandle);
		}
	}

	const GpuDescHandle gpuHandle = frameContext.transientDescriptors->GetGpuHandle(firstDescriptorIndex);

	commandList->SetPipelineState(m_pipelineState);
	commandList->SetRootSignature(m_rootSignature);
	BindBindlessTextureTable(commandList, frameContext.bindlessTextures);
	commandList->IASetPrimitiveTopology(kTriangleListTopology);
	commandList->SetGraphicsRootDescriptorTable(m_srvRootParameter, gpuHandle.ptr);
	commandList->DrawInstanced(3, 1, 0, 0);
}

bool SceneDepthDebugPass::EnsureReady()
{
	if (m_ready)
	{
		return true;
	}
	if (m_failed)
	{
		return false;
	}

	if (m_device == nullptr || m_shaderServices == nullptr || !m_shaderServices->IsInitialized()
		|| m_rootSignatureCache == nullptr || m_pipelineStateCache == nullptr || m_shaderRoot.empty())
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug pass is not configured");
		m_failed = true;
		return false;
	}

	const auto acquireBytecode = [this](const std::filesystem::path& sourcePath, ShaderStage stage)
		-> Result<ShaderBytecodeHandle>
	{
		const ResolvedShaderAsset asset = ResolveShaderAssetPath(
			sourcePath,
			m_compiledShaderRoot,
			m_shaderSourcePolicy);

		ShaderCompileDesc compileDesc{};
		compileDesc.FilePath = asset.path;
		compileDesc.Stage = stage;
		compileDesc.EntryPoint = sourcePath.stem().string();
		if (!asset.isPrecompiled)
		{
			compileDesc.IncludeDirectories.push_back(sourcePath.parent_path());
		}

		return m_shaderServices->GetBytecodeCache().Acquire(compileDesc);
	};

	const std::filesystem::path vertexPath = m_shaderRoot / "SceneDepthVS.hlsl";
	const std::filesystem::path pixelPath = m_shaderRoot / "SceneDepthPS.hlsl";

	auto vsBytecodeResult = acquireBytecode(vertexPath, ShaderStage::Vertex);
	auto psBytecodeResult = acquireBytecode(pixelPath, ShaderStage::Pixel);
	if (!vsBytecodeResult || !psBytecodeResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to load scene depth debug shaders");
		m_failed = true;
		return false;
	}

	ShaderBytecodeCache& bytecodeCache = m_shaderServices->GetBytecodeCache();
	ShaderReflectionCache& reflectionCache = m_shaderServices->GetReflectionCache();
	const ShaderBytecode* vsBytecode = bytecodeCache.GetBytecode(vsBytecodeResult.value);
	const ShaderBytecode* psBytecode = bytecodeCache.GetBytecode(psBytecodeResult.value);
	if (vsBytecode == nullptr || psBytecode == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug shader bytecode is missing");
		m_failed = true;
		return false;
	}

	auto vsReflectionResult = reflectionCache.GetOrReflect(
		vsBytecodeResult.value,
		bytecodeCache,
		ShaderStage::Vertex);
	auto psReflectionResult = reflectionCache.GetOrReflect(
		psBytecodeResult.value,
		bytecodeCache,
		ShaderStage::Pixel);
	if (!vsReflectionResult || !psReflectionResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to reflect scene depth debug shaders");
		m_failed = true;
		return false;
	}

	const ShaderReflectionData* vsReflection = reflectionCache.GetData(vsReflectionResult.value);
	const ShaderReflectionData* psReflection = reflectionCache.GetData(psReflectionResult.value);
	if (vsReflection == nullptr || psReflection == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug shader reflection is missing");
		m_failed = true;
		return false;
	}

	const RHIRootSignatureLayout rootSignatureLayout = MakeGraphicsRootSignatureLayout();
	const ShaderReflectionData shaderStages[] = { *vsReflection, *psReflection };
	auto bindingSlotsResult = MapRootSignatureBindings(rootSignatureLayout, shaderStages);
	if (!bindingSlotsResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug shaders are incompatible with the graphics root signature");
		m_failed = true;
		return false;
	}

	bool foundSrv = false;
	for (const ShaderRootBindingSlot& slot : bindingSlotsResult.value)
	{
		if (slot.RootType == RHIRootParamType::SRV)
		{
			if (slot.RootParameterIndex >= rootSignatureLayout.parameters.size())
			{
				LOG_ERROR(LogCategory::Renderer, "Scene depth shader resource is outside the root signature");
				m_failed = true;
				return false;
			}

			const RHIRootParameterDesc& parameter = rootSignatureLayout.parameters[slot.RootParameterIndex];
			if (parameter.kind != RHIRootParameterKind::DescriptorTable
				|| slot.RangeIndex >= parameter.ranges.size())
			{
				LOG_ERROR(LogCategory::Renderer, "Scene depth shader resource is not in a descriptor table");
				m_failed = true;
				return false;
			}

			const RHIRootDescriptorRange& range = parameter.ranges[slot.RangeIndex];
			if (range.unbounded || range.count == 0
				|| slot.TableOffset < range.offset
				|| slot.TableOffset >= range.offset + range.count)
			{
				LOG_ERROR(LogCategory::Renderer, "Scene depth shader resource is outside its descriptor range");
				m_failed = true;
				return false;
			}

			m_srvRootParameter = slot.RootParameterIndex;
			m_srvTableCount = range.count;
			m_srvTableOffset = slot.TableOffset - range.offset;
			foundSrv = true;
			break;
		}
	}
	if (!foundSrv)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug shader is missing a texture binding");
		m_failed = true;
		return false;
	}

	auto rootSignatureResult = m_rootSignatureCache->GetOrCreateRootSignature(rootSignatureLayout);
	if (!rootSignatureResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the scene depth debug root signature");
		m_failed = true;
		return false;
	}
	m_rootSignature = m_rootSignatureCache->GetRootSignature(rootSignatureResult.value);

	auto vertexShaderResult = m_device->CreateVertexShader(std::span<const std::byte>(vsBytecode->Data));
	auto pixelShaderResult = m_device->CreatePixelShader(std::span<const std::byte>(psBytecode->Data));
	if (!vertexShaderResult || !pixelShaderResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create scene depth debug shader objects");
		m_failed = true;
		return false;
	}
	m_vertexShader = std::move(vertexShaderResult.value);
	m_pixelShader = std::move(pixelShaderResult.value);

	RHIPipelineStateLayout pipelineLayout{};
	pipelineLayout.vertexShader = m_vertexShader.get();
	pipelineLayout.pixelShader = m_pixelShader.get();
	pipelineLayout.inputLayout = InputLayoutType::None;
	pipelineLayout.depth = DepthStencilState::DepthNone;
	pipelineLayout.dsvFormat = DSV_FORMAT::Unknown;
	pipelineLayout.raster = RasterizerState::NoCull;
	pipelineLayout.rootSignature = rootSignatureLayout;
	pipelineLayout.DebugName = "SceneDepthDebug";

	auto pipelineStateResult = m_pipelineStateCache->GetOrCreatePipelineState(pipelineLayout);
	if (!pipelineStateResult)
	{
		LOG_ERROR(LogCategory::Renderer, "Failed to create the scene depth debug pipeline");
		m_failed = true;
		return false;
	}
	m_pipelineState = m_pipelineStateCache->GetPipelineState(pipelineStateResult.value);
	if (m_rootSignature == nullptr || m_pipelineState == nullptr)
	{
		LOG_ERROR(LogCategory::Renderer, "Scene depth debug pipeline objects are missing");
		m_failed = true;
		return false;
	}

	m_ready = true;
	return true;
}
