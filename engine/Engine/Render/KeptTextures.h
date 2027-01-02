#pragma once
#include "Engine/Assets/AssetDatabase.h"
#include "Engine/Render/CompressedTexture.h"

namespace Engine
{

// A player's pack may have no copy for a use chosen by a script. The original is always available.
class KeptTextures final : public CompressedTextures
{
public:
	explicit KeptTextures(const AssetDatabase& assets)
		: m_Assets(assets)
	{
	}
	Answer Find(TextureCopy copy) override;
	uint64_t Revision() const override { return 0; }

private:
	const AssetDatabase& m_Assets;
};

} // namespace Engine
