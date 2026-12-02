#include "Runtime/Engine/Launch/EngineLoop.h"
#include "Runtime/Core/Log/Log.h"
#include "Runtime/Core/Log/LogMacros.h"
#include "Runtime/Core/Log/Result.h"
#include "Runtime/Physics/PhysicsLibrary.h"
#include "Runtime/Engine/Launch/DebugStartupTests.h"
#include "Runtime/Engine/Launch/RuntimePaths.h"
#include "Runtime/Engine/Launch/RuntimeSubsystemSetup.h"

#include <shellapi.h>

#include <string_view>

namespace
{
enum class StartupTestsChoice
{
	Default,
	Run,
	Skip,
};

// Later flags win, so "-skip-tests -run-tests" runs and the reverse skips.
[[nodiscard]] StartupTestsChoice ResolveStartupTestsChoice()
{
	int argc = 0;
	wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
	if (argv == nullptr)
	{
		return StartupTestsChoice::Default;
	}

	StartupTestsChoice choice = StartupTestsChoice::Default;
	for (int index = 1; index < argc; ++index)
	{
		const std::wstring_view argument(argv[index]);
		if (argument == L"-run-tests")
		{
			choice = StartupTestsChoice::Run;
		}
		else if (argument == L"-skip-tests")
		{
			choice = StartupTestsChoice::Skip;
		}
	}

	LocalFree(argv);
	return choice;
}

[[nodiscard]] bool ShouldRunStartupTests(StartupTestsChoice choice)
{
	switch (choice)
	{
	case StartupTestsChoice::Run:
		return true;
	case StartupTestsChoice::Skip:
		return false;
	default:
#ifdef _DEBUG
		return true;
#else
		return false;
#endif
	}
}
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE /*hPrevInstance*/, LPSTR /*lpCmdLine*/, int /*nCmdShow*/)
{
	Logger::Instance().Initialize(ResolveEngineLogPath().string());

	if (auto physicsResult = InitializePhysicsLibrary(); !physicsResult)
	{
		LogResult(physicsResult, LogCategory::Physics);
		return -1;
	}

	const StartupTestsChoice startupTests = StartupTestsChoice::Skip;
	if (ShouldRunStartupTests(startupTests))
	{
		if (startupTests == StartupTestsChoice::Run)
		{
			LOG_INFO(LogCategory::Core, "Startup tests enabled (-run-tests)");
		}

		if (auto testResult = RunDebugStartupTests(ResolveCompiledShaderRoot(), ResolveAssetsDirectory()); !testResult)
		{
			LogResult(testResult, LogCategory::Core);
			ShutdownPhysicsLibrary();
			return -1;
		}
	}
	else if (startupTests == StartupTestsChoice::Skip)
	{
		LOG_INFO(LogCategory::Core, "Startup tests skipped (-skip-tests)");
	}

	EngineLoopConfig config{};
	config.hInstance = hInstance;
	config.shaderRoot = ResolveShaderRoot();
	config.compiledShaderRoot = ResolveCompiledShaderRoot();
	config.assetsRoot = ResolveAssetsDirectory();
	config.scenePath = config.assetsRoot / "Scenes" / "PhysicsDrop.json";
	config.dx12DebugConfigPath = ResolveDx12DebugConfigPath();

	SubsystemRegistry registry;
	RegisterRuntimeSubsystems(registry, config);

	EngineLoop loop(std::move(config), std::move(registry));
	if (auto initResult = loop.Initialize(); !initResult)
	{
		LogResult(initResult, LogCategory::Core);
		ShutdownPhysicsLibrary();
		return -1;
	}

	const int exitCode = loop.Run();
	ShutdownPhysicsLibrary();
	return exitCode;
}
