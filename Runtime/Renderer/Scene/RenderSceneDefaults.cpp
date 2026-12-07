#include "Runtime/Renderer/Scene/RenderSceneDefaults.h"

#include "Runtime/Core/Math/Camera.h"
#include "Runtime/Core/Math/Matrix.h"
#include "Runtime/Renderer/Scene/RenderLightingTypes.h"
#include "Runtime/Renderer/Scene/RenderViewTypes.h"

#include <DirectXMath.h>
#include <cstring>

void InitDefaultExtractedView(ExtractedView& outView, uint32_t viewportWidth, uint32_t viewportHeight)
{
	using namespace DirectX;

	outView = ExtractedView{};
	outView.viewportWidth = viewportWidth;
	outView.viewportHeight = viewportHeight;

	const XMVECTOR eye = XMVectorSet(0.0f, 2.0f, -5.0f, 0.0f);
	const XMVECTOR focus = XMVectorSet(0.0f, 0.0f, 0.0f, 0.0f);
	const XMVECTOR up = XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);

	const float aspectRatio = viewportHeight > 0
		? static_cast<float>(viewportWidth) / static_cast<float>(viewportHeight)
		: 1.0f;

	const XMMATRIX view = Aether::Math::LookAt(eye, focus, up);
	const XMMATRIX projection = Aether::Math::PerspectiveFovLH(
		XMConvertToRadians(60.0f),
		aspectRatio,
		0.1f,
		2000.0f);
	const XMMATRIX viewProjection = XMMatrixMultiply(view, projection);

	Aether::Math::StoreMatrixForHlsl(outView.viewMatrix, view);
	Aether::Math::StoreMatrixForHlsl(outView.projectionMatrix, projection);
	Aether::Math::StoreMatrixForHlsl(outView.viewProjectionMatrix, viewProjection);

	XMFLOAT3 cameraPosition{};
	XMStoreFloat3(&cameraPosition, eye);
	outView.cameraPosition[0] = cameraPosition.x;
	outView.cameraPosition[1] = cameraPosition.y;
	outView.cameraPosition[2] = cameraPosition.z;
}

void InitDefaultExtractedLighting(ExtractedLighting& outLighting)
{
	outLighting = ExtractedLighting{};
	ExtractedLight mainLight{};
	mainLight.type = RenderLightType::Directional;
	mainLight.direction[0] = 0.3f;
	mainLight.direction[1] = -1.0f;
	mainLight.direction[2] = 0.2f;
	mainLight.color[0] = 1.0f;
	mainLight.color[1] = 0.97f;
	mainLight.color[2] = 0.92f;
	mainLight.intensity = 1.2f;
	mainLight.castShadow = true;
	outLighting.lights.push_back(mainLight);
}
