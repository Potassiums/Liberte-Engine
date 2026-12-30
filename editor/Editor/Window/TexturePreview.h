#pragma once
// The picture in Details. Only the selected asset and one prepared use are kept here.
#include "Editor/Window/Workspace.h"

#include <imgui.h>
#include <nvrhi/nvrhi.h>

namespace Engine::Editor::Ui
{

class TexturePreview
{
public:
	const Texture* Select(Session& session, const AssetEntry* entry);
	// No override: SheetView shows the original. The sheet's coordinates are always those of the source.
	std::optional<ImTextureID> DrawChoice(Workspace& workspace, float width);
	void Upload(nvrhi::ICommandList* commands);

private:
	AssetId m_Selected, m_Effective;
	uint32_t m_Version = 0;
	std::shared_ptr<const Texture> m_Source;
	int m_Choice = 0;
	bool m_WasChosen = false;
	std::optional<CompressedTextures::State> m_State;
	std::shared_ptr<const CompressedTexture> m_Pending;
	nvrhi::TextureHandle m_Picture;
};

} // namespace Engine::Editor::Ui
