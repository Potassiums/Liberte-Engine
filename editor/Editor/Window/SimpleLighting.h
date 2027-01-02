#pragma once
// The light of a scene in the few settings that matter most. The panel Lighting has all of them as well.
#include "Editor/Window/SettingRows.h"
#include "Engine/World/World.h"

namespace Engine
{

struct Atmosphere;
struct DirectionalLight;

} // namespace Engine

namespace Engine::Editor::Ui
{

struct CloudKind;
struct CloudLook;

class SimpleLighting
{
public:
	void Draw(Workspace& workspace);
	void CarryOut(); // What was changed meanwhile. It may move the components, so not before all is drawn.

private:
	void DrawAtmosphere(const Atmosphere& sky);
	void DrawMoon(const Atmosphere& sky);
	void DrawClouds(const Atmosphere& sky);
	void DrawCloudLayer(
		std::span<const CloudKind> kinds, const CloudLook& look, const char* idPrefix, const std::string& fieldPrefix);
	void DrawSun(const DirectionalLight& light, Entity entity);
	void DrawPlainSky();
	void DrawBounces();
	void DrawFog();
	void DrawPicture();
	void NameVolume(); // That whose settings come next, if they are not those of the whole scene.
	Edit Moons(double& phase);

	void Number(const char* name, const char* field, double value, RowLook look);
	void Color(const char* name, const char* field, vec3 value);
	void Change(const Edit& edit, Json values, const char* component = nullptr);
	template <class T>
	const T* Find(const char* component); // The one that is seen in the viewport, whose rows come next.

	struct Wish
	{
		Edit How;
		EntityId Of;
		std::string Component;
		Json Values;
	};

	Workspace* m_Workspace = nullptr;
	SettingRows m_Rows;
	EntityId m_Of;
	const char* m_Component = "";
	std::vector<Wish> m_Wishes;
	std::vector<std::function<void()>> m_Later;
	std::optional<ComponentData> m_Before; // Of what is being dragged,
	std::string m_BeforeOf;                // which is a value of this component
	EntityId m_BeforeAt;                   // of this one.
};

} // namespace Engine::Editor::Ui
