#pragma once
// Everything about what is selected: the components of entities, or what can be set of an asset.
#include "Editor/Window/AssetPicture.h"
#include "Editor/Window/AssetReplacing.h"
#include "Editor/Window/ComponentSections.h"
#include "Editor/Window/GameInterface/InterfaceDetails.h"
#include "Editor/Window/Panel.h"
#include "Editor/Window/TexturePreview.h"
#include "Editor/Window/Tiles/SheetCutter.h"

namespace Engine::Editor::Ui
{

class DetailsPanel final : public Panel
{
public:
	explicit DetailsPanel(Workspace& workspace)
		: m_Interface(workspace)
	{
		m_Sections.Show(m_OfPlugins);
	}

	void Update(Workspace& workspace) override;
	void Draw(Workspace& workspace) override;
	void DrawPictures(nvrhi::ICommandList* commands)
	{
		m_TexturePreview.Upload(commands);
		m_OfPlugins.DrawPictures(commands);
	}
	void ForgetAsset(); // What it keeps of one, which may be of a type that a plugin brought. It is read again.

private:
	void DrawEntities(Workspace& workspace);
	void DrawComponents(
		Workspace& workspace, const std::vector<Entity>& entities, const PrefabPart* part, bool isDesigned);
	void DrawAsset(Workspace& workspace, const AssetEntry& entry, const Texture* picture);
	void DrawPreview(Workspace& workspace, ImVec2 size, const AssetPicture& thumbnail, bool isMesh);
	void DrawModel(Workspace& workspace, const AssetEntry& entry);
	void DrawPluginRows(Workspace& workspace, const AssetEntry& entry); // For one of which nothing else can be set.
	void DrawEffect(Workspace& workspace, const AssetEntry& entry);     // In short: it is made on a page of its own.
	void DrawFilter(float reservedAtRight);
	void AcceptScripts(Workspace& workspace, const std::vector<EntityId>& entities);

	PluginDetails m_OfPlugins;
	ComponentSections m_Sections;
	InterfaceDetails m_Interface; // Of what is seen on the screen of a game.
	ComponentMenu m_Adding;
	PrefabRow m_Prefab;
	SoundPlayer m_SoundPlayer;
	TexturePreview m_TexturePreview;
	bool m_ShowsMaterial = true, m_ShowsMesh = true;
	AssetId m_SelectedAsset;
	PreviewAngles m_Angles;
	SheetCutter m_Cutter;
	ReplacingRows m_Replacing;
	ModelMaterials m_Materials;
	ScriptPanel m_Script;
	PropertyRows::Filter m_Filter;
	std::vector<EntityId> m_Selected; // The last time.

	// What an asset's file holds, with what is being changed in it.
	AssetId m_Asset;
	uint64_t m_AssetRevision = 0;
	std::optional<AnyValue> m_AssetValues;
	std::string m_AssetProblem;
	Json m_AssetChanges = Json::MakeObject(); // Not written yet.
};

} // namespace Engine::Editor::Ui
