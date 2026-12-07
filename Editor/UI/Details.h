#pragma once

#include "Runtime/Engine/World/World.h"

#include <memory>
#include <typeindex>
#include <type_traits>

struct SceneDocument;
struct WorldSelectionServices;

// 責任: Details が1つのコンポーネントを描くときに渡す選択と編集可否。
// 役割: ドロワーは付いているコンポーネントを World から読み、文書が要るときは document を読む。
// 所有: DrawDetails がスタックに作る。ポインタは借りる。
struct DetailsDrawContext
{
	World* world = nullptr;
	EntityId entity{};
	const SceneDocument* document = nullptr;
	bool editable = false;
};

// 責任: 1種類のコンポーネントを Details に描く。
// 役割: 付いているときだけ描く。Transform は対象にしない。
// 所有: 登録リストが unique_ptr で持つ。
class DetailsDrawer
{
public:
	virtual ~DetailsDrawer() = default;

	[[nodiscard]] virtual bool Has(const World& world, EntityId entity) const = 0;
	virtual void Draw(const DetailsDrawContext& context) const = 0;
};

template<typename T>
class TypedDetailsDrawer final : public DetailsDrawer
{
public:
	using DrawFn = void (*)(T&, const DetailsDrawContext&);

	explicit TypedDetailsDrawer(DrawFn draw)
		: m_draw(draw)
	{
	}

	[[nodiscard]] bool Has(const World& world, EntityId entity) const override
	{
		return world.Get<T>(entity) != nullptr;
	}

	void Draw(const DetailsDrawContext& context) const override
	{
		if (m_draw == nullptr || context.world == nullptr)
		{
			return;
		}

		if (T* component = context.world->Get<T>(context.entity))
		{
			m_draw(*component, context);
		}
	}

private:
	DrawFn m_draw = nullptr;
};

[[nodiscard]] bool AddDetailsDrawer(std::type_index type, std::unique_ptr<DetailsDrawer> drawer);

// 同じ T は一度だけ登録する。二度目は false。TransformComponent は DrawDetails が直接描く。
template<typename T>
[[nodiscard]] bool RegisterDetailsDrawer(void (*draw)(T&, const DetailsDrawContext&))
{
	static_assert(std::is_base_of_v<Component, T>);
	static_assert(!std::is_same_v<T, TransformComponent>);
	if (draw == nullptr)
	{
		return false;
	}

	return AddDetailsDrawer(typeid(T), std::make_unique<TypedDetailsDrawer<T>>(draw));
}

// Light、Camera、RigidBody、Renderable をこの順で一度だけ登録する。
void RegisterDefaultDetailsDrawers();

void DrawDetails(
	World* world,
	WorldSelectionServices* selection,
	const SceneDocument* document,
	bool editable);
