#pragma once

#include "Penumbra/Core/Base.h"
#include "Penumbra/Asset/MeshData.h"

#include <glm/vec2.hpp>

#include <string_view>
#include <vector>

namespace Penumbra {

	// The HUD's font (ui.text, ui.world_text): Roboto Medium (compiled in, ImGui/ImGuiFonts.h) baked once into a
	// signed-distance-field atlas, so letters stay sharp at every size and on Retina, in the HUD and in the world.
	// Printable ASCII, Latin-1 and the Polish letters; anything else prints as '?'.
	//
	// Text is measured in units where a capital letter is 7 units tall, the size of the old stb_easy_font letters,
	// so `scale` in ui.text means what it did: the top of a capital at y, its baseline at y + 7 * scale.
	class HudFont
	{
	public:
		static constexpr float CapHeight = 7.0f;

		struct Quad
		{
			glm::vec2 Min, Max;     // units, y down, from the start of the line (the top of a capital at y = 0)
			glm::vec2 UvMin, UvMax; // in the atlas
		};

		// The font, baked on first use. Never null: if the font is rejected the atlas is empty and every text
		// measures 0 (logged once).
		static const HudFont& Get();

		// The quads of one line of UTF-8 text.
		std::vector<Quad> Layout(std::string_view text) const;
		// Its advance width in units.
		float Width(std::string_view text) const;

		// The distance field (0.5 on the outline, more inside) in all four channels.
		const std::shared_ptr<const TextureData>& GetAtlas() const { return m_Atlas; }
		bool IsValid() const { return !m_Glyphs.empty(); }

		~HudFont();

	private:
		HudFont();

		struct Glyph
		{
			uint32_t Codepoint = 0;
			int Index = 0;          // the font's glyph index
			glm::vec2 Offset{ 0.0f }, Size{ 0.0f }; // units from the pen at the baseline
			glm::vec2 UvMin{ 0.0f }, UvMax{ 0.0f };
			float Advance = 0.0f;
		};
		const Glyph* Find(uint32_t codepoint) const;
		template<typename Visit>
		float Walk(std::string_view text, Visit&& visit) const;

		struct FontInfo; // stb_truetype's, kept for kerning

		std::vector<Glyph> m_Glyphs; // sorted by codepoint
		std::shared_ptr<const TextureData> m_Atlas;
		Scope<FontInfo> m_Info;
		float m_Scale = 0.0f; // units per font unit
	};

}
