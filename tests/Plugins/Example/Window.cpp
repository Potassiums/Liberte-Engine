#include "Window.h"

#include "Buoys.h"
#include "Engine/World/Transform.h"

#include <algorithm>
#include <cmath>
#include <format>

namespace Buoys
{

using namespace Engine::Editor;

namespace
{

constexpr vec3 s_Water{0.35f, 0.72f, 0.95f};
constexpr float s_Circle = 6.2831853f;

// How high the water stands in the course of eight seconds.
Image PaintWave(float seconds, uint32_t width, uint32_t height)
{
	Image picture(width, height);
	for (uint32_t x = 0; x < width; x++)
	{
		const float time = 8 * static_cast<float>(x) / static_cast<float>(width);
		const float level = (0.5f - 0.3f * std::sin(s_Circle * time / seconds)) * static_cast<float>(height);
		for (uint32_t y = 0; y < height; y++)
		{
			const float depth = static_cast<float>(y) - level;
			if (depth < 0)
				continue; // Clear.
			const float light = depth < 3 ? 1.0f : 0.55f - 0.3f * depth / static_cast<float>(height);
			for (int channel = 0; channel < 3; channel++)
				picture.At(x, y)[channel] = static_cast<uint8_t>(255 * light * s_Water[channel]);
			picture.At(x, y)[3] = 255;
		}
	}
	return picture;
}

float SecondsOf(AssetView& assets, AssetId wave, float otherwise)
{
	const Result<std::shared_ptr<const Wave>> loaded = wave ? assets.Load<Wave>(wave) : Error{"there is none"};
	return loaded ? (*loaded)->Seconds : otherwise;
}

// Shows one wave. Without one it shows how a new one would be, and the first change makes a file of it.
class WavePanel final : public EditorPanel
{
public:
	void Open(AssetId wave) override
	{
		m_Wave = wave;
		m_Problem.clear();
	}
	void Draw(PanelView& view) override
	{
		AssetView& assets = view.Host().Assets();
		const AssetEntry* const entry = m_Wave ? assets.Find(m_Wave) : nullptr;
		if (!entry)
			m_Wave = AssetId(); // It was deleted, or belongs to another project.
		view.Value("Wave", entry ? entry->Name : "New Wave");
		float seconds = SecondsOf(assets, m_Wave, m_New);
		view.Picture("Shape", PaintWave(seconds, 256, 64), 96);
		const ViewEdit edit =
			view.Number("Seconds", "Length", seconds, {.Low = 0.1, .High = 60, .Step = 0.02, .Unit = "s"});
		if (edit && m_Wave)
			view.Run("Asset.Set", Json::MakeObject({{"Asset", m_Wave.ToText()},
									  {"Values", Json::MakeObject({{"Seconds", static_cast<double>(seconds)}})}}));
		else if (edit)
			m_New = seconds;
		if (edit.IsDone && !edit.IsTakenBack && !m_Wave)
			Make(view.Host());
		if (!m_Problem.empty())
			view.Text(m_Problem, TextTone::Warning);
	}

private:
	void Make(EditorHost& host)
	{
		const std::vector<const AssetEntry*> all = host.Assets().All();
		std::string path = "Wave.wave";
		const auto isTaken = [&]
		{ return std::ranges::any_of(all, [&](const AssetEntry* entry) { return entry->Path == path; }); };
		for (int number = 2; isTaken(); number++)
			path = std::format("Wave {}.wave", number);
		const Result<Json> made = host.Run("Asset.Create",
			Json::MakeObject(
				{{"Path", path}, {"Values", Json::MakeObject({{"Seconds", static_cast<double>(m_New)}})}}));
		m_Problem = made ? "" : made.GetError().Describe();
		if (!made)
			return;
		if (const std::optional<AssetId> id = AssetId::Parse(made->Find("Asset")->AsString()))
			m_Wave = *id;
		m_New = Wave().Seconds;
	}

	AssetId m_Wave;
	float m_New = Wave().Seconds; // While there is no file.
	std::string m_Problem;        // Why none could be made.
};

// How far each buoy goes up and down, with a handle for that at those that are selected.
class SwingPart final : public ViewportPart
{
public:
	void Draw(ViewportView& view) override
	{
		const WorldView& scene = view.Scene();
		scene.Each<Buoy>(
			[&](Entity entity, const Buoy& buoy)
			{
				const EntityId id = scene.IdOf(entity);
				if (view.IsHidden(id))
					return;
				const vec3 middle(scene.PlaceOf(entity)[3]);
				const bool isSelected = view.IsSelected(id);
				const ViewLine line{.Color = vec4(s_Water, isSelected ? 1.0f : 0.5f)};
				vec3 top = middle + vec3(0, buoy.Height, 0);
				view.Line(middle - vec3(0, buoy.Height, 0), top, line);
				view.Circle(top, {0, 1, 0}, 0.4f, line);
				view.Circle(middle - vec3(0, buoy.Height, 0), {0, 1, 0}, 0.4f, line);
				view.Marker(id.ToText(), middle, {.Icon = ViewIcon::Drop, .Color = s_Water, .Entity = id});
				if (!isSelected)
					return;
				// In words only at the main one, which is the last.
				if (const std::vector<EntityId> selected = view.Host().Selected();
					!selected.empty() && selected.back() == id)
				{
					const vec3 right = view.Eye().Rotation * vec3(1, 0, 0);
					view.Text(
						top + 40 * view.MetresPerPoint(top) * right, std::format("{:.2f} m", buoy.Height), s_Water);
				}
				if (scene.ParentOf(entity) == Entity::None) // Else its place would have to be calculated from there.
					MoveOnWater(view, id, middle);
				if (view.Handle(id.ToText(), top, {.Color = s_Water, .Note = "Height", .Along = vec3(0, 1, 0)}))
					view.Run("Component.Set",
						Json::MakeObject(
							{{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "example.buoys/Buoy"},
								{"Values", Json::MakeObject({{"Height",
											   static_cast<double>(std::clamp(top.y - middle.y, 0.0f, 10.0f))}})}}));
			});
	}

private:
	// The water around it, by a corner of which it is pulled without leaving the surface.
	static void MoveOnWater(ViewportView& view, EntityId id, const vec3& middle)
	{
		constexpr float half = 0.8f;
		vec3 corner = middle + vec3(half, 0, half);
		view.Face(
			{middle + vec3(-half, 0, -half), middle + vec3(half, 0, -half), corner, middle + vec3(-half, 0, half)},
			vec4(s_Water, 0.25f));
		if (!view.Handle(id.ToText() + " place", corner, {.Color = s_Water, .Note = "Place", .Across = vec3(0, 1, 0)}))
			return;
		const vec3 to = corner - vec3(half, 0, half);
		view.Run(
			"Component.Set", Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "Transform"},
								 {"Values", Json::MakeObject({{"Position.x", static_cast<double>(to.x)},
												{"Position.z", static_cast<double>(to.z)}})}}));
	}
};

// Below the fields of a Buoy: what its wave looks like, and a way to have it swing twice as far.
class SwingRows final : public DetailsPart
{
public:
	void Draw(PanelView& view, const DetailsSubject& subject) override
	{
		const Entity main = subject.World.Find(subject.Entities.back());
		const Buoy& buoy = *subject.World.TryGet<Buoy>(main);
		const float usual = view.Host().Settings<ProjectChoices>(SettingsScope::Project).WaveSeconds;
		view.Picture("Wave", PaintWave(SecondsOf(view.Host().Assets(), buoy.Wave, usual), 128, 32), 48);
		if (!view.Button("Double", "Double Height", {.Icon = ViewIcon::Up, .IsEnabled = buoy.Height < 10}))
			return;
		for (const EntityId id : subject.Entities)
			view.Run("Component.Set",
				Json::MakeObject({{"Entities", Json::MakeArray({id.ToText()})}, {"Component", "example.buoys/Buoy"},
					{"Values", Json::MakeObject({{"Height",
								   static_cast<double>(std::min(
									   10.0f, 2 * subject.World.TryGet<Buoy>(subject.World.Find(id))->Height))}})}}));
	}
};

// Below what can be set of a wave: who uses it.
class WaveRows final : public DetailsPart
{
public:
	void Draw(PanelView& view, const DetailsSubject& subject) override
	{
		int count = 0;
		subject.World.Each<Buoy>([&](Entity, const Buoy& buoy) { count += buoy.Wave == subject.Asset; });
		view.Value("Buoys", std::to_string(count), "How many buoys of the scene have this wave");
	}
};

} // namespace

Result<void> AddToWindow(EditorRegistrar& registrar)
{
	Result<void> good = registrar.AddPage({.Id = "Sea",
		.Label = "Waves",
		.Note = "Make waves for buoys",
		.Icon = ViewIcon::Curve,
		.Opens = Wave::s_AssetKind});
	if (good)
		good = registrar.AddPanel(
			{.Id = "Wave", .Label = "Wave", .Note = "The shape of one wave", .Icon = ViewIcon::Curve, .Page = "Sea"},
			std::make_unique<WavePanel>());
	if (good)
		good = registrar.AddViewportPart(
			{"Swing", "Buoys", "How far buoys go up and down", ViewIcon::Drop}, std::make_unique<SwingPart>());
	if (good)
		good =
			registrar.AddDetailsPart({.Id = "Swing", .Component = "example.buoys/Buoy"}, std::make_unique<SwingRows>());
	if (good)
		good = registrar.AddDetailsPart({.Id = "Uses", .AssetKind = Wave::s_AssetKind}, std::make_unique<WaveRows>());
	if (good)
		good = registrar.AddThumbnail<Wave>(
			[](const Wave& wave, uint32_t side) { return Result(PaintWave(wave.Seconds, side, side)); });
	if (good)
		good = registrar.AddIcon("example.buoys/Buoy", ViewIcon::Drop);
	return good ? registrar.AddIcon(Wave::s_AssetKind, ViewIcon::Curve) : good;
}

} // namespace Buoys
