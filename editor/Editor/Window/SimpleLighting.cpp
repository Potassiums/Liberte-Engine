#include "Editor/Window/SimpleLighting.h"

#include "Editor/View/SceneLook.h"
#include "Editor/Window/BounceButtons.h"
#include "Editor/Window/ItemBook.h"
#include "Engine/Render/Components.h"
#include "Engine/Render/Fog.h"
#include "Engine/Render/GlobalIllumination.h"
#include "Engine/Sky/Heavens.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <format>
#include <numbers>

namespace Engine::Editor::Ui
{

// One of the two layers of thick clouds.
struct CloudLook
{
	float Cover, Height, Thickness, Density, Size;
	CloudPattern Pattern;
	float Detail, Anvil;

	bool operator==(const CloudLook&) const = default;
};
struct CloudKind
{
	RowChoice Name;
	CloudLook Look;
};

namespace
{

constexpr double s_Turn = 2 * std::numbers::pi;
constexpr const char* s_Phases[] = {
	"New Moon", "Crescent", "Half Moon", "Gibbous", "Full Moon", "Gibbous", "Half Moon", "Crescent", "New Moon"};
constexpr int s_LastPhase = int(std::size(s_Phases)) - 1;

constexpr CloudKind s_LowKinds[] = {
	{{"None"}, {}},
	{{"Fair", "Cumulus: separate clouds in a blue sky"}, {0.35f, 1200, 1400, 1, 1, CloudPattern::Scattered, 1, 0}},
	{{"Towering", "Cumulus congestus: as high as they are wide"},
		{0.35f, 1000, 3500, 1.2f, 1, CloudPattern::Scattered, 1, 0}},
	{{"Streets", "Cumulus radiatus: rows along the wind"}, {0.4f, 1200, 1400, 1, 1, CloudPattern::Rows, 1, 0}},
	{{"Broken", "Stratocumulus: a gray layer with gaps"}, {0.7f, 1000, 800, 1, 1, CloudPattern::Scattered, 1, 0}},
	{{"Rolls", "Stratocumulus undulatus: waves across the wind"},
		{0.8f, 1200, 500, 1, 0.5f, CloudPattern::Waves, 1, 0}},
	{{"Overcast", "Stratus: a closed layer"}, {1, 800, 600, 1, 1, CloudPattern::Scattered, 1, 0}},
	{{"Storm", "Cumulonimbus: dark towers with an anvil"},
		{0.4f, 900, 9000, 1.5f, 2, CloudPattern::Scattered, 1, 0.7f}},
};
constexpr CloudKind s_MidKinds[] = {
	{{"None"}, {}},
	{{"Cells", "Altocumulus: a field of small clouds"}, {0.75f, 4000, 400, 1, 1, CloudPattern::Cells, 1, 0}},
	{{"Ripples", "Altocumulus undulatus: fine waves"}, {0.7f, 4000, 400, 1, 1, CloudPattern::Waves, 1, 0}},
	{{"Lenses", "Altocumulus lenticularis: smooth, as over mountains"},
		{0.3f, 3000, 700, 1, 6, CloudPattern::Lenses, 0, 0}},
	{{"Veil", "Altostratus: the sun shines through"}, {1, 4500, 600, 0.1f, 1, CloudPattern::Scattered, 0.3f, 0}},
};
constexpr RowChoice s_CloudPatterns[] = {{"Scattered"}, {"Rows", "Along the wind"}, {"Waves", "Across the wind"},
	{"Cells", "Close together, with thin gaps"}, {"Lenses", "Smooth and wide"}};

// As it is seen from north of the equator: first the right side is lit, then the left one.
void DrawMoonFace(ImDrawList* list, ImVec2 middle, float radius, double phase)
{
	constexpr int steps = 16;
	list->AddCircleFilled(middle, radius, IM_COL32(58, 62, 72, 255));
	const float side = phase < 0.5 ? 1.0f : -1.0f, edge = float(std::cos(phase * s_Turn));
	if (edge > 0.995f)
		return;
	const auto at = [&](int step, float across)
	{
		const double angle = step * std::numbers::pi / steps;
		// Turned over for the left side, so that it is always gone round clockwise, as Dear ImGui wants it.
		return ImVec2(middle.x + radius * side * across * float(std::sin(angle)),
			middle.y - radius * side * float(std::cos(angle)));
	};
	for (int i = 0; i <= steps; i++)
		list->PathLineTo(at(i, 1));
	for (int i = steps - 1; i > 0; i--)
		list->PathLineTo(at(i, edge));
	list->PathFillConcave(IM_COL32(238, 234, 222, 255));
}

} // namespace

template <class T>
const T* SimpleLighting::Find(const char* component)
{
	const World& world = m_Workspace->Edited.Shown();
	const ComponentType* type = world.Registry().Find(component);
	// What is held stays what it was, whatever the camera does meanwhile.
	Entity entity = m_Before && m_BeforeOf == component ? world.Find(m_BeforeAt) : Entity::None;
	if (type && (entity == Entity::None || !world.TryGet<T>(entity)))
		entity = SeenFrom(world, *type, m_Workspace->Edited.View().Position);
	if (entity == Entity::None)
		return nullptr;
	m_Of = world.IdOf(entity);
	m_Component = component;
	return world.TryGet<T>(entity);
}

void SimpleLighting::Draw(Workspace& workspace)
{
	m_Workspace = &workspace;
	m_Rows.Begin(workspace);
	const World& world = workspace.Edited.Shown();
	if (const Atmosphere* sky = Find<Atmosphere>("Atmosphere"))
		DrawAtmosphere(*sky);
	else // With an atmosphere neither of these is seen.
	{
		if (const DirectionalLight* light = Find<DirectionalLight>("DirectionalLight"))
			DrawSun(*light, world.Find(m_Of));
		DrawPlainSky();
	}
	DrawBounces();
	DrawFog();
	DrawPicture();
	m_Rows.End();
}

void SimpleLighting::DrawAtmosphere(const Atmosphere& sky)
{
	ImGui::PushID("Sun");
	if (m_Rows.Section("Sun"))
	{
		Number("Time of Day", "Time", sky.Time, {.Low = 0, .High = 24, .Unit = "h"});
		Number("Direction", "North", sky.North, {.Low = -180, .High = 180, .Unit = "\u00b0", .Standard = 0.0});
		Number("Brightness", "SunIntensity", sky.SunIntensity, {.Low = 0, .High = 10, .Standard = 4.0});
		Number("Size", "SunSize", sky.SunSize, {.Low = 0.1, .High = 10, .Standard = 1.0});
		Color("Color", "Color", sky.Color);
		Number("Light Shafts", "LightShafts", sky.LightShafts, {.Low = 0, .High = 10, .Standard = 0.0});
	}
	ImGui::PopID();
	ImGui::PushID("Moon");
	if (m_Rows.Section("Moon"))
		DrawMoon(sky);
	ImGui::PopID();
	ImGui::PushID("Sky");
	if (m_Rows.Section("Sky"))
	{
		Number("Haze", "Haze", sky.Haze, {.Low = 0, .High = 10, .Standard = 1.0});
		Number("Stars", "Stars", sky.Stars, {.Low = 0, .High = 5, .Standard = 1.0});
	}
	ImGui::PopID();
	DrawClouds(sky);
}

void SimpleLighting::DrawClouds(const Atmosphere& sky)
{
	ImGui::PushID("Clouds");
	if (m_Rows.Section("Clouds"))
	{
		DrawCloudLayer(s_LowKinds,
			{sky.CloudCover, sky.CloudHeight, sky.CloudThickness, sky.CloudDensity, sky.CloudSize, sky.CloudPattern,
				sky.CloudDetail, sky.CloudAnvil},
			"", "Cloud");
		if (sky.CloudCover > 0)
			Number("Detail Size", "CloudDetailSize", sky.CloudDetailSize, {.Low = 0.5, .High = 2, .Standard = 1.0});
		Number("High Clouds", "HighClouds", sky.HighClouds, {.Low = 0, .High = 1, .Standard = 0.3});
	}
	ImGui::PopID();
	ImGui::PushID("Middle Clouds");
	if (m_Rows.Section("Middle Clouds"))
		DrawCloudLayer(s_MidKinds,
			{sky.MidCloudCover, sky.MidCloudHeight, sky.MidCloudThickness, sky.MidCloudDensity, sky.MidCloudSize,
				sky.MidCloudPattern, sky.MidCloudDetail, 0},
			"Middle ", "MidCloud");
	ImGui::PopID();
	if (sky.CloudCover == 0 && sky.MidCloudCover == 0) // What there is nothing to see of would only be in the way.
		return;
	ImGui::PushID("Wind");
	if (m_Rows.Section("Wind"))
	{
		Number("Wind Speed", "WindSpeed", sky.WindSpeed, {.Low = 0, .High = 50, .Unit = "m/s", .Standard = 8.0});
		Number("Wind Direction", "WindDirection", sky.WindDirection,
			{.Low = -180, .High = 180, .Unit = "\u00b0", .Standard = 0.0});
		Number("Wind Shear", "WindShear", sky.WindShear,
			{.Low = 0, .High = 2, .Note = "How far clouds lean in the wind", .Standard = 0.0});
	}
	ImGui::PopID();
}

// `idPrefix`: what tells its rows from those of the other layer. `fieldPrefix`: what its fields begin with.
void SimpleLighting::DrawCloudLayer(
	std::span<const CloudKind> kinds, const CloudLook& look, const char* idPrefix, const std::string& fieldPrefix)
{
	const bool isLow = fieldPrefix == "Cloud";
	std::vector<RowChoice> choices;
	int now = look.Cover == 0 ? 0 : int(kinds.size());
	for (const CloudKind& kind : kinds)
	{
		if (look.Cover > 0 && kind.Look == look)
			now = int(choices.size());
		choices.push_back(kind.Name);
	}
	if (now == int(kinds.size()))
		choices.push_back({"Custom"});
	const std::string typeId = std::string(idPrefix) + "Type";
	if (m_Rows.Choice("Type", now, choices, {.Id = typeId.c_str(), .Standard = 0.0}) && now < int(kinds.size()))
	{
		const CloudLook& chosen = kinds[size_t(now)].Look;
		Json values = Json::MakeObject({{fieldPrefix + "Cover", chosen.Cover}});
		if (chosen.Cover > 0)
		{
			values.Set(fieldPrefix + "Height", chosen.Height);
			values.Set(fieldPrefix + "Thickness", chosen.Thickness);
			values.Set(fieldPrefix + "Density", chosen.Density);
			values.Set(fieldPrefix + "Size", chosen.Size);
			values.Set(fieldPrefix + "Pattern", s_CloudPatterns[size_t(chosen.Pattern)].Name);
			values.Set(fieldPrefix + "Detail", chosen.Detail);
			if (isLow)
				values.Set(fieldPrefix + "Anvil", chosen.Anvil);
		}
		Change({.IsChanged = true, .IsDone = true}, std::move(values));
	}
	const auto number = [&](const char* name, double value, RowLook row)
	{
		const std::string id = std::string(idPrefix) + name, field = fieldPrefix + name;
		row.Id = id.c_str();
		Number(name, field.c_str(), value, row);
	};
	const Atmosphere usual;
	number("Cover", look.Cover, {.Low = 0, .High = 1, .Standard = 0.0});
	if (look.Cover == 0)
		return;
	number("Height", look.Height,
		{.Low = isLow ? 200.0 : 2000.0,
			.High = isLow ? 4000.0 : 8000.0,
			.Unit = "m",
			.Standard = isLow ? usual.CloudHeight : usual.MidCloudHeight});
	number("Thickness", look.Thickness,
		{.Low = isLow ? 200.0 : 100.0,
			.High = isLow ? 10000.0 : 1500.0,
			.Unit = "m",
			.Standard = isLow ? usual.CloudThickness : usual.MidCloudThickness});
	number("Size", look.Size, {.Low = 0.25, .High = isLow ? 4.0 : 8.0, .Standard = 1.0});
	CloudPattern pattern = look.Pattern;
	const std::string patternId = std::string(idPrefix) + "Pattern";
	if (m_Rows.Choice("Pattern", pattern, s_CloudPatterns,
			{.Id = patternId.c_str(), .Standard = double(isLow ? usual.CloudPattern : usual.MidCloudPattern)}))
		Change({.IsChanged = true, .IsDone = true},
			Json::MakeObject({{fieldPrefix + "Pattern", s_CloudPatterns[size_t(pattern)].Name}}));
	number("Density", look.Density, {.Low = 0, .High = 2, .Standard = 1.0});
	number("Detail", look.Detail, {.Low = 0, .High = 2, .Standard = 1.0});
	if (isLow && look.Thickness > 2500)
		number("Anvil", look.Anvil, {.Low = 0, .High = 1, .Standard = 0.0});
}

void SimpleLighting::DrawMoon(const Atmosphere& sky)
{
	// Its shadow is set by hand from the first touch on, and it stays where it is in the sky.
	const Heavens now = HeavensOf(sky);
	double phase = now.MoonPhase;
	Edit edit = Moons(phase);
	double shadow =
		std::round((2 * phase - 1) * 100); // None at the full moon, and to each side of that from another side.
	if (const Edit fine =
			m_Rows.Number("Shadow", shadow, {.Low = -100, .High = 100, .Step = 0.5, .HasBar = true, .Unit = "%"}))
	{
		edit = fine;
		phase = (shadow / 100 + 1) / 2;
	}
	if (edit)
	{
		Json values = Json::MakeObject({{"MoonPhase", phase}});
		if (sky.MoonFollowsDate)
		{
			values.Set("MoonFollowsDate", false);
			values.Set("MoonBehind", now.MoonBehind);
		}
		Change(edit, std::move(values));
	}
	bool follows = sky.MoonFollowsDate;
	if (m_Rows.Switch("Follow the Date", follows, {.Standard = 1.0}))
		Change({.IsChanged = true, .IsDone = true}, Json::MakeObject({{"MoonFollowsDate", follows}}));
	Number("Brightness", "MoonIntensity", sky.MoonIntensity, {.Low = 0, .High = 10, .Standard = 1.0});
	Number("Size", "MoonSize", sky.MoonSize, {.Low = 0.1, .High = 20, .Standard = 1.0});
}

// From new over full to new again. A click takes the one that is seen there, and a drag all that lie between them.
Edit SimpleLighting::Moons(double& phase)
{
	const ImGuiWindow* window = ImGui::GetCurrentWindow();
	ImDrawList* list = window->DrawList;
	const float left = window->InnerRect.Min.x + Pixels(10), width = window->InnerRect.Max.x - Pixels(10) - left,
				top = ImGui::GetCursorScreenPos().y, high = Pixels(40), each = width / float(s_LastPhase + 1),
				radius = std::max(2.0f, std::min(Pixels(12), each / 2 - Pixels(2))), y = top + high / 2;
	const auto placeOf = [&](double at) { return left + each * (0.5f + float(at) * float(s_LastPhase)); };
	ImGui::SetCursorScreenPos({left, top});
	ImGui::InvisibleButton("moon shapes", {std::max(1.0f, width), high});
	const bool isHeld = ImGui::IsItemActive(), isDone = ImGui::IsItemDeactivated(), isHovered = ImGui::IsItemHovered();
	const double pointed =
		std::clamp(double((ImGui::GetIO().MousePos.x - placeOf(0)) / (each * s_LastPhase)), 0.0, 1.0);
	const int nearest = int(std::lround(pointed * s_LastPhase)), current = int(std::lround(phase * s_LastPhase));
	for (int i = 0; i <= s_LastPhase; i++)
	{
		const ImVec2 middle(placeOf(double(i) / s_LastPhase), y);
		DrawMoonFace(list, middle, radius, i == current ? phase : double(i) / s_LastPhase);
		if (i == current)
			list->AddCircle(middle, radius + Pixels(2.5f), s_Colors.AxisZ, 0, Pixels(2));
		else if (isHovered && !isHeld && i == nearest)
			list->AddCircle(middle, radius + Pixels(2.5f), s_Colors.Dim, 0, Pixels(1));
		NamePlace(middle, std::format("moon {}", i).c_str());
	}
	Hint(s_Phases[nearest]);
	ImGui::SetCursorScreenPos({window->InnerRect.Min.x, top});
	ImGui::Dummy({1, high});
	if (!isHeld)
		return {.IsDone = isDone};
	// It holds on to the moons that are seen.
	const double there = double(nearest) / s_LastPhase, wanted = std::abs(pointed - there) < 0.02 ? there : pointed;
	const bool isChanged = std::abs(wanted - phase) > 1e-4;
	phase = wanted;
	return {.IsChanged = isChanged};
}

void SimpleLighting::DrawSun(const DirectionalLight& light, Entity entity)
{
	const World& world = m_Workspace->Edited.Shown();
	const Transform* place = world.TryGet<Transform>(entity);
	ImGui::PushID("Sun");
	if (m_Rows.Section("Sun"))
	{
		if (place)
		{
			const Entity parent = world.ParentOf(entity);
			const quat turned =
				parent == Entity::None ? quat(1, 0, 0, 0) : FromMatrix(WorldMatrix(world, parent)).Rotation;
			const vec3 toSun = turned * place->Rotation * vec3(0, 0, 1);
			double height = glm::degrees(std::asin(std::clamp(toSun.y, -1.0f, 1.0f))),
				   direction = glm::degrees(std::atan2(toSun.x, toSun.z));
			const Edit up = m_Rows.Number(
				"Height", height, {.Low = -89, .High = 89, .Step = 0.5, .HasBar = true, .Unit = "\u00b0"});
			const Edit around = m_Rows.Number(
				"Direction", direction, {.Low = -180, .High = 180, .Step = 0.5, .HasBar = true, .Unit = "\u00b0"});
			if (const Edit edit = up ? up : around)
			{
				const Transform now{.Rotation = glm::conjugate(turned) * FromEulerDegrees(vec3(-height, direction, 0))};
				Change(edit, Json::MakeObject({{"Rotation", *ToJson(now).Find("Rotation")}}), "Transform");
			}
		}
		Number("Brightness", "Intensity", light.Intensity, {.Low = 0, .High = 10, .Standard = 3.0});
		if (m_Workspace->Edited.HasRayShadows())
			Number("Size", "Size", light.Size,
				{.Low = 0,
					.High = 10,
					.Step = 0.01,
					.Unit = "\u00b0",
					.Note = "Its width in the sky. The larger it is, the softer its shadows",
					.Standard = 0.53});
		else
			Number("Size", "ShadowSoftness", light.ShadowSoftness,
				{.Low = 0,
					.High = 1,
					.Step = 0.005,
					.Unit = "m",
					.Note = "The blur of the edges of its shadows",
					.Standard = 0.03});
		Color("Color", "Color", light.Color);
		Number("Light Shafts", "LightShafts", light.LightShafts, {.Low = 0, .High = 10, .Standard = 0.0});
	}
	ImGui::PopID();
}

void SimpleLighting::DrawPlainSky()
{
	const Sky* sky = Find<Sky>("Sky");
	if (!sky)
		return;
	ImGui::PushID("Plain Sky");
	if (m_Rows.Section("Plain Sky"))
	{
		Color("Color", "Color", sky->Color);
		Number("Brightness", "Intensity", sky->Intensity, {.Low = 0, .High = 5, .Standard = 1.0});
	}
	ImGui::PopID();
}

void SimpleLighting::DrawBounces()
{
	const GlobalIllumination* box = Find<GlobalIllumination>("GlobalIllumination");
	if (!box)
		return;
	ImGui::PushID("Global Illumination");
	if (m_Rows.Section("Global Illumination"))
	{
		constexpr RowChoice modes[] = {
			{"Real-Time", "Follows every change in the scene. Needs a graphics card with ray tracing"},
			{"Baked", "Uses the light from the last bake"}};
		LightBounce mode = box->Mode;
		if (m_Rows.Choice("Light", mode, modes, {.Standard = 0.0}))
			Change({.IsChanged = true, .IsDone = true},
				Json::MakeObject({{"Mode", mode == LightBounce::RealTime ? "RealTime" : "Baked"}}));
		Number("Brightness", "Intensity", box->Intensity, {.Low = 0, .High = 4, .Standard = 1.0});
		Number("Spacing", "Spacing", box->Spacing,
			{.Low = 0.25,
				.High = 4,
				.Unit = "m",
				.Note = "The distance between two light probes. Smaller values show finer shadows",
				.Standard = 1.0});
		DrawBounceButtons(*m_Workspace, m_Of, [&](std::function<void()> run) { m_Later.push_back(std::move(run)); });
	}
	ImGui::PopID();
}

void SimpleLighting::DrawFog()
{
	const Fog* fog = Find<Fog>("Fog");
	if (!fog)
		return;
	ImGui::PushID("Fog");
	if (m_Rows.Section("Fog"))
	{
		NameVolume();
		Color("Color", "Color", fog->Color);
		Number("Brightness", "Intensity", fog->Intensity, {.Low = 0, .High = 5, .Standard = 1.0});
		Number("Density", "Density", fog->Density, {.Low = 0, .High = 0.1, .Step = 0.0005, .Standard = 0.02});
		Number("Start Distance", "StartDistance", fog->StartDistance,
			{.Low = 0, .High = 200, .Step = 0.5, .Unit = "m", .Standard = 0.0});
	}
	ImGui::PopID();
}

void SimpleLighting::NameVolume()
{
	const World& world = m_Workspace->Edited.Shown();
	const Entity volume = VolumeAround(world, world.Find(m_Of));
	if (volume != Entity::None)
		m_Rows.Note(std::format("Of the volume \"{}\", which applies where the view is", world.NameOf(volume)));
}

void SimpleLighting::DrawPicture()
{
	const PostProcessing* effects = Find<PostProcessing>("PostProcessing");
	if (!effects)
		return;
	ImGui::PushID("Image");
	if (m_Rows.Section("Image"))
	{
		NameVolume();
		bool isAutomatic = effects->AutoExposure;
		if (m_Rows.Switch("Auto Exposure", isAutomatic,
				{.Note = "Adjusts to the brightness of the scene, as an eye does", .Standard = 0.0}))
			Change({.IsChanged = true, .IsDone = true}, Json::MakeObject({{"AutoExposure", isAutomatic}}));
		Number("Exposure", "Exposure", effects->Exposure, {.Low = -5, .High = 5, .Standard = 0.0});
		constexpr RowChoice curves[] = {{"Filmic", "Soft highlights and more contrast"},
			{"Neutral", "Colors stay as they are"}, {"None", "Everything too bright is cut off"}};
		Tonemapper curve = effects->Tone;
		if (m_Rows.Choice("Tone Mapping", curve, curves, {.Standard = 0.0}))
			Change({.IsChanged = true, .IsDone = true},
				Json::MakeObject({{"Tonemapper", curves[static_cast<size_t>(curve)].Name}}));
		Number("Contrast", "Contrast", effects->Contrast, {.Low = 0.5, .High = 2, .Step = 0.005, .Standard = 1.0});
		Number("Shadows", "Shadows", effects->Shadows,
			{.Low = -1, .High = 1, .Step = 0.01, .Note = "The brightness of dark areas", .Standard = 0.0});
		Number("Highlights", "Highlights", effects->Highlights,
			{.Low = -1, .High = 1, .Step = 0.01, .Note = "The brightness of bright areas", .Standard = 0.0});
		Number("Saturation", "Saturation", effects->Saturation, {.Low = 0, .High = 2, .Step = 0.01, .Standard = 1.0});
		Number("Bloom", "Bloom", effects->Bloom, {.Low = 0, .High = 0.5, .Step = 0.005, .Standard = 0.04});
	}
	ImGui::PopID();
}

// `look`: where its bar ends. All else that is valid can be typed, and the bar goes as far as that then.
void SimpleLighting::Number(const char* name, const char* field, double value, RowLook look)
{
	// Else a drag would take the end down with it.
	const Json* was = m_Before && m_BeforeOf == m_Component ? m_Before->Fields.Find(field) : nullptr;
	const double other = was && was->IsNumber() ? was->AsReal() : value;
	look.Low = std::min({look.Low, value, other});
	look.High = std::max({look.High, value, other});
	const Field& about = *m_Workspace->Edited.Shown().Registry().Find(m_Component)->Description.FindField(field);
	look.Typed = std::pair(about.Min, about.Max);
	look.HasBar = true;
	const Edit edit = m_Rows.Number(name, value, look);
	Change(edit, Json::MakeObject({{field, value}}));
}

void SimpleLighting::Color(const char* name, const char* field, vec3 value)
{
	const Edit edit = m_Rows.Color(name, value);
	Change(edit, Json::MakeObject({{field, ToJson(value)}}));
}

void SimpleLighting::Change(const Edit& edit, Json values, const char* component)
{
	if (edit)
		m_Wishes.push_back({edit, m_Of, component ? component : m_Component, std::move(values)});
}

void SimpleLighting::CarryOut()
{
	for (const std::function<void()>& run : std::exchange(m_Later, {}))
		run();
	for (Wish& wish : std::exchange(m_Wishes, {}))
	{
		const World& world = m_Workspace->Edited.Scene();
		const Entity entity = world.Find(wish.Of);
		if (entity == Entity::None)
			continue;
		if (!m_Before)
		{
			m_Before = world.Read(entity, wish.Component);
			m_BeforeOf = wish.Component;
			m_BeforeAt = wish.Of;
		}
		if (wish.How.IsTakenBack && m_Before)
			wish.Values = m_Before->Fields;
		if (wish.How.IsChanged || wish.How.IsTakenBack)
			m_Workspace->Run("Component.Set",
				Json::MakeObject({{"Entities", Json::MakeArray({wish.Of.ToText()})}, {"Component", wish.Component},
					{"Values", std::move(wish.Values)}}),
				{.MergeKey = m_Workspace->DragKey()});
		if (wish.How.IsDone || wish.How.IsTakenBack)
		{
			m_Before.reset();
			m_Workspace->EndDrag();
		}
	}
}

} // namespace Engine::Editor::Ui
