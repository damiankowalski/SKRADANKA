#include "pnpch.h"
#include "Penumbra/UI/HudFont.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include <stb_truetype.h>

extern const unsigned char g_PenumbraFontRoboto[];
extern const unsigned int g_PenumbraFontRobotoSize;

namespace Penumbra {

	struct HudFont::FontInfo
	{
		stbtt_fontinfo Info{};
	};

	namespace {

		constexpr float BakePixels = 40.0f; // the atlas's line height in pixels
		constexpr int Padding = 6;          // pixels of distance field around each glyph
		constexpr int AtlasWidth = 1024;
		constexpr unsigned char OnEdge = 128;
		constexpr float PixelDistScale = 128.0f / static_cast<float>(Padding); // the field reaches 0 at Padding pixels out

		std::vector<uint32_t> Codepoints()
		{
			std::vector<uint32_t> result;
			for (uint32_t c = 0x20; c <= 0x7E; c++)
				result.push_back(c);
			for (uint32_t c = 0xA0; c <= 0xFF; c++)
				result.push_back(c);
			// Polish: ą ć ę ł ń ś ź ż and their capitals (ó is Latin-1).
			for (uint32_t c : { 0x104u, 0x105u, 0x106u, 0x107u, 0x118u, 0x119u, 0x141u, 0x142u, 0x143u, 0x144u, 0x15Au, 0x15Bu, 0x179u,
					 0x17Au, 0x17Bu, 0x17Cu })
				result.push_back(c);
			return result;
		}

		// The next codepoint of UTF-8 text; a broken sequence is one '?' per byte.
		uint32_t NextCodepoint(std::string_view text, size_t& i)
		{
			const auto byte = [&](size_t at) { return static_cast<uint32_t>(static_cast<unsigned char>(text[at])); };
			const uint32_t first = byte(i);
			const int length = first < 0x80 ? 1 : (first >> 5) == 0x6 ? 2 : (first >> 4) == 0xE ? 3 : (first >> 3) == 0x1E ? 4 : 0;
			if (length == 0 || i + static_cast<size_t>(length) > text.size())
			{
				i++;
				return '?';
			}
			uint32_t codepoint = length == 1 ? first : first & (0x7Fu >> length);
			for (int k = 1; k < length; k++)
			{
				const uint32_t next = byte(i + static_cast<size_t>(k));
				if ((next >> 6) != 0x2)
				{
					i++;
					return '?';
				}
				codepoint = (codepoint << 6) | (next & 0x3F);
			}
			i += static_cast<size_t>(length);
			return codepoint;
		}

	}

	const HudFont& HudFont::Get()
	{
		static const HudFont font;
		return font;
	}

	HudFont::~HudFont() = default;

	HudFont::HudFont()
		: m_Info(CreateScope<FontInfo>())
	{
		stbtt_fontinfo& info = m_Info->Info;
		if (!stbtt_InitFont(&info, g_PenumbraFontRoboto, stbtt_GetFontOffsetForIndex(g_PenumbraFontRoboto, 0)))
		{
			PN_CORE_ERROR("The HUD font could not be read: HUD text will not show");
			return;
		}
		int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
		if (!stbtt_GetCodepointBox(&info, 'H', &x0, &y0, &x1, &y1) || y1 <= 0)
		{
			PN_CORE_ERROR("The HUD font has no capital H: HUD text will not show");
			return;
		}
		m_Scale = CapHeight / static_cast<float>(y1);
		const float bakeScale = stbtt_ScaleForPixelHeight(&info, BakePixels);
		const float unitsPerPixel = m_Scale / bakeScale;

		struct Baked
		{
			HudFont::Glyph Glyph;
			std::vector<unsigned char> Pixels;
			int Width = 0, Height = 0;
		};
		std::vector<Baked> baked;
		for (uint32_t codepoint : Codepoints())
		{
			const int index = stbtt_FindGlyphIndex(&info, static_cast<int>(codepoint));
			if (index == 0)
				continue;
			Baked entry;
			entry.Glyph.Codepoint = codepoint;
			entry.Glyph.Index = index;
			int advance = 0, bearing = 0;
			stbtt_GetGlyphHMetrics(&info, index, &advance, &bearing);
			entry.Glyph.Advance = static_cast<float>(advance) * m_Scale;
			int xoff = 0, yoff = 0;
			unsigned char* sdf = stbtt_GetGlyphSDF(&info, bakeScale, index, Padding, OnEdge, PixelDistScale, &entry.Width, &entry.Height, &xoff, &yoff);
			if (sdf)
			{
				entry.Pixels.assign(sdf, sdf + static_cast<size_t>(entry.Width) * static_cast<size_t>(entry.Height));
				stbtt_FreeSDF(sdf, nullptr);
				entry.Glyph.Offset = glm::vec2(static_cast<float>(xoff), static_cast<float>(yoff)) * unitsPerPixel;
				entry.Glyph.Size = glm::vec2(static_cast<float>(entry.Width), static_cast<float>(entry.Height)) * unitsPerPixel;
			}
			baked.push_back(std::move(entry));
		}

		// Shelf packing, one pixel apart.
		int penX = 1, penY = 1, shelf = 0;
		for (Baked& entry : baked)
		{
			if (entry.Pixels.empty())
				continue;
			if (penX + entry.Width + 1 > AtlasWidth)
			{
				penX = 1;
				penY += shelf + 1;
				shelf = 0;
			}
			entry.Glyph.UvMin = { static_cast<float>(penX), static_cast<float>(penY) };
			penX += entry.Width + 1;
			shelf = std::max(shelf, entry.Height);
		}
		int height = 1;
		while (height < penY + shelf + 1)
			height *= 2;

		auto atlas = std::make_shared<TextureData>();
		atlas->Width = AtlasWidth;
		atlas->Height = static_cast<uint32_t>(height);
		atlas->Pixels.assign(static_cast<size_t>(AtlasWidth) * static_cast<size_t>(height) * 4, 0);
		const glm::vec2 atlasSize(static_cast<float>(AtlasWidth), static_cast<float>(height));
		for (Baked& entry : baked)
		{
			if (!entry.Pixels.empty())
			{
				const size_t left = static_cast<size_t>(entry.Glyph.UvMin.x), top = static_cast<size_t>(entry.Glyph.UvMin.y);
				for (size_t y = 0; y < static_cast<size_t>(entry.Height); y++)
					for (size_t x = 0; x < static_cast<size_t>(entry.Width); x++)
					{
						const unsigned char d = entry.Pixels[y * static_cast<size_t>(entry.Width) + x];
						uint8_t* texel = &atlas->Pixels[((top + y) * AtlasWidth + left + x) * 4];
						texel[0] = texel[1] = texel[2] = texel[3] = d;
					}
				entry.Glyph.UvMax = (entry.Glyph.UvMin + glm::vec2(static_cast<float>(entry.Width), static_cast<float>(entry.Height))) / atlasSize;
				entry.Glyph.UvMin /= atlasSize;
			}
			m_Glyphs.push_back(entry.Glyph);
		}
		std::sort(m_Glyphs.begin(), m_Glyphs.end(), [](const Glyph& a, const Glyph& b) { return a.Codepoint < b.Codepoint; });
		m_Atlas = std::move(atlas);
	}

	const HudFont::Glyph* HudFont::Find(uint32_t codepoint) const
	{
		const auto it = std::lower_bound(m_Glyphs.begin(), m_Glyphs.end(), codepoint, [](const Glyph& g, uint32_t c) { return g.Codepoint < c; });
		return it != m_Glyphs.end() && it->Codepoint == codepoint ? &*it : nullptr;
	}

	template<typename Visit>
	float HudFont::Walk(std::string_view text, Visit&& visit) const
	{
		float pen = 0.0f;
		const Glyph* previous = nullptr;
		for (size_t i = 0; i < text.size();)
		{
			const Glyph* glyph = Find(NextCodepoint(text, i));
			if (!glyph)
				glyph = Find('?');
			if (!glyph)
				continue;
			if (previous)
				pen += static_cast<float>(stbtt_GetGlyphKernAdvance(&m_Info->Info, previous->Index, glyph->Index)) * m_Scale;
			visit(*glyph, pen);
			pen += glyph->Advance;
			previous = glyph;
		}
		return pen;
	}

	std::vector<HudFont::Quad> HudFont::Layout(std::string_view text) const
	{
		std::vector<Quad> quads;
		Walk(text, [&](const Glyph& glyph, float pen) {
			if (glyph.Size.x <= 0.0f)
				return;
			// Offsets are from the baseline; the line's y = 0 is the top of a capital.
			const glm::vec2 min(pen + glyph.Offset.x, CapHeight + glyph.Offset.y);
			quads.push_back({ min, min + glyph.Size, glyph.UvMin, glyph.UvMax });
		});
		return quads;
	}

	float HudFont::Width(std::string_view text) const
	{
		return Walk(text, [](const Glyph&, float) {});
	}

}
