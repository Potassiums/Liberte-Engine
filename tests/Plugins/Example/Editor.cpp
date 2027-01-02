#include "Buoys.h"
#include "Editor/PluginApi/EditorPlugin.h"
#include "Engine/PluginApi/PluginExport.h"
#include "Engine/Render/Components.h"
#include "Engine/World/Transform.h"
#include "Window.h"

#include <format>
#include <utility>

namespace Buoys
{

using namespace Engine::Editor;

struct RowArguments
{
	int Count = 3;
	float Distance = 2;
	EntityId Parent;
};
void Describe(StructBuilder<RowArguments>& type)
{
	type.Name("RowArguments");
	type.Field("Count", &RowArguments::Count, {.Min = 1, .Max = 100});
	type.Field("Distance", &RowArguments::Distance, {.Unit = "m"});
	type.Field("Parent", &RowArguments::Parent, {.Note = "Null: at the top"});
}

// The buoys of the scene, and what the chosen one is like.
class BuoysPanel final : public EditorPanel
{
public:
	// The ring of cones: a double-click on it places one.
	bool CanOpen(const AssetEntry& asset) const override
	{
		return asset.Kind == "Prefab" && asset.Provider == "example.buoys/Cones";
	}
	void Open(AssetId ring) override { m_Ring = ring; }
	void Draw(PanelView& view) override
	{
		if (const AssetId ring = std::exchange(m_Ring, {}))
			view.Run("Prefab.Place", Json::MakeObject({{"Prefab", ring.ToText()}}));
		const WorldView& scene = view.Host().Scene();
		std::vector<Entity> buoys;
		std::optional<size_t> chosen; // Which of them it is changes when others come and go.
		for (const Entity entity : scene.InOrder())
			if (scene.TryGet<Buoy>(entity))
			{
				if (scene.IdOf(entity) == m_Chosen)
					chosen = buoys.size();
				buoys.push_back(entity);
			}
		if (view.Button("PlaceRow", "Place Row", {.Icon = ViewIcon::Plus, .IsEnabled = !view.IsPlaying()}))
			view.Run("example.buoys/PlaceRow");
		if (buoys.empty())
			return view.Nothing(ViewIcon::Drop, "No buoys");

		const auto entry = [&](size_t index) -> ViewEntry
		{
			const Transform* place = scene.TryGet<Transform>(buoys[index]);
			return {.Label = scene.NameOf(buoys[index]),
				.Remark = place ? std::format("{:.1f} m", place->Position.y) : "",
				.Icon = ViewIcon::Drop};
		};
		if (view.List("Buoys", buoys.size(), entry, chosen, 8))
			m_Chosen = scene.IdOf(buoys[*chosen]);
		if (!chosen)
			return;

		view.SideBySide(2);
		view.Number("Lift", "Height", m_Lift, {.Low = -10, .High = 10, .Unit = "m"});
		if (view.Button("Raise", "Raise", {.Icon = ViewIcon::Up, .IsEnabled = !view.IsPlaying()}))
			view.Run("example.buoys/Raise", Json::MakeObject({{"Which", m_Chosen.ToText()}, {"Height", m_Lift}}));
		if (!view.Section("Buoy", scene.NameOf(buoys[*chosen]), ViewIcon::Drop))
			return;
		Buoy buoy = *scene.TryGet<Buoy>(buoys[*chosen]);
		if (const ViewFields edit = view.Fields("Fields", buoy, !view.IsPlaying()))
			view.Run("Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({m_Chosen.ToText()})},
										  {"Component", "example.buoys/Buoy"}, {"Values", edit.Values}}));
	}

private:
	EntityId m_Chosen;
	AssetId m_Ring; // That somebody wants to have placed.
	float m_Lift = 1;
};

class BuoysEditor final : public EditorPlugin
{
public:
	Result<void> Register(EditorRegistrar& registrar) override
	{
		if (const Result<void> good = registrar.AddEdit<RowArguments>(
				{"PlaceRow", "Row of buoys", "Places buoys in a row and returns their ids as Entities."}, PlaceRow);
			!good)
			return good;
		if (const Result<void> good =
				registrar.AddQuery<NoArguments>({"Count", "Count the buoys", "How many buoys the scene has, as Count."},
					[this](const NoArguments&) { return Count(); });
			!good)
			return good;
		if (const Result<void> good = registrar.AddAction<NoArguments>(
				{"PlaceTwice", "Two rows of buoys", "Places two rows as one step, by the editor's own commands."},
				[this](const NoArguments&) { return PlaceTwice(); });
			!good)
			return good;
		if (const Result<void> good = registrar.AddEdit<Lift>(
				{"Raise", "Raise a buoy", "Moves a buoy up by Height, or down if that is below 0."}, Raise);
			!good)
			return good;
		if (const Result<void> good = registrar.AddPanel(
				{"Buoys", "Buoys", "The buoys of the scene", ViewIcon::Drop}, std::make_unique<BuoysPanel>());
			!good)
			return good;
		return AddToWindow(registrar);
	}
	Result<void> Start(EditorHost& host) override
	{
		m_Host = &host;
		host.RunTask(
			"Sum",
			[this](std::stop_token)
			{
				for (int i = 1; i <= 100; i++)
					m_Sum += i;
			},
			[this] { m_Host->Log(PluginHost::Level::Info, std::format("the sum is {}", m_Sum)); });
		return {};
	}

private:
	static Result<Json> PlaceRow(EditAccess& edit, const RowArguments& arguments)
	{
		Entity parent = Entity::None;
		if (arguments.Parent)
		{
			const Result<Entity> found = edit.Find(arguments.Parent);
			if (!found)
				return found.GetError();
			parent = *found;
		}
		Json ids = Json::MakeArray();
		for (int i = 0; i < arguments.Count; i++)
		{
			const Result<Entity> entity = edit.Create(std::format("Buoy {}", i + 1), parent);
			if (!entity)
				return entity.GetError();
			const vec3 place(static_cast<float>(i) * arguments.Distance, 0, 0);
			for (const Result<void>& good : {edit.Set(*entity, Transform{.Position = place}), edit.Set(*entity, Buoy{}),
					 edit.Set(*entity, MeshRenderer{.Mesh = ProvidedId("example.buoys", "Cones", "Mesh", "4")})})
				if (!good)
					return good.GetError();
			ids.Append(edit.Scene().IdOf(*entity).ToText());
		}
		return Json::MakeObject({{"Entities", std::move(ids)}});
	}
	static Result<Json> Raise(EditAccess& edit, const Lift& lift)
	{
		const Result<Entity> which = edit.Find(lift.Which);
		if (!which)
			return which.GetError();
		const Transform* place = edit.Scene().TryGet<Transform>(*which);
		if (!place || !edit.Scene().TryGet<Buoy>(*which))
			return Error{"Which has to be an entity with a Buoy and a Transform"};
		Transform raised = *place;
		raised.Position.y += lift.Height;
		if (const Result<void> good = edit.Set(*which, raised); !good)
			return good.GetError();
		return Json::MakeObject();
	}
	Result<Json> Count() const
	{
		int count = 0;
		m_Host->Scene().Each<Buoy>([&](Entity, const Buoy&) { count++; });
		return Json::MakeObject({{"Count", count}});
	}
	Result<Json> PlaceTwice() const
	{
		if (Result<Json> begun = m_Host->Run("Edit.BeginGroup", Json::MakeObject({{"Label", "Two rows"}})); !begun)
			return begun;
		for (int i = 0; i < 2; i++)
			if (Result<Json> row = m_Host->Run("example.buoys/PlaceRow", Json::MakeObject()); !row)
			{
				static_cast<void>(m_Host->Run("Edit.CancelGroup", Json::MakeObject()));
				return row;
			}
		return m_Host->Run("Edit.EndGroup", Json::MakeObject());
	}

	EditorHost* m_Host = nullptr;
	int m_Sum = 0;
};

} // namespace Buoys

ENGINE_EDITOR_PLUGIN(Buoys::BuoysEditor)
