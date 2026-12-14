#include "pnpch.h"
#include "Penumbra/Asset/TextureCompression.h"

#include "Penumbra/Core/FileSystem.h"

#include <bc7decomp.h>
#include <bc7enc.h>
#include <rgbcx.h>

#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <thread>

namespace Penumbra::TextureCompression {

	namespace {

		constexpr uint32_t CacheMagic = 0x43544E50u; // "PNTC"

		const std::array<float, 256>& SRGBTable()
		{
			static const std::array<float, 256> s_Table = []
			{
				std::array<float, 256> table{};
				for (size_t i = 0; i < table.size(); i++)
				{
					const float c = static_cast<float>(i) / 255.0f;
					table[i] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
				}
				return table;
			}();
			return s_Table;
		}

		uint8_t LinearToSRGB(float c)
		{
			const float s = c <= 0.0031308f ? c * 12.92f : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
			return static_cast<uint8_t>(std::clamp(s * 255.0f + 0.5f, 0.0f, 255.0f));
		}

		std::vector<uint8_t> Downsample(const std::vector<uint8_t>& source, uint32_t width, uint32_t height, bool srgb)
		{
			const std::array<float, 256>& linear = SRGBTable();
			const uint32_t outWidth = std::max(width / 2, 1u);
			const uint32_t outHeight = std::max(height / 2, 1u);
			std::vector<uint8_t> result(static_cast<size_t>(outWidth) * outHeight * 4);
			for (uint32_t y = 0; y < outHeight; y++)
			{
				for (uint32_t x = 0; x < outWidth; x++)
				{
					for (uint32_t c = 0; c < 4; c++)
					{
						float sum = 0.0f;
						for (uint32_t dy = 0; dy < 2; dy++)
						{
							for (uint32_t dx = 0; dx < 2; dx++)
							{
								const uint32_t sx = std::min(x * 2 + dx, width - 1);
								const uint32_t sy = std::min(y * 2 + dy, height - 1);
								const uint8_t value = source[(static_cast<size_t>(sy) * width + sx) * 4 + c];
								sum += (srgb && c < 3) ? linear[value] : static_cast<float>(value) / 255.0f;
							}
						}
						const float average = sum * 0.25f;
						result[(static_cast<size_t>(y) * outWidth + x) * 4 + c] =
							(srgb && c < 3) ? LinearToSRGB(average) : static_cast<uint8_t>(std::clamp(average * 255.0f + 0.5f, 0.0f, 255.0f));
					}
				}
			}
			return result;
		}

		void InitEncoders()
		{
			static std::once_flag s_Once;
			std::call_once(s_Once, [] {
				bc7enc_compress_block_init();
				rgbcx::init();
			});
		}

		// The 4x4 block at (bx, by), its pixels past the edge repeating the last row and column (mips under 4 pixels).
		void ReadBlock(const std::vector<uint8_t>& pixels, uint32_t width, uint32_t height, uint32_t bx, uint32_t by, uint8_t* block)
		{
			for (uint32_t y = 0; y < 4; y++)
			{
				const uint32_t sy = std::min(by * 4 + y, height - 1);
				for (uint32_t x = 0; x < 4; x++)
				{
					const uint32_t sx = std::min(bx * 4 + x, width - 1);
					std::memcpy(block + (y * 4 + x) * 4, &pixels[(static_cast<size_t>(sy) * width + sx) * 4], 4);
				}
			}
		}

		std::vector<uint8_t> CompressLevel(const std::vector<uint8_t>& pixels, uint32_t width, uint32_t height, BlockFormat format)
		{
			const uint32_t across = BlocksAcross(width);
			const uint32_t down = BlocksAcross(height);
			std::vector<uint8_t> blocks(static_cast<size_t>(across) * down * BlockBytes);

			bc7enc_compress_block_params params;
			bc7enc_compress_block_params_init(&params);
			if (format == BlockFormat::BC7_SRGB)
				bc7enc_compress_block_params_init_perceptual_weights(&params);
			else
				bc7enc_compress_block_params_init_linear_weights(&params);

			// Rows of blocks shared out over the cores; each row is written by one thread only.
			std::atomic<uint32_t> nextRow{ 0 };
			auto work = [&] {
				std::array<uint8_t, 64> block{};
				for (uint32_t row = nextRow++; row < down; row = nextRow++)
				{
					for (uint32_t column = 0; column < across; column++)
					{
						ReadBlock(pixels, width, height, column, row, block.data());
						uint8_t* out = &blocks[(static_cast<size_t>(row) * across + column) * BlockBytes];
						if (format == BlockFormat::BC5)
							rgbcx::encode_bc5_hq(out, block.data(), 0, 1, 4);
						else
							bc7enc_compress_block(out, block.data(), &params);
					}
				}
			};
			const uint32_t threads = std::clamp(std::thread::hardware_concurrency(), 1u, std::max(down, 1u));
			std::vector<std::thread> pool;
			for (uint32_t i = 1; i < threads; i++)
				pool.emplace_back(work);
			work();
			for (std::thread& thread : pool)
				thread.join();
			return blocks;
		}

		template<typename T>
		void Append(std::vector<uint8_t>& out, const T& value)
		{
			const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
			out.insert(out.end(), bytes, bytes + sizeof(T));
		}

		template<typename T>
		bool Take(const std::vector<uint8_t>& in, size_t& offset, T& value)
		{
			if (offset + sizeof(T) > in.size())
				return false;
			std::memcpy(&value, in.data() + offset, sizeof(T));
			offset += sizeof(T);
			return true;
		}

	}

	uint32_t MipCount(uint32_t width, uint32_t height)
	{
		uint32_t count = 1;
		while ((width | height) > 1)
		{
			width = std::max(width / 2, 1u);
			height = std::max(height / 2, 1u);
			count++;
		}
		return count;
	}

	uint32_t BlocksAcross(uint32_t pixels) { return std::max((pixels + 3) / 4, 1u); }

	std::vector<std::vector<uint8_t>> BuildMipChain(const TextureData& texture, bool srgb)
	{
		std::vector<std::vector<uint8_t>> levels;
		if (!texture.IsValid() || texture.Format != TextureFormat::RGBA8)
			return levels;
		const uint32_t count = MipCount(texture.Width, texture.Height);
		levels.reserve(count);
		levels.push_back(texture.Pixels);
		uint32_t width = texture.Width, height = texture.Height;
		for (uint32_t mip = 1; mip < count; mip++)
		{
			levels.push_back(Downsample(levels.back(), width, height, srgb));
			width = std::max(width / 2, 1u);
			height = std::max(height / 2, 1u);
		}
		return levels;
	}

	bool CanCompress(const TextureData& texture, TextureUsage usage)
	{
		return usage != TextureUsage::Raw && texture.IsValid() && texture.Format == TextureFormat::RGBA8 && texture.Width % 4 == 0 &&
			   texture.Height % 4 == 0;
	}

	BlockFormat FormatFor(TextureUsage usage)
	{
		switch (usage)
		{
			case TextureUsage::Color: return BlockFormat::BC7_SRGB;
			case TextureUsage::Normal: return BlockFormat::BC5;
			default: return BlockFormat::BC7;
		}
	}

	CompressedTexture Compress(const TextureData& texture, TextureUsage usage)
	{
		PN_CORE_ASSERT(CanCompress(texture, usage), "TextureCompression::Compress: an 8-bit texture with sides a multiple of 4");
		InitEncoders();
		CompressedTexture result;
		result.Format = FormatFor(usage);
		result.Width = texture.Width;
		result.Height = texture.Height;
		const std::vector<std::vector<uint8_t>> mips = BuildMipChain(texture, usage == TextureUsage::Color);
		uint32_t width = texture.Width, height = texture.Height;
		for (const std::vector<uint8_t>& level : mips)
		{
			result.Levels.push_back(CompressLevel(level, width, height, result.Format));
			width = std::max(width / 2, 1u);
			height = std::max(height / 2, 1u);
		}
		return result;
	}

	std::vector<uint8_t> Decompress(const std::vector<uint8_t>& blocks, uint32_t width, uint32_t height, BlockFormat format)
	{
		const uint32_t across = BlocksAcross(width);
		const uint32_t down = BlocksAcross(height);
		std::vector<uint8_t> pixels(static_cast<size_t>(width) * height * 4);
		if (blocks.size() < static_cast<size_t>(across) * down * BlockBytes)
			return {};
		InitEncoders();
		std::array<uint8_t, 64> block{};
		for (uint32_t by = 0; by < down; by++)
		{
			for (uint32_t bx = 0; bx < across; bx++)
			{
				const uint8_t* source = &blocks[(static_cast<size_t>(by) * across + bx) * BlockBytes];
				if (format == BlockFormat::BC5)
				{
					for (size_t i = 0; i < 16; i++)
					{
						block[i * 4 + 2] = 0;
						block[i * 4 + 3] = 255;
					}
					rgbcx::unpack_bc5(source, block.data(), 0, 1, 4);
				}
				else
					bc7decomp::unpack_bc7(source, reinterpret_cast<bc7decomp::color_rgba*>(block.data()));
				for (uint32_t y = 0; y < 4 && by * 4 + y < height; y++)
				{
					for (uint32_t x = 0; x < 4 && bx * 4 + x < width; x++)
						std::memcpy(&pixels[((static_cast<size_t>(by) * 4 + y) * width + bx * 4 + x) * 4], &block[(y * 4 + x) * 4], 4);
				}
			}
		}
		return pixels;
	}

	uint64_t Key(const TextureData& texture, TextureUsage usage)
	{
		// 64-bit words mixed by multiplication (fast enough to run over every texture as it loads).
		uint64_t hash = 0x9E3779B97F4A7C15ull ^ (static_cast<uint64_t>(Version) << 32) ^ static_cast<uint64_t>(usage);
		auto mix = [&hash](uint64_t word) {
			hash ^= word;
			hash *= 0xFF51AFD7ED558CCDull;
			hash ^= hash >> 32;
		};
		mix((static_cast<uint64_t>(texture.Width) << 32) | texture.Height);
		const size_t words = texture.Pixels.size() / 8;
		for (size_t i = 0; i < words; i++)
		{
			uint64_t word;
			std::memcpy(&word, texture.Pixels.data() + i * 8, 8);
			mix(word);
		}
		uint64_t tail = 0;
		std::memcpy(&tail, texture.Pixels.data() + words * 8, texture.Pixels.size() - words * 8);
		mix(tail ^ texture.Pixels.size());
		return hash;
	}

	std::filesystem::path CachePath(const std::filesystem::path& cacheDirectory, uint64_t key)
	{
		return cacheDirectory / std::format("{:016x}.pntex", key);
	}

	std::optional<CompressedTexture> ReadCache(const std::filesystem::path& path)
	{
		std::error_code ec;
		if (!std::filesystem::exists(path, ec))
			return std::nullopt;
		const std::optional<std::vector<uint8_t>> bytes = FileSystem::ReadBinaryFile(path);
		if (!bytes)
			return std::nullopt;
		size_t offset = 0;
		uint32_t magic = 0, version = 0, width = 0, height = 0, levels = 0;
		uint8_t format = 0;
		if (!Take(*bytes, offset, magic) || !Take(*bytes, offset, version) || magic != CacheMagic || version != Version ||
			!Take(*bytes, offset, format) || !Take(*bytes, offset, width) || !Take(*bytes, offset, height) || !Take(*bytes, offset, levels) ||
			format > static_cast<uint8_t>(BlockFormat::BC5) || levels != MipCount(width, height) || width == 0 || height == 0)
		{
			PN_CORE_WARN("Texture cache: '{}' is not a texture of this version; compressing again", path.string());
			return std::nullopt;
		}
		CompressedTexture texture;
		texture.Format = static_cast<BlockFormat>(format);
		texture.Width = width;
		texture.Height = height;
		for (uint32_t level = 0; level < levels; level++)
		{
			const size_t size = static_cast<size_t>(BlocksAcross(std::max(width >> level, 1u))) * BlocksAcross(std::max(height >> level, 1u)) * BlockBytes;
			if (offset + size > bytes->size())
			{
				PN_CORE_WARN("Texture cache: '{}' is cut short; compressing again", path.string());
				return std::nullopt;
			}
			texture.Levels.emplace_back(bytes->begin() + static_cast<std::ptrdiff_t>(offset), bytes->begin() + static_cast<std::ptrdiff_t>(offset + size));
			offset += size;
		}
		return texture;
	}

	bool WriteCache(const std::filesystem::path& path, const CompressedTexture& texture)
	{
		std::vector<uint8_t> bytes;
		Append(bytes, CacheMagic);
		Append(bytes, Version);
		Append(bytes, static_cast<uint8_t>(texture.Format));
		Append(bytes, texture.Width);
		Append(bytes, texture.Height);
		Append(bytes, static_cast<uint32_t>(texture.Levels.size()));
		for (const std::vector<uint8_t>& level : texture.Levels)
			bytes.insert(bytes.end(), level.begin(), level.end());
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		// Written under another name and renamed, so a reader never meets half a file.
		const std::filesystem::path temporary = std::filesystem::path(path).concat(std::format(".{}.tmp", std::hash<std::thread::id>{}(std::this_thread::get_id())));
		if (!FileSystem::WriteBinaryFile(temporary, bytes.data(), bytes.size()))
			return false;
		std::filesystem::rename(temporary, path, ec);
		if (ec)
		{
			std::filesystem::remove(temporary, ec);
			return false;
		}
		return true;
	}

	CompressedTexture GetOrCompress(const TextureData& texture, TextureUsage usage, const std::filesystem::path& cacheDirectory)
	{
		std::filesystem::path path;
		if (!cacheDirectory.empty())
		{
			path = CachePath(cacheDirectory, Key(texture, usage));
			if (std::optional<CompressedTexture> cached = ReadCache(path);
				cached && cached->Width == texture.Width && cached->Height == texture.Height && cached->Format == FormatFor(usage))
				return std::move(*cached);
		}
		CompressedTexture compressed = Compress(texture, usage);
		if (!path.empty() && !WriteCache(path, compressed))
			PN_CORE_WARN("Texture cache: cannot write '{}'", path.string());
		return compressed;
	}

}
