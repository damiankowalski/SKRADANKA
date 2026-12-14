#pragma once

#include "Penumbra/Asset/MeshData.h"
#include "Penumbra/Core/Base.h"

#include <filesystem>
#include <optional>
#include <vector>

// Block compression of 8-bit textures (docs/Rendering.md, "Texture compression"): colour and data textures in BC7,
// normal maps in BC5 (two channels; the shader rebuilds the third). Each texture is compressed once with its mip chain
// and kept in the project's cache (.cache/Textures), keyed by its pixels and its use.

namespace Penumbra {

	// What a texture holds decides how it is filtered and compressed.
	enum class TextureUsage : uint8_t
	{
		Color,  // sRGB colour (albedo, emissive): BC7, sRGB
		Data,   // linear data (metallic/roughness/occlusion): BC7
		Normal, // a tangent-space normal map (x, y in red and green): BC5
		Raw,    // linear, never compressed (the HUD's pictures and font, the sky's map)
	};

	enum class BlockFormat : uint8_t
	{
		BC7,
		BC7_SRGB,
		BC5,
	};

	// A mip chain of 4x4 blocks, 16 bytes each, row by row; level 0 is Width x Height.
	struct CompressedTexture
	{
		BlockFormat Format = BlockFormat::BC7;
		uint32_t Width = 0;
		uint32_t Height = 0;
		std::vector<std::vector<uint8_t>> Levels;
	};

	namespace TextureCompression {

		constexpr uint32_t BlockBytes = 16;
		// Bumped whenever the encoder or its settings change: older cache files are then left unused.
		constexpr uint32_t Version = 1;

		uint32_t MipCount(uint32_t width, uint32_t height);
		uint32_t BlocksAcross(uint32_t pixels);
		// The full mip chain of an RGBA8 texture (a 2x2 box filter; colour in linear light so mips do not darken).
		std::vector<std::vector<uint8_t>> BuildMipChain(const TextureData& texture, bool srgb);

		// 8-bit, with sides a multiple of 4 (the GPU's rule for a block-compressed top level), and a use that compresses.
		bool CanCompress(const TextureData& texture, TextureUsage usage);
		BlockFormat FormatFor(TextureUsage usage);
		// Compresses the texture and its mips, on every core. Requires CanCompress.
		CompressedTexture Compress(const TextureData& texture, TextureUsage usage);
		// Back to RGBA8 (tests, tools): a BC5 texture's blue is 0 and alpha 255.
		std::vector<uint8_t> Decompress(const std::vector<uint8_t>& blocks, uint32_t width, uint32_t height, BlockFormat format);

		// What the cache file is named by: the pixels, the size and the use (and Version).
		uint64_t Key(const TextureData& texture, TextureUsage usage);
		std::filesystem::path CachePath(const std::filesystem::path& cacheDirectory, uint64_t key);
		std::optional<CompressedTexture> ReadCache(const std::filesystem::path& path);
		bool WriteCache(const std::filesystem::path& path, const CompressedTexture& texture);

		// The cached compression of the texture, or a new one written to the cache (empty directory: no cache).
		CompressedTexture GetOrCompress(const TextureData& texture, TextureUsage usage, const std::filesystem::path& cacheDirectory);

	}

}
