#pragma once

#include "Runtime/Core/Log/Result.h"
#include "Runtime/Engine/SceneDocument/SceneDocument.h"
#include "Runtime/Engine/World/World.h"
#include "ThirdParty/nlohmann/json.hpp"

#include <string_view>

// 責任: 任意コンポーネント1種類の、文書と World の往復を持つ。
// 役割: JSON のキー、SceneEntity の欄、実行時コンポーネントを、付いているときだけ読み書きする。
//       Transform、メッシュ、モデルはエンティティの種類を決めるので、ここには登録しない。
// 所有: 登録リストが値で持つ。関数ポインタは借りる。
struct SceneComponentRoundTrip
{
	std::string_view key{};
	Result<void> (*read)(SceneEntity& entity, const nlohmann::json& value) = nullptr;
	void (*write)(nlohmann::json& item, const SceneEntity& entity) = nullptr;
	bool (*instantiate)(World& world, EntityId entity, const SceneEntity& sceneEntity) = nullptr;
	void (*capture)(SceneEntity& entity, const World& world, EntityId entityId) = nullptr;
};

// 同じ key は一度だけ登録する。二度目と、関数が欠けている登録は false。
[[nodiscard]] bool RegisterSceneComponentRoundTrip(const SceneComponentRoundTrip& roundTrip);

// 剛体、カメラ、ライトをこの順で一度だけ登録する。
void RegisterDefaultSceneComponentRoundTrips();

[[nodiscard]] Result<void> ReadSceneComponents(SceneEntity& entity, const nlohmann::json& object);
void WriteSceneComponents(nlohmann::json& item, const SceneEntity& entity);
[[nodiscard]] bool InstantiateSceneComponents(World& world, EntityId entity, const SceneEntity& sceneEntity);
void CaptureSceneComponents(SceneEntity& entity, const World& world, EntityId entityId);
