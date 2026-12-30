#include "Editor/Textures/TextureUses.h"

#include "Engine/Assets/Material.h"
#include "Engine/Particles/ParticleEffect.h"
#include "Engine/ShaderGraph/ShaderWriter.h"

namespace Engine::Editor
{

std::set<TextureCopy> TextureUses(AssetDatabase& assets, const std::set<AssetId>& sprites)
{
	std::set<TextureCopy> uses;
	std::set<AssetId> used;
	const auto add = [&](AssetId id, TextureUse use)
	{
		const AssetEntry* entry = assets.Find(id);
		if (entry && entry->Kind == Texture::s_AssetKind)
		{
			if (entry->ReplacedBy)
				id = entry->ReplacedBy;
			uses.insert({id, use});
			used.insert(id);
		}
	};
	for (AssetId id : sprites)
		add(id, TextureUse::Sprite);
	const auto all = assets.All();
	for (const AssetEntry* entry : all)
	{
		if (entry->Kind == Material::s_AssetKind)
		{
			if (const auto material = assets.Load<Material>(entry->Id))
			{
				const Material& surface = **material;
				add(surface.ColorTexture, TextureUse::Color);
				add(surface.MetalRoughTexture, TextureUse::Data);
				add(surface.NormalTexture, TextureUse::Normal);
				add(surface.OcclusionTexture, TextureUse::Data);
				add(surface.EmissionTexture, TextureUse::Color);
				add(surface.DetailTexture, TextureUse::Color);
				add(surface.DetailMask, TextureUse::Data);
			}
		}
		else if (entry->Kind == ShaderGraph::s_AssetKind)
		{
			if (const auto graph = assets.Load<ShaderGraph>(entry->Id))
				ValuesOf(**graph, WriteShader(**graph),
					[&](AssetId id, TextureUse use)
					{
						add(id, use);
						return 0u;
					});
		}
		else if (entry->Kind == ParticleEffect::s_AssetKind)
		{
			if (const auto effect = assets.Load<ParticleEffect>(entry->Id))
				for (const ParticleEmitter& emitter : (*effect)->Emitters)
					add(emitter.Look.Texture, TextureUse::Sprite);
		}
	}
	for (const AssetEntry* entry : all)
		if (entry->Kind == Texture::s_AssetKind && !entry->ReplacedBy && !used.contains(entry->Id))
			add(entry->Id, TextureUse::Sprite);
	return uses;
}

} // namespace Engine::Editor
