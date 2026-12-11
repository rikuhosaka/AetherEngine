#include "Runtime/Engine/EngineInstance/Subsystem/SceneDocumentSubsystem.h"

#include "Runtime/Engine/Application/Subsystem/SubsystemContext.h"
#include "Runtime/Engine/Application/Subsystem/SubsystemRegistry.h"
#include "Runtime/Engine/EngineInstance/Subsystem/Engine.h"
#include "Runtime/Engine/SceneDocument/SceneAssetLoader.h"
#include "Runtime/Engine/SceneDocument/SceneCapture.h"
#include "Runtime/Engine/SceneDocument/SceneComponentRoundTrip.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"

#include <filesystem>
#include <fstream>
#include <utility>

namespace
{
constexpr const char* kDependencies[] = { "Engine" };
} // namespace

SceneDocumentSubsystem::SceneDocumentSubsystem(
	std::filesystem::path assetsRoot,
	std::filesystem::path scenePath)
	: m_assetsRoot(std::move(assetsRoot))
	, m_scenePath(std::move(scenePath))
{
}

std::unique_ptr<ISubsystem> CreateSceneDocumentSubsystem(
	std::filesystem::path assetsRoot,
	std::filesystem::path scenePath)
{
	return std::make_unique<SceneDocumentSubsystem>(std::move(assetsRoot), std::move(scenePath));
}

std::span<const char* const> SceneDocumentSubsystem::GetDependencies() const
{
	return kDependencies;
}

Result<void> SceneDocumentSubsystem::Initialize(SubsystemContext& /*ctx*/)
{
	Engine* engine = SubsystemRegistry::FindCurrent<Engine>();
	if (engine == nullptr)
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"SceneDocumentSubsystem requires Engine");
	}

	m_content = &engine->GetSceneContent();
	m_content->loader = this;
	RegisterDefaultSceneComponentRoundTrips();
	return MakeOk();
}

void SceneDocumentSubsystem::Tick(SubsystemContext& /*ctx*/, float /*deltaSeconds*/)
{
	Publish(m_editorServices);
}

Result<void> SceneDocumentSubsystem::Load(World& /*world*/, SubsystemContext& /*ctx*/)
{
	return ReadScene(m_scenePath);
}

Result<void> SceneDocumentSubsystem::ReadScene(const std::filesystem::path& scenePath)
{
	if (m_assetsRoot.empty())
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"SceneDocumentSubsystem requires an assets root");
	}

	if (scenePath.empty())
	{
		return FailInternal(LogCategory::Core, ErrorCode::InvalidArgument,
			"SceneDocumentSubsystem requires a scene path");
	}

	Result<SceneDocument> document = LoadSceneDocument(scenePath);
	if (!document)
	{
		return MakeFail(document.error.code, document.error.message);
	}

	Result<void> assetsLoaded = m_assetCache.LoadDirectory(m_assetsRoot);
	if (!assetsLoaded)
	{
		return MakeFail(assetsLoaded.error.code, assetsLoaded.error.message);
	}

	Result<void> collision = ApplyMeshCollision(document.value, m_assetCache);
	if (!collision)
	{
		return MakeFail(collision.error.code, collision.error.message);
	}

	m_pending = std::move(document.value);
	m_pendingPath = scenePath;
	m_hasPending = true;
	return MakeOk();
}

void SceneDocumentSubsystem::CommitPending()
{
	if (!m_hasPending)
	{
		return;
	}

	SetPath(std::move(m_pendingPath));
	SetDocument(std::move(m_pending));
	m_pending = {};
	m_pendingPath.clear();
	m_hasPending = false;
	Publish(m_editorServices);
}

void SceneDocumentSubsystem::DiscardPending()
{
	m_pending = {};
	m_pendingPath.clear();
	m_hasPending = false;
}

void SceneDocumentSubsystem::Shutdown(SubsystemContext& /*ctx*/)
{
	if (m_content != nullptr)
	{
		m_content->loader = nullptr;
		m_content->loaded = false;
		m_content = nullptr;
	}

	DiscardPending();
	m_editorServices = {};
	m_hasDocument = false;
}

void SceneDocumentSubsystem::SetDocument(SceneDocument document)
{
	m_document = std::move(document);
	m_hasDocument = true;
}

const SceneDocument* SceneDocumentSubsystem::GetPublishedDocument() const
{
	return m_hasDocument ? &m_document : nullptr;
}

Result<void> SceneDocumentSubsystem::Save(const World& world)
{
	if (!m_hasDocument || m_path.empty())
	{
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::InvalidArgument,
			"Scene document is not open");
	}

	Result<SceneDocument> captured = CaptureScene(world, m_document);
	if (!captured)
	{
		return MakeFail(captured.error.code, captured.error.message);
	}

	const Result<std::string> text = WriteSceneDocument(captured.value);
	if (!text)
	{
		return MakeFail(text.error.code, text.error.message);
	}

	const std::filesystem::path temporary = std::filesystem::path(m_path.native() + L".tmp");
	const std::filesystem::path backup = std::filesystem::path(m_path.native() + L".bak");
	{
		std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
		if (!file)
		{
			return FailRuntime(
				LogCategory::ECS,
				ErrorCode::RuntimeError,
				"Scene document file could not be written");
		}

		file.write(text.value.data(), static_cast<std::streamsize>(text.value.size()));
		file.flush();
		if (!file)
		{
			file.close();
			std::error_code removeError;
			std::filesystem::remove(temporary, removeError);
			return FailRuntime(
				LogCategory::ECS,
				ErrorCode::RuntimeError,
				"Scene document file could not be written");
		}
	}

	std::error_code error;
	const bool hadFile = std::filesystem::exists(m_path, error);
	if (hadFile)
	{
		std::filesystem::remove(backup, error);
		std::filesystem::rename(m_path, backup, error);
		if (error)
		{
			std::filesystem::remove(temporary, error);
			return FailRuntime(
				LogCategory::ECS,
				ErrorCode::RuntimeError,
				"Scene document file could not be written");
		}
	}

	std::filesystem::rename(temporary, m_path, error);
	if (error)
	{
		if (hadFile)
		{
			std::error_code restoreError;
			std::filesystem::rename(backup, m_path, restoreError);
		}
		std::filesystem::remove(temporary, error);
		return FailRuntime(
			LogCategory::ECS,
			ErrorCode::RuntimeError,
			"Scene document file could not be written");
	}

	if (hadFile)
	{
		std::filesystem::remove(backup, error);
	}

	SetDocument(std::move(captured.value));
	return MakeOk();
}

void SceneDocumentSubsystem::SetPath(std::filesystem::path path)
{
	m_path = std::move(path);
}

const std::filesystem::path& SceneDocumentSubsystem::GetOpenScenePath() const
{
	return m_path.empty() ? m_scenePath : m_path;
}

void SceneDocumentSubsystem::Publish(EditorSceneServices& out) const
{
	if (!m_hasDocument)
	{
		out.document = nullptr;
		out.path.clear();
		return;
	}

	out.document = &m_document;
	out.path = m_path;
}
