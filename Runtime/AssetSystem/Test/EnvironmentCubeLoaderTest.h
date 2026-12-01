#pragma once

#include "Runtime/Core/Log/Result.h"

#include <filesystem>

[[nodiscard]] Result<void> RunEnvironmentCubeLoaderTests(const std::filesystem::path& assetsRoot);
