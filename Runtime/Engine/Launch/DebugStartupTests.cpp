#include "Runtime/Engine/Launch/DebugStartupTests.h"

#include "Runtime/Engine/Application/Test/FixedStepTest.h"
#include "Runtime/AssetSystem/Test/AssetCacheTest.h"
#include "Runtime/Engine/Application/Test/SubsystemOrderTest.h"
#include "Runtime/AssetSystem/Test/FbxModelFileLoaderTest.h"
#include "Runtime/AssetSystem/Test/EnvironmentCubeLoaderTest.h"
#include "Runtime/AssetSystem/Test/GltfModelFileLoaderTest.h"
#include "Runtime/Engine/EngineInstance/RendererDebugTests.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"
#include "Runtime/Engine/SceneDocument/SceneDocumentTest.h"
#include "Runtime/Engine/EngineInstance/Test/EntityPhysicsTest.h"
#include "Runtime/Physics/Test/PhysicsLibraryTest.h"
#include "Runtime/Physics/Test/PhysicsWorldTest.h"
#include "Runtime/Engine/EngineInstance/Test/CameraViewBuildTest.h"
#include "Runtime/Engine/EngineInstance/Test/EngineSessionTest.h"
#include "Runtime/Engine/World/Test/WorldTest.h"
#include "Runtime/Engine/SceneDocument/SceneCaptureTest.h"
#include "Runtime/Engine/SceneDocument/ServiceLifetimeTest.h"
#include "Runtime/Engine/EngineInstance/Test/WorldExtractTest.h"

#include <cmath>
#include <string>

namespace
{
[[nodiscard]] bool RoundTripNearlyEqual(float left, float right)
{
	return std::fabs(left - right) <= 0.0001f;
}

[[nodiscard]] SceneDocument MakeRoundTripScene()
{
	SceneDocument document{};

	WorldDocumentEntity sphereWorld{};
	sphereWorld.id = 1;
	sphereWorld.name = "Sphere";
	SceneEntity sphere{};
	sphere.id = 1;
	sphere.transform.position = { 0.0f, 4.0f, 0.0f };
	sphere.mesh = "builtin:sphere";
	sphere.tint[0] = 0.90f;
	sphere.tint[1] = 0.35f;
	sphere.tint[2] = 0.12f;
	sphere.tint[3] = 1.0f;
	SceneRigidBody sphereBody{};
	sphereBody.motion = PhysicsMotion::Dynamic;
	sphereBody.friction = 0.2f;
	sphereBody.shape.type = PhysicsShapeType::Sphere;
	sphereBody.shape.radius = 0.5f;
	sphere.body = sphereBody;
	SceneCamera sphereCamera{};
	sphereCamera.fovYDegrees = 50.0f;
	sphereCamera.nearPlane = 0.2f;
	sphereCamera.farPlane = 500.0f;
	sphere.camera = sphereCamera;
	SceneLight sphereLight{};
	sphereLight.type = LightType::Spot;
	sphereLight.color[0] = 0.1f;
	sphereLight.color[1] = 0.2f;
	sphereLight.color[2] = 0.3f;
	sphereLight.intensity = 2.0f;
	sphereLight.range = 18.0f;
	sphereLight.innerConeAngleDegrees = 12.0f;
	sphereLight.outerConeAngleDegrees = 28.0f;
	sphereLight.castShadow = false;
	sphere.light = sphereLight;

	WorldDocumentEntity hullWorld{};
	hullWorld.id = 2;
	hullWorld.name = "Hull";
	SceneEntity hull{};
	hull.id = 2;
	hull.mesh = "builtin:hull";
	SceneRigidBody hullBody{};
	hullBody.motion = PhysicsMotion::Dynamic;
	hullBody.shape.type = PhysicsShapeType::ConvexHull;
	hullBody.shape.mesh = "builtin:hull";
	hullBody.shape.points = {
		{ 0.0f, 0.0f, 0.0f },
		{ 1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f },
	};
	hull.body = hullBody;

	WorldDocumentEntity lampWorld{};
	lampWorld.id = 3;
	lampWorld.name = "Lamp";
	lampWorld.hasRenderable = false;
	SceneEntity lamp{};
	lamp.id = 3;
	lamp.transform.position = { 2.0f, 5.0f, -1.0f };
	SceneLight lampLight{};
	lampLight.type = LightType::Point;
	lampLight.color[0] = 1.0f;
	lampLight.color[1] = 0.8f;
	lampLight.color[2] = 0.4f;
	lampLight.intensity = 3.5f;
	lampLight.range = 14.0f;
	lampLight.castShadow = false;
	lamp.light = lampLight;

	document.world.push_back(sphereWorld);
	document.world.push_back(hullWorld);
	document.world.push_back(lampWorld);
	document.entities.push_back(sphere);
	document.entities.push_back(hull);
	document.entities.push_back(lamp);
	return document;
}

[[nodiscard]] Result<void> RunSceneDocumentRoundTrip()
{
	const SceneDocument source = MakeRoundTripScene();
	const Result<std::string> written = WriteSceneDocument(source);
	const Result<SceneDocument> readBack = written
		? ReadSceneDocument(written.value)
		: MakeFail<SceneDocument>(written.error.code, written.error.message);
	const Result<std::string> writtenAgain = readBack
		? WriteSceneDocument(readBack.value)
		: MakeFail<std::string>(readBack.error.code, readBack.error.message);
	const Result<SceneDocument> readAgain = writtenAgain
		? ReadSceneDocument(writtenAgain.value)
		: MakeFail<SceneDocument>(writtenAgain.error.code, writtenAgain.error.message);
	const bool hullKept = readAgain && readAgain.value.entities.size() == 3
		&& readAgain.value.entities[1].body.has_value()
		&& readAgain.value.entities[1].body->shape.mesh == "builtin:hull"
		&& readAgain.value.entities[1].body->shape.points.empty()
		&& readAgain.value.entities[1].mesh == "builtin:hull"
		&& RoundTripNearlyEqual(readAgain.value.entities[0].tint[0], 0.90f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].transform.position.y, 4.0f)
		&& readAgain.value.entities[0].camera.has_value()
		&& RoundTripNearlyEqual(readAgain.value.entities[0].camera->fovYDegrees, 50.0f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].camera->nearPlane, 0.2f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].camera->farPlane, 500.0f)
		&& readAgain.value.entities[0].light.has_value()
		&& readAgain.value.entities[0].light->type == LightType::Spot
		&& RoundTripNearlyEqual(readAgain.value.entities[0].light->intensity, 2.0f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].light->color[2], 0.3f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].light->range, 18.0f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].light->innerConeAngleDegrees, 12.0f)
		&& RoundTripNearlyEqual(readAgain.value.entities[0].light->outerConeAngleDegrees, 28.0f)
		&& !readAgain.value.entities[1].camera.has_value()
		&& !readAgain.value.entities[1].light.has_value()
		&& !readAgain.value.world[2].hasRenderable
		&& readAgain.value.entities[2].mesh.empty()
		&& readAgain.value.entities[2].light.has_value()
		&& readAgain.value.entities[2].light->type == LightType::Point
		&& RoundTripNearlyEqual(readAgain.value.entities[2].light->range, 14.0f);
	if (!written || !readBack || !writtenAgain || !readAgain || !hullKept)
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document JSON should round-trip mesh keys, tint, and hull asset ids");
	}

	return MakeOk();
}
} // namespace

Result<void> RunDebugStartupTests(
	const std::filesystem::path& compiledShaderRoot,
	const std::filesystem::path& assetsRoot)
{
	if (auto result = RunRendererDebugTests(compiledShaderRoot, assetsRoot); !result)
	{
		return result;
	}

	if (auto result = RunFbxModelFileLoaderTests(assetsRoot); !result)
	{
		return result;
	}

	if (auto result = RunEnvironmentCubeLoaderTests(assetsRoot); !result)
	{
		return result;
	}

	if (auto result = RunGltfModelFileLoaderTests(); !result)
	{
		return result;
	}

	if (auto result = RunWorldTests(); !result)
	{
		return result;
	}

	if (auto result = RunEngineSessionTests(); !result)
	{
		return result;
	}

	if (auto result = RunCameraViewBuildTests(); !result)
	{
		return result;
	}

	if (auto result = RunPhysicsLibraryTests(); !result)
	{
		return result;
	}

	if (auto result = RunPhysicsWorldTests(); !result)
	{
		return result;
	}

	if (auto result = RunEntityPhysicsTests(); !result)
	{
		return result;
	}

	if (auto result = RunWorldExtractTests(); !result)
	{
		return result;
	}

	if (auto result = RunSceneCaptureTests(); !result)
	{
		return result;
	}

	if (auto result = RunServiceLifetimeTests(); !result)
	{
		return result;
	}

	if (auto result = RunAssetCacheTests(assetsRoot); !result)
	{
		return result;
	}

	if (auto result = RunSceneDocumentLoadTests(assetsRoot); !result)
	{
		return result;
	}

	if (auto result = RunSceneDocumentRoundTrip(); !result)
	{
		return result;
	}

	if (auto result = RunFixedStepTests(); !result)
	{
		return result;
	}

	if (auto result = RunSubsystemOrderTests(); !result)
	{
		return result;
	}

	return MakeOk();
}
