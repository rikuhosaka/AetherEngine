#pragma once

#include "Editor/UI/WorldSelectionServices.h"
#include "Runtime/Engine/Application/Subsystem/ISubsystem.h"

class EditorUiSubsystem final : public ISubsystem
{
public:
	[[nodiscard]] const char* GetName() const override { return "EditorUi"; }

	[[nodiscard]] std::span<const char* const> GetDependencies() const override;

	[[nodiscard]] SubsystemTickGroup GetTickGroup() const override { return SubsystemTickGroup::EditorUi; }
	[[nodiscard]] bool WantsTick() const override { return true; }

	[[nodiscard]] WorldSelectionServices& GetSelection() noexcept { return m_selection; }
	[[nodiscard]] const WorldSelectionServices& GetSelection() const noexcept { return m_selection; }

	// 0 は無視し、直前のパネルサイズを残す。
	void SetViewportSize(uint32_t width, uint32_t height) noexcept;
	[[nodiscard]] uint32_t GetViewportWidth() const noexcept { return m_viewportWidth; }
	[[nodiscard]] uint32_t GetViewportHeight() const noexcept { return m_viewportHeight; }

	// 画像上で始まった右ドラッグの間だけ真。UiPresent がこの間のマウス捕獲を外す。
	void SetViewportLooking(bool looking) noexcept { m_viewportLooking = looking; }
	[[nodiscard]] bool IsViewportLooking() const noexcept { return m_viewportLooking; }

	Result<void> Initialize(SubsystemContext& ctx) override;
	void Tick(SubsystemContext& ctx, float deltaSeconds) override;
	void Shutdown(SubsystemContext& ctx) override;

private:
	WorldSelectionServices m_selection{};
	uint32_t m_viewportWidth = 0;
	uint32_t m_viewportHeight = 0;
	bool m_viewportLooking = false;
};

std::unique_ptr<ISubsystem> CreateEditorUiSubsystem();
