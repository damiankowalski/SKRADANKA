#include "pnpch.h"
#include "Penumbra/Asset/Importers.h"

#include "Penumbra/Core/FileSystem.h"

#include <array>
#include <cmath>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_FAILURE_USERMSG
#include <stb_image.h>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace Penumbra {

	namespace {

		// The average colour of 8-bit sRGB pixels in linear light, each weighted by its alpha (a cut-out's holes show
		// nothing).
		glm::vec3 MeanLinearColor(const std::vector<uint8_t>& pixels)
		{
			static const std::array<float, 256> s_Linear = []
			{
				std::array<float, 256> table{};
				for (size_t i = 0; i < table.size(); i++)
				{
					const float c = static_cast<float>(i) / 255.0f;
					table[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
				}
				return table;
			}();
			glm::dvec3 sum{ 0.0 };
			double weight = 0.0;
			for (size_t i = 0; i + 3 < pixels.size(); i += 4)
			{
				const double alpha = pixels[i + 3] / 255.0;
				sum += alpha * glm::dvec3(s_Linear[pixels[i]], s_Linear[pixels[i + 1]], s_Linear[pixels[i + 2]]);
				weight += alpha;
			}
			return weight > 0.0 ? glm::vec3(sum / weight) : glm::vec3(0.0f);
		}

	}

	std::optional<TextureData> TextureImporter::LoadFromMemory(const uint8_t* data, size_t size, std::string& error)
	{
		if (!data || size == 0 || size > static_cast<size_t>(INT32_MAX))
		{
			error = "empty or oversized image buffer";
			return std::nullopt;
		}

		const int length = static_cast<int>(size);
		int width = 0, height = 0, channels = 0;
		TextureData texture;

		if (stbi_is_hdr_from_memory(data, length))
		{
			float* pixels = stbi_loadf_from_memory(data, length, &width, &height, &channels, 4);
			if (!pixels)
			{
				error = stbi_failure_reason();
				return std::nullopt;
			}
			texture.Format = TextureFormat::RGBA32F;
			texture.Pixels.resize(static_cast<size_t>(width) * height * 16);
			std::memcpy(texture.Pixels.data(), pixels, texture.Pixels.size());
			glm::dvec3 sum{ 0.0 };
			const size_t count = static_cast<size_t>(width) * height;
			for (size_t i = 0; i < count; i++)
				sum += glm::dvec3(pixels[i * 4], pixels[i * 4 + 1], pixels[i * 4 + 2]);
			texture.MeanColor = count > 0 ? glm::vec3(sum / static_cast<double>(count)) : glm::vec3(0.0f);
			stbi_image_free(pixels);
		}
		else
		{
			stbi_uc* pixels = stbi_load_from_memory(data, length, &width, &height, &channels, 4);
			if (!pixels)
			{
				error = stbi_failure_reason();
				return std::nullopt;
			}
			texture.Format = TextureFormat::RGBA8;
			texture.Pixels.assign(pixels, pixels + static_cast<size_t>(width) * height * 4);
			stbi_image_free(pixels);
			texture.MeanColor = MeanLinearColor(texture.Pixels);
		}

		texture.Width = static_cast<uint32_t>(width);
		texture.Height = static_cast<uint32_t>(height);
		return texture;
	}

	std::optional<TextureData> TextureImporter::LoadFromFile(const std::filesystem::path& path, std::string& error)
	{
		const std::optional<std::vector<uint8_t>> bytes = FileSystem::ReadBinaryFile(path);
		if (!bytes)
		{
			error = std::format("cannot read '{}'", path.string());
			return std::nullopt;
		}
		std::optional<TextureData> texture = LoadFromMemory(bytes->data(), bytes->size(), error);
		if (!texture)
			error = std::format("'{}': {}", path.string(), error);
		return texture;
	}

	bool TextureImporter::WritePNG(const std::filesystem::path& path, uint32_t width, uint32_t height, const uint8_t* rgba, uint32_t rowPitch)
	{
		int length = 0;
		unsigned char* png = stbi_write_png_to_mem(rgba, static_cast<int>(rowPitch), static_cast<int>(width), static_cast<int>(height), 4, &length);
		if (!png)
			return false;
		const bool ok = FileSystem::WriteBinaryFile(path, png, static_cast<size_t>(length));
		STBIW_FREE(png);
		return ok;
	}

}
