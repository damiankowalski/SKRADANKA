#pragma once

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Penumbra {

	struct TextureData;

	// The pixel HUD is laid out for a screen this many lines tall and scaled up on taller ones (a
	// Retina Mac's framebuffer has twice the lines of its window): scripts work in these logical
	// pixels (ui.width() / ui.height()), the renderer multiplies them by the scale. Never below 1.
	inline constexpr float OverlayReferenceHeight = 1080.0f;
	inline float OverlayScaleFor(uint32_t viewportHeight)
	{
		return std::max(1.0f, static_cast<float>(viewportHeight) / OverlayReferenceHeight);
	}

	// Immediate-mode HUD primitives emitted by gameplay scripts each frame and drawn
	// on top of the final image by the scene renderer. Coordinates are in logical pixels
	// (see OverlayScaleFor), origin top-left of the viewport.
	struct OverlayRect
	{
		glm::vec2 Position{ 0.0f };
		glm::vec2 Size{ 0.0f };
		glm::vec4 Color{ 1.0f };
	};

	// A picture on the pixel HUD (ui.image): a texture stretched over the rectangle, multiplied by Color (white
	// keeps it as it is; alpha fades it). UvMin/UvMax pick a part of the texture (an atlas, a crop).
	struct OverlayImage
	{
		glm::vec2 Position{ 0.0f };
		glm::vec2 Size{ 0.0f };
		std::shared_ptr<const TextureData> Texture;
		glm::vec4 Color{ 1.0f };
		glm::vec2 UvMin{ 0.0f };
		glm::vec2 UvMax{ 1.0f };
	};

	// Rectangles and pictures share one layer, drawn in the order the script emitted them (a picture over a panel,
	// a dimming rectangle over a picture); text is drawn above them all.
	struct OverlayQuad
	{
		bool IsImage = false;
		uint32_t Index = 0; // into GetRects() or GetImages()
	};

	struct OverlayText
	{
		glm::vec2 Position{ 0.0f };
		std::string Text;
		float Scale = 2.0f;
		glm::vec4 Color{ 1.0f };
	};

	// World-space HUD: a rectangle or a line of text hanging at a point in the scene, always facing
	// the camera, sized in metres. Unlike the pixel HUD it is depth tested: walls and characters in
	// front of it hide it (a lockpicking bar on a door the thief's own body can cover).
	struct OverlayWorldRect
	{
		glm::vec3 Center{ 0.0f };
		glm::vec2 Size{ 0.1f };
		glm::vec4 Color{ 1.0f };
	};

	struct OverlayWorldText
	{
		glm::vec3 Center{ 0.0f }; // middle of the line
		std::string Text;
		float Height = 0.05f;     // letter height, metres
		glm::vec4 Color{ 1.0f };
	};

	// A named place on the pixel HUD (a button), marked by the script that draws it (ui.mark) so tests can find it:
	// the input driver clicks "Effects" rather than a guessed pixel (Automation/InputScript.h). Draws nothing.
	struct OverlayMark
	{
		std::string Name;
		glm::vec2 Position{ 0.0f };
		glm::vec2 Size{ 0.0f };
	};

	class OverlayList
	{
	public:
		void AddRect(const OverlayRect& rect)
		{
			m_Quads.push_back({ false, static_cast<uint32_t>(m_Rects.size()) });
			m_Rects.push_back(rect);
		}
		void AddImage(const OverlayImage& image)
		{
			m_Quads.push_back({ true, static_cast<uint32_t>(m_Images.size()) });
			m_Images.push_back(image);
		}
		void AddText(const OverlayText& text) { m_Texts.push_back(text); }
		void AddWorldRect(const OverlayWorldRect& rect) { m_WorldRects.push_back(rect); }
		void AddWorldText(const OverlayWorldText& text) { m_WorldTexts.push_back(text); }
		void AddMark(const OverlayMark& mark) { m_Marks.push_back(mark); }
		void Clear()
		{
			m_Rects.clear();
			m_Images.clear();
			m_Quads.clear();
			m_Texts.clear();
			m_WorldRects.clear();
			m_WorldTexts.clear();
			m_Marks.clear();
		}

		// The last mark of that name this frame.
		std::optional<OverlayMark> FindMark(const std::string& name) const
		{
			for (auto it = m_Marks.rbegin(); it != m_Marks.rend(); ++it)
				if (it->Name == name)
					return *it;
			return std::nullopt;
		}
		const std::vector<OverlayMark>& GetMarks() const { return m_Marks; }

		const std::vector<OverlayRect>& GetRects() const { return m_Rects; }
		const std::vector<OverlayImage>& GetImages() const { return m_Images; }
		// Rectangles and pictures in the order they were added.
		const std::vector<OverlayQuad>& GetQuads() const { return m_Quads; }
		const std::vector<OverlayText>& GetTexts() const { return m_Texts; }
		const std::vector<OverlayWorldRect>& GetWorldRects() const { return m_WorldRects; }
		const std::vector<OverlayWorldText>& GetWorldTexts() const { return m_WorldTexts; }

	private:
		std::vector<OverlayRect> m_Rects;
		std::vector<OverlayImage> m_Images;
		std::vector<OverlayQuad> m_Quads;
		std::vector<OverlayText> m_Texts;
		std::vector<OverlayWorldRect> m_WorldRects;
		std::vector<OverlayMark> m_Marks;
		std::vector<OverlayWorldText> m_WorldTexts;
	};

}
