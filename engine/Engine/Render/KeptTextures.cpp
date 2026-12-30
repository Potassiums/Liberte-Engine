#include "Engine/Render/KeptTextures.h"

#include "Engine/Core/Log.h"

namespace Engine
{

CompressedTextures::Answer KeptTextures::Find(TextureCopy copy)
{
	const auto* pack = static_cast<const Pack*>(m_Assets.Files());
	if (!pack)
		return {};
	const auto path = TexturePath({}, copy);
	if (!pack->Has(path))
		return {};
	auto picture = LoadTextureCopy(path, copy.Use, pack);
	if (!picture)
	{
		Log::Warning("Texture", "{}. Using the original.", picture.GetError().Describe());
		return {State::Failed};
	}
	return {State::Ready, std::make_shared<CompressedTexture>(picture.Take())};
}

} // namespace Engine
