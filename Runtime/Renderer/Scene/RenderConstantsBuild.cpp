#include "Runtime/Renderer/Scene/RenderConstantsBuild.h"

#include "Runtime/Core/Math/Matrix.h"
#include "Runtime/Renderer/Scene/RenderLightingTypes.h"
#include "Runtime/Renderer/Scene/RenderViewTypes.h"
#include "Runtime/Renderer/Scene/ShadowMapConstants.h"

#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{
constexpr float kDefaultShadowDirection[3] = { 0.3f, -1.0f, 0.2f };

void CopyMatrix(float destination[16], const float source[16])
{
	std::memcpy(destination, source, sizeof(float) * 16);
}

void NormalizeDirection(float outDirection[3], const float direction[3])
{
	using namespace DirectX;

	const float lengthSq =
		(direction[0] * direction[0]) +
		(direction[1] * direction[1]) +
		(direction[2] * direction[2]);
	const XMVECTOR vector = lengthSq > 1e-8f
		? XMVectorSet(direction[0], direction[1], direction[2], 0.0f)
		: XMVectorSet(0.0f, -1.0f, 0.0f, 0.0f);
	const XMVECTOR normalized = XMVector3Normalize(vector);
	XMFLOAT3 result{};
	XMStoreFloat3(&result, normalized);
	outDirection[0] = result.x;
	outDirection[1] = result.y;
	outDirection[2] = result.z;
}
} // namespace

void BuildFrameConstants(
	const ExtractedView& view,
	const ExtractedLighting& lighting,
	FrameConstants& outConstants)
{
	outConstants = FrameConstants{};

	CopyMatrix(outConstants.viewMatrix, view.viewMatrix);
	CopyMatrix(outConstants.projectionMatrix, view.projectionMatrix);
	CopyMatrix(outConstants.viewProjectionMatrix, view.viewProjectionMatrix);

	outConstants.cameraPosition[0] = view.cameraPosition[0];
	outConstants.cameraPosition[1] = view.cameraPosition[1];
	outConstants.cameraPosition[2] = view.cameraPosition[2];
	outConstants.cameraPosition[3] = 0.0f;

	outConstants.ambientColor[0] = lighting.ambientColor[0];
	outConstants.ambientColor[1] = lighting.ambientColor[1];
	outConstants.ambientColor[2] = lighting.ambientColor[2];
	outConstants.ambientColor[3] = lighting.ambientIntensity;

	const uint32_t lightCount = static_cast<uint32_t>(
		(std::min)(lighting.lights.size(), static_cast<size_t>(kMaxRenderLights)));
	outConstants.lightCount = lightCount;

	int32_t shadowLightIndex = -1;
	for (uint32_t index = 0; index < lightCount; ++index)
	{
		if (lighting.lights[index].type == RenderLightType::Directional
			&& lighting.lights[index].castShadow)
		{
			shadowLightIndex = static_cast<int32_t>(index);
			break;
		}
	}

	float shadowDirection[3]{};
	NormalizeDirection(shadowDirection, kDefaultShadowDirection);

	for (uint32_t index = 0; index < lightCount; ++index)
	{
		const ExtractedLight& source = lighting.lights[index];
		GpuLight& target = outConstants.lights[index];

		target.positionAndType[0] = source.position[0];
		target.positionAndType[1] = source.position[1];
		target.positionAndType[2] = source.position[2];
		target.positionAndType[3] = static_cast<float>(static_cast<uint32_t>(source.type));

		float normalizedDirection[3]{};
		NormalizeDirection(normalizedDirection, source.direction);
		target.directionAndRange[0] = normalizedDirection[0];
		target.directionAndRange[1] = normalizedDirection[1];
		target.directionAndRange[2] = normalizedDirection[2];
		target.directionAndRange[3] = (std::max)(source.range, 0.001f);

		target.colorAndIntensity[0] = source.color[0];
		target.colorAndIntensity[1] = source.color[1];
		target.colorAndIntensity[2] = source.color[2];
		target.colorAndIntensity[3] = (std::max)(source.intensity, 0.0f);

		const float innerDegrees = std::clamp(source.innerConeAngleDegrees, 0.0f, 89.9f);
		const float outerDegrees = std::clamp(source.outerConeAngleDegrees, innerDegrees, 89.9f);
		target.spotAndShadow[0] = std::cos(DirectX::XMConvertToRadians(innerDegrees));
		target.spotAndShadow[1] = std::cos(DirectX::XMConvertToRadians(outerDegrees));
		target.spotAndShadow[2] = (static_cast<int32_t>(index) == shadowLightIndex) ? 0.0f : -1.0f;
		target.spotAndShadow[3] = 0.0f;

		if (static_cast<int32_t>(index) == shadowLightIndex)
		{
			shadowDirection[0] = normalizedDirection[0];
			shadowDirection[1] = normalizedDirection[1];
			shadowDirection[2] = normalizedDirection[2];
		}
	}

	using namespace DirectX;

	const XMVECTOR lightDirection = XMVector3Normalize(XMVectorSet(
		shadowDirection[0],
		shadowDirection[1],
		shadowDirection[2],
		0.0f));
	const XMVECTOR sceneCenter = XMVectorSet(0.0f, kShadowSceneCenterY, 0.0f, 1.0f);
	const XMVECTOR eye = XMVectorSubtract(
		sceneCenter,
		XMVectorScale(lightDirection, kShadowSceneRadius * 2.0f));
	const float directionY = XMVectorGetY(lightDirection);
	const XMVECTOR up = std::fabs(directionY) > 0.99f
		? XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)
		: XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
	const XMMATRIX lightView = XMMatrixLookToLH(eye, lightDirection, up);
	const float orthoSize = kShadowSceneRadius * 2.0f;
	const XMMATRIX lightProjection = XMMatrixOrthographicLH(
		orthoSize,
		orthoSize,
		kShadowSceneRadius * 0.5f,
		kShadowSceneRadius * 4.0f);
	const XMMATRIX lightViewProjection = XMMatrixMultiply(lightView, lightProjection);
	Aether::Math::StoreMatrixForHlsl(outConstants.lightViewProjection, lightViewProjection);

	outConstants.shadowParams[0] = kShadowDepthBias;
	outConstants.shadowParams[1] = 1.0f / static_cast<float>(kShadowMapSize);
	outConstants.shadowParams[2] = static_cast<float>(kShadowMapSize);
	outConstants.shadowParams[3] = 0.0f;
}

void BuildObjectConstants(const float worldMatrix[16], ObjectConstants& outConstants)
{
	CopyMatrix(outConstants.worldMatrix, worldMatrix);

	const DirectX::XMMATRIX world = Aether::Math::LoadMatrixFromHlsl(worldMatrix);
	const DirectX::XMMATRIX worldInverseTranspose = Aether::Math::InverseTranspose(world);
	Aether::Math::StoreMatrixForHlsl(outConstants.worldInverseTranspose, worldInverseTranspose);
}
