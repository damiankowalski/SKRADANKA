#include "pnpch.h"
#include "Penumbra/Renderer/GpuResourceCache.h"

#include "Penumbra/Project/Project.h"

namespace Penumbra {

	namespace {

		uint64_t TextureKey(const TextureData* texture, TextureUsage usage)
		{
			return (reinterpret_cast<uint64_t>(texture) << 2) | static_cast<uint64_t>(usage);
		}

		nvrhi::Format ToNvrhi(BlockFormat format)
		{
			switch (format)
			{
				case BlockFormat::BC7_SRGB: return nvrhi::Format::BC7_UNORM_SRGB;
				case BlockFormat::BC5: return nvrhi::Format::BC5_UNORM;
				default: return nvrhi::Format::BC7_UNORM;
			}
		}

		nvrhi::TextureHandle CreateSolid(nvrhi::IDevice* device, nvrhi::ICommandList* commandList, const char* name, uint32_t rgba,
			nvrhi::TextureDimension dimension = nvrhi::TextureDimension::Texture2D, uint32_t arraySize = 1)
		{
			nvrhi::TextureDesc desc;
			desc.width = 1;
			desc.height = 1;
			desc.arraySize = arraySize;
			desc.dimension = dimension;
			desc.format = nvrhi::Format::RGBA8_UNORM;
			desc.debugName = name;
			desc.initialState = nvrhi::ResourceStates::ShaderResource;
			desc.keepInitialState = true;
			nvrhi::TextureHandle texture = device->createTexture(desc);
			for (uint32_t slice = 0; slice < arraySize; slice++)
				commandList->writeTexture(texture, slice, 0, &rgba, 4);
			return texture;
		}

	}

	GpuResourceCache::GpuResourceCache(nvrhi::IDevice* device)
		: m_Device(device)
	{
		SetCompression(true);
	}

	void GpuResourceCache::CreateDefaults(nvrhi::ICommandList* commandList)
	{
		m_White = CreateSolid(m_Device, commandList, "White", 0xFFFFFFFFu);
		m_Black = CreateSolid(m_Device, commandList, "Black", 0xFF000000u);
		m_FlatNormal = CreateSolid(m_Device, commandList, "FlatNormal", 0xFFFF8080u);
		m_BlackCube = CreateSolid(m_Device, commandList, "BlackCube", 0xFF000000u, nvrhi::TextureDimension::TextureCube, 6);
	}

	bool GpuResourceCache::SupportsBlockCompression() const
	{
		auto supports = [this](nvrhi::Format format) {
			return (m_Device->queryFormatSupport(format) & nvrhi::FormatSupport::Texture) == nvrhi::FormatSupport::Texture;
		};
		return supports(nvrhi::Format::BC7_UNORM) && supports(nvrhi::Format::BC7_UNORM_SRGB) && supports(nvrhi::Format::BC5_UNORM);
	}

	void GpuResourceCache::SetCompression(bool enabled)
	{
		if (m_CompressionRequested && *m_CompressionRequested == enabled)
			return;
		m_CompressionRequested = enabled;
		m_Compression = enabled && SupportsBlockCompression();
		if (enabled && !m_Compression)
			PN_CORE_WARN("Textures: this GPU cannot sample BC7/BC5; they are uploaded uncompressed");
	}

	nvrhi::TextureHandle GpuResourceCache::Upload(const TextureData& texture, TextureUsage usage, nvrhi::ICommandList* commandList)
	{
		nvrhi::TextureDesc desc;
		desc.width = texture.Width;
		desc.height = texture.Height;
		desc.debugName = "AssetTexture";
		desc.initialState = nvrhi::ResourceStates::ShaderResource;
		desc.keepInitialState = true;

		if (texture.Format == TextureFormat::RGBA32F)
		{
			desc.format = nvrhi::Format::RGBA32_FLOAT;
			nvrhi::TextureHandle handle = m_Device->createTexture(desc);
			if (handle)
				commandList->writeTexture(handle, 0, 0, texture.Pixels.data(), static_cast<size_t>(texture.Width) * texture.GetBytesPerPixel());
			return handle;
		}

		if (m_Compression && TextureCompression::CanCompress(texture, usage))
		{
			// Compressed once and kept in the project's cache (docs/Rendering.md, "Texture compression").
			const std::filesystem::path cacheDirectory = Project::IsLoaded() ? Project::GetProjectDirectory() / ".cache" / "Textures" : std::filesystem::path();
			const CompressedTexture compressed = TextureCompression::GetOrCompress(texture, usage, cacheDirectory);
			desc.format = ToNvrhi(compressed.Format);
			desc.mipLevels = static_cast<uint32_t>(compressed.Levels.size());
			nvrhi::TextureHandle handle = m_Device->createTexture(desc);
			if (!handle)
				return nullptr;
			uint32_t width = compressed.Width;
			for (uint32_t mip = 0; mip < desc.mipLevels; mip++)
			{
				commandList->writeTexture(handle, 0, mip, compressed.Levels[mip].data(),
					static_cast<size_t>(TextureCompression::BlocksAcross(width)) * TextureCompression::BlockBytes);
				width = std::max(width / 2, 1u);
			}
			return handle;
		}

		const bool srgb = usage == TextureUsage::Color;
		const std::vector<std::vector<uint8_t>> levels = TextureCompression::BuildMipChain(texture, srgb);
		desc.mipLevels = static_cast<uint32_t>(levels.size());
		desc.format = srgb ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
		nvrhi::TextureHandle handle = m_Device->createTexture(desc);
		if (!handle)
			return nullptr;
		uint32_t width = texture.Width;
		for (uint32_t mip = 0; mip < desc.mipLevels; mip++)
		{
			commandList->writeTexture(handle, 0, mip, levels[mip].data(), static_cast<size_t>(width) * 4);
			width = std::max(width / 2, 1u);
		}
		return handle;
	}

	nvrhi::ITexture* GpuResourceCache::GetTexture(const TextureData* texture, TextureUsage usage, nvrhi::ICommandList* commandList)
	{
		if (!texture || !texture->IsValid())
			return nullptr;
		const uint64_t key = TextureKey(texture, usage);
		if (const auto it = m_Textures.find(key); it != m_Textures.end())
			return it->second.Texture;
		nvrhi::TextureHandle handle = Upload(*texture, usage, commandList);
		if (!handle)
			return nullptr;
		m_Textures[key] = { handle, nullptr };
		return handle;
	}

	nvrhi::ITexture* GpuResourceCache::GetTexture(const std::shared_ptr<const TextureData>& texture, TextureUsage usage, nvrhi::ICommandList* commandList)
	{
		if (!texture || !texture->IsValid())
			return nullptr;
		const uint64_t key = TextureKey(texture.get(), usage);
		if (const auto it = m_Textures.find(key); it != m_Textures.end())
			return it->second.Texture;
		nvrhi::TextureHandle handle = Upload(*texture, usage, commandList);
		if (!handle)
			return nullptr;
		m_Textures[key] = { handle, texture };
		return handle;
	}

	const GpuMesh* GpuResourceCache::GetMesh(const std::shared_ptr<const MeshData>& mesh, nvrhi::ICommandList* commandList)
	{
		if (!mesh || mesh->Vertices.empty() || mesh->Indices.empty())
			return nullptr;
		if (const auto it = m_Meshes.find(mesh.get()); it != m_Meshes.end())
			return &it->second;

		GpuMesh gpu;
		gpu.Source = mesh;

		nvrhi::BufferDesc vertexDesc;
		vertexDesc.byteSize = mesh->Vertices.size() * sizeof(Vertex);
		vertexDesc.isVertexBuffer = true;
		const bool skinned = mesh->IsSkinned();
		if (skinned)
			vertexDesc.structStride = sizeof(Vertex);
		vertexDesc.debugName = mesh->Name + ".Vertices";
		vertexDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
		vertexDesc.keepInitialState = true;
		gpu.VertexBuffer = m_Device->createBuffer(vertexDesc);

		nvrhi::BufferDesc indexDesc;
		indexDesc.byteSize = mesh->Indices.size() * sizeof(uint32_t);
		indexDesc.isIndexBuffer = true;
		indexDesc.debugName = mesh->Name + ".Indices";
		indexDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
		indexDesc.keepInitialState = true;
		gpu.IndexBuffer = m_Device->createBuffer(indexDesc);

		if (skinned)
		{
			nvrhi::BufferDesc skinDesc;
			skinDesc.byteSize = mesh->SkinVertices.size() * sizeof(SkinVertex);
			skinDesc.structStride = sizeof(SkinVertex);
			skinDesc.debugName = mesh->Name + ".Skin";
			skinDesc.initialState = nvrhi::ResourceStates::ShaderResource;
			skinDesc.keepInitialState = true;
			gpu.SkinBuffer = m_Device->createBuffer(skinDesc);
			if (!gpu.SkinBuffer)
				return nullptr;
		}

		if (!gpu.VertexBuffer || !gpu.IndexBuffer)
			return nullptr;
		commandList->writeBuffer(gpu.VertexBuffer, mesh->Vertices.data(), vertexDesc.byteSize);
		commandList->writeBuffer(gpu.IndexBuffer, mesh->Indices.data(), indexDesc.byteSize);
		if (gpu.SkinBuffer)
			commandList->writeBuffer(gpu.SkinBuffer, mesh->SkinVertices.data(), mesh->SkinVertices.size() * sizeof(SkinVertex));
		return &m_Meshes.emplace(mesh.get(), std::move(gpu)).first->second;
	}

	void GpuResourceCache::CollectGarbage()
	{
		for (auto it = m_Meshes.begin(); it != m_Meshes.end();)
		{
			// A mesh's textures are shared pointers: the sweep below drops them once nothing else holds them.
			if (it->second.Source.use_count() == 1)
				it = m_Meshes.erase(it);
			else
				++it;
		}
		std::erase_if(m_Textures, [](const auto& entry) { return entry.second.Owner && entry.second.Owner.use_count() == 1; });
	}

	void GpuResourceCache::Clear()
	{
		m_Meshes.clear();
		m_Textures.clear();
	}

}
