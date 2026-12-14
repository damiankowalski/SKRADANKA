#include "TestHelpers.h"

#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Asset/TextureCompression.h"
#include "Penumbra/Core/FileSystem.h"

#include <cmath>

using namespace Penumbra;

// Block compression of textures (Asset/TextureCompression): BC7 for colour and data, BC5 for normal maps, compressed
// once with the mip chain and kept in the project's cache. The GPU half is in RendererTests.cpp.

namespace {

	std::filesystem::path DemoTexture(const std::string& name)
	{
		return std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "Assets" / "Textures" / name;
	}

	TextureData Load(const std::filesystem::path& path)
	{
		std::string error;
		std::optional<TextureData> texture = TextureImporter::LoadFromFile(path, error);
		REQUIRE_MESSAGE(texture, error);
		return std::move(*texture);
	}

	// Peak signal-to-noise ratio over the given channels, in decibels.
	double PSNR(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, uint32_t channels)
	{
		double sum = 0.0;
		size_t count = 0;
		for (size_t i = 0; i < a.size(); i += 4)
		{
			for (uint32_t c = 0; c < channels; c++)
			{
				const double d = static_cast<double>(a[i + c]) - static_cast<double>(b[i + c]);
				sum += d * d;
				count++;
			}
		}
		const double mse = sum / static_cast<double>(count);
		return mse <= 0.0 ? 99.0 : 10.0 * std::log10(255.0 * 255.0 / mse);
	}

	glm::vec3 DecodeNormal(const uint8_t* texel)
	{
		const glm::vec2 xy = glm::vec2(texel[0], texel[1]) / 255.0f * 2.0f - 1.0f;
		return glm::vec3(xy, std::sqrt(std::max(1.0f - glm::dot(xy, xy), 0.0f)));
	}

	TextureData Solid(uint32_t width, uint32_t height, uint8_t value)
	{
		TextureData texture;
		texture.Width = width;
		texture.Height = height;
		texture.Pixels.assign(static_cast<size_t>(width) * height * 4, value);
		return texture;
	}

}

TEST_SUITE("Assets")
{
	TEST_CASE("A material sheet in BC7 and BC5: colour and data close to the PNG, normals within a degree or two, every mip")
	{
		const TextureData albedo = Load(DemoTexture("Brick/brick_1001_albedo.png"));
		const TextureData data = Load(DemoTexture("Brick/brick_1001_mr.png"));
		const TextureData normal = Load(DemoTexture("Brick/brick_1001_normal.png"));
		REQUIRE(TextureCompression::CanCompress(albedo, TextureUsage::Color));

		const CompressedTexture color = TextureCompression::Compress(albedo, TextureUsage::Color);
		CHECK(color.Format == BlockFormat::BC7_SRGB);
		REQUIRE(color.Levels.size() == TextureCompression::MipCount(albedo.Width, albedo.Height));
		CHECK(color.Levels.size() == 11); // 1024 down to 1
		// A quarter of the memory of RGBA8: 16 bytes for 16 pixels.
		CHECK(color.Levels[0].size() * 4 == albedo.Pixels.size());
		CHECK(color.Levels.back().size() == TextureCompression::BlockBytes);
		const std::vector<uint8_t> colorBack = TextureCompression::Decompress(color.Levels[0], albedo.Width, albedo.Height, color.Format);
		CHECK(PSNR(albedo.Pixels, colorBack, 3) > 38.0);

		// Each mip is the 8-bit chain's level, compressed.
		const std::vector<std::vector<uint8_t>> chain = TextureCompression::BuildMipChain(albedo, true);
		const std::vector<uint8_t> mip3 = TextureCompression::Decompress(color.Levels[3], albedo.Width >> 3, albedo.Height >> 3, color.Format);
		CHECK(PSNR(chain[3], mip3, 3) > 36.0);

		const CompressedTexture linear = TextureCompression::Compress(data, TextureUsage::Data);
		CHECK(linear.Format == BlockFormat::BC7);
		CHECK(PSNR(data.Pixels, TextureCompression::Decompress(linear.Levels[0], data.Width, data.Height, linear.Format), 3) > 38.0);

		const CompressedTexture normals = TextureCompression::Compress(normal, TextureUsage::Normal);
		CHECK(normals.Format == BlockFormat::BC5);
		const std::vector<uint8_t> normalBack = TextureCompression::Decompress(normals.Levels[0], normal.Width, normal.Height, normals.Format);
		double angleSum = 0.0;
		float angleMax = 0.0f;
		const size_t count = static_cast<size_t>(normal.Width) * normal.Height;
		for (size_t i = 0; i < count; i++)
		{
			const glm::vec3 a = glm::normalize(DecodeNormal(&normal.Pixels[i * 4]));
			const glm::vec3 b = glm::normalize(DecodeNormal(&normalBack[i * 4]));
			const float angle = glm::degrees(std::acos(std::clamp(glm::dot(a, b), -1.0f, 1.0f)));
			angleSum += angle;
			angleMax = std::max(angleMax, angle);
		}
		CHECK(angleSum / static_cast<double>(count) < 1.0);
		CHECK(angleMax < 10.0f);
	}

	TEST_CASE("Cut-outs keep their holes: alpha 0 and 255 survive BC7 exactly")
	{
		TextureData leaves = Solid(64, 64, 200);
		for (uint32_t y = 0; y < 64; y++)
		{
			for (uint32_t x = 0; x < 64; x++)
				leaves.Pixels[(static_cast<size_t>(y) * 64 + x) * 4 + 3] = ((x / 5 + y / 7) % 2) ? 255 : 0;
		}
		const CompressedTexture compressed = TextureCompression::Compress(leaves, TextureUsage::Color);
		const std::vector<uint8_t> back = TextureCompression::Decompress(compressed.Levels[0], 64, 64, compressed.Format);
		size_t flipped = 0;
		for (size_t i = 3; i < back.size(); i += 4)
			flipped += (back[i] >= 128) != (leaves.Pixels[i] >= 128);
		CHECK(flipped == 0);
	}

	TEST_CASE("What is compressed: 8-bit textures whose sides are multiples of 4, never Raw or HDR")
	{
		CHECK(TextureCompression::CanCompress(Solid(8, 4, 1), TextureUsage::Color));
		CHECK_FALSE(TextureCompression::CanCompress(Solid(4, 1, 1), TextureUsage::Color)); // the GPU's rule for a top level
		CHECK_FALSE(TextureCompression::CanCompress(Solid(6, 8, 1), TextureUsage::Data));
		CHECK_FALSE(TextureCompression::CanCompress(Solid(8, 8, 1), TextureUsage::Raw));
		TextureData hdr = Solid(8, 8, 0);
		hdr.Format = TextureFormat::RGBA32F;
		CHECK_FALSE(TextureCompression::CanCompress(hdr, TextureUsage::Color));
		CHECK_FALSE(TextureCompression::CanCompress(TextureData{}, TextureUsage::Color));

		// A 12 x 8 texture's mips: 6 x 4, 3 x 2 (one block, padded), 1 x 1.
		const CompressedTexture small = TextureCompression::Compress(Solid(12, 8, 90), TextureUsage::Data);
		REQUIRE(small.Levels.size() == 4);
		CHECK(small.Levels[0].size() == 3 * 2 * TextureCompression::BlockBytes);
		CHECK(small.Levels[1].size() == 2 * 1 * TextureCompression::BlockBytes);
		CHECK(small.Levels[2].size() == TextureCompression::BlockBytes);
		const std::vector<uint8_t> tiny = TextureCompression::Decompress(small.Levels[2], 3, 2, small.Format);
		CHECK(tiny.size() == 3 * 2 * 4);
		CHECK(std::abs(static_cast<int>(tiny[0]) - 90) <= 1);
	}

	TEST_CASE("The cache: named by pixels and use, read back as written, a damaged file compressed again")
	{
		Test::TemporaryProject project;
		const std::filesystem::path directory = project.GetDirectory() / ".cache" / "Textures";
		TextureData texture = Solid(16, 16, 40);
		texture.Pixels[5] = 220;

		const uint64_t key = TextureCompression::Key(texture, TextureUsage::Color);
		CHECK(key == TextureCompression::Key(texture, TextureUsage::Color));
		CHECK(key != TextureCompression::Key(texture, TextureUsage::Data));
		TextureData other = texture;
		other.Pixels[6] = 221;
		CHECK(key != TextureCompression::Key(other, TextureUsage::Color));
		TextureData wider = Solid(32, 8, 40); // as many bytes, another shape
		wider.Pixels[5] = 220;
		CHECK(key != TextureCompression::Key(wider, TextureUsage::Color));

		const CompressedTexture first = TextureCompression::GetOrCompress(texture, TextureUsage::Color, directory);
		const std::filesystem::path path = TextureCompression::CachePath(directory, key);
		REQUIRE(std::filesystem::exists(path));
		const std::optional<CompressedTexture> read = TextureCompression::ReadCache(path);
		REQUIRE(read);
		CHECK(read->Format == first.Format);
		CHECK(read->Width == 16);
		CHECK(read->Levels == first.Levels);

		// The cached file is what is used: mark it and the mark comes back.
		CompressedTexture marked = first;
		marked.Levels[0][0] ^= 0xFF;
		REQUIRE(TextureCompression::WriteCache(path, marked));
		CHECK(TextureCompression::GetOrCompress(texture, TextureUsage::Color, directory).Levels[0][0] == marked.Levels[0][0]);

		// Cut short or of another version: rejected, compressed again and rewritten.
		const std::vector<uint8_t> cut(10, 0);
		REQUIRE(FileSystem::WriteBinaryFile(path, cut.data(), cut.size()));
		CHECK_FALSE(TextureCompression::ReadCache(path));
		CHECK(TextureCompression::GetOrCompress(texture, TextureUsage::Color, directory).Levels == first.Levels);
		CHECK(TextureCompression::ReadCache(path));

		// Without a cache directory nothing is written.
		CHECK(TextureCompression::GetOrCompress(other, TextureUsage::Color, {}).Levels.size() == 5);
		CHECK_FALSE(std::filesystem::exists(TextureCompression::CachePath(directory, TextureCompression::Key(other, TextureUsage::Color))));
	}
}
