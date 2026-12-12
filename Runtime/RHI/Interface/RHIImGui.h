#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/RHI/Common/RHIDescriptor.h"

#include <memory>

class RHICommandList;
class RHICommandQueue;

struct RHIImGuiDesc
{
	HWND hwnd = nullptr;
	RHICommandQueue* commandQueue = nullptr;
	uint32_t framesInFlight = 3;
};

// GPU ハンドルの ptr が ImGui::Image に渡す ImTextureID。
struct RHIImGuiSrv
{
	CpuDescHandle cpu{};
	GpuDescHandle gpu{};
};

// Destroy this before the device and command queue it was created from.
class RHIImGui
{
public:
	virtual ~RHIImGui() = default;

	virtual void NewFrame() = 0;
	virtual void Render() = 0;
	virtual void Draw(RHICommandList* commandList) = 0;
	virtual void Shutdown() = 0;

	// ImGui のシェーダ可視ヒープから SRV を 1 つ取る。失敗時は false。
	virtual bool AllocateSrv(RHIImGuiSrv& outSrv) = 0;
	// 飛行中のフレームがサンプルし終わるまで、スロットをプールへ戻さない。
	virtual void ReleaseSrv(const RHIImGuiSrv& srv) = 0;

	// Returns true when the message is consumed and result should be returned from the window procedure.
	virtual bool HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam, LRESULT& result) = 0;

	[[nodiscard]] virtual bool WantCaptureMouse() const = 0;
	[[nodiscard]] virtual bool WantCaptureKeyboard() const = 0;
};
