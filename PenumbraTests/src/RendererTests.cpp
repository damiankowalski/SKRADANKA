#include <limits>
#include "TestHelpers.h"

#include "Penumbra/AI/FogOfWarSystem.h"
#include "Penumbra/AI/LuminanceProvider.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Asset/TextureCompression.h"
#include "Penumbra/ImGui/ImGuiFonts.h"
#include "Penumbra/ImGui/ImGuiRenderer.h"
#include "Penumbra/Renderer/LevelOfDetail.h"
#include "Penumbra/Renderer/RenderDevice.h"
#include "Penumbra/Renderer/SceneRenderer.h"
#include "Penumbra/Renderer/ShadowSlots.h"
#include "Penumbra/Renderer/TemporalAA.h"
#include "Penumbra/Renderer/VulkanDeviceSelection.h"
#include "Penumbra/Scene/DecalUtils.h"
#include "Penumbra/Scene/RoomUtils.h"
#include "Penumbra/Scene/VariationUtils.h"
#include "Penumbra/Scene/WetnessUtils.h"
#include "Penumbra/UI/Overlay.h"

#include <imgui.h>
#include <map>
#include <nlohmann/json.hpp>
#include <stb_image_write.h>

using namespace Penumbra;

// GPU tests run on WARP (the D3D12 software rasterizer) so they are deterministic and run on
// CI machines without a GPU. The NVRHI validation layer is enabled and must report no errors.
// They use the default graphics API: Vulkan on macOS, and on Windows too with PENUMBRA_GRAPHICS_API=vulkan.

namespace {

	struct RendererFixture
	{
		Test::TemporaryProject Project;
		Scope<RenderDevice> Device;
		Scope<SceneRenderer> Renderer;
		Scene SceneInstance;

		static constexpr uint32_t Width = 320;
		static constexpr uint32_t Height = 180;

		// Without `required`, a missing device leaves Device empty instead of failing the test.
		explicit RendererFixture(GraphicsApi api = GetDefaultGraphicsApi(), bool required = true)
		{
			RenderDeviceSpecification spec;
			spec.Api = api;
			spec.UseWarp = true;
			spec.EnableDebugLayer = true;
			Device = RenderDevice::Create(spec);
			if (!required && !Device)
				return;
			REQUIRE(Device);

			SceneRendererSettings settings;
			settings.CascadeResolution = 512;
			settings.SpotShadowResolution = 256;
			settings.PointShadowResolution = 128;
			// Each frame alone: most tests compare frames pixel for pixel, which the temporal anti-aliasing's jitter and
			// history would blend (its own tests turn it on).
			settings.TemporalAA = false;
			settings.SceneScale = 1.0f; // and full size when they do (the upscaling has its own tests)
			Renderer = CreateScope<SceneRenderer>(*Device, settings);
			Renderer->SetViewportSize(Width, Height);
			SceneInstance.SetAudioDeviceEnabled(false);
		}

		std::vector<uint8_t> RenderFrame(const RenderCamera& camera)
		{
			REQUIRE(Device->BeginFrame());
			Renderer->Render(SceneInstance, camera);
			Device->EndFrame();
			std::vector<uint8_t> pixels;
			uint32_t width = 0, height = 0;
			REQUIRE(Renderer->ReadOutputPixels(pixels, width, height));
			REQUIRE(width == Width);
			REQUIRE(height == Height);
			return pixels;
		}

		static glm::vec3 Pixel(const std::vector<uint8_t>& pixels, uint32_t x, uint32_t y)
		{
			const size_t index = (static_cast<size_t>(y) * Width + x) * 4;
			return glm::vec3(pixels[index], pixels[index + 1], pixels[index + 2]) / 255.0f;
		}

		static glm::uvec2 ToPixel(const RenderCamera& camera, const glm::vec3& world)
		{
			const glm::vec4 clip = camera.Projection * camera.View * glm::vec4(world, 1.0f);
			const glm::vec2 ndc = glm::vec2(clip) / clip.w;
			const glm::vec2 pixel((ndc.x * 0.5f + 0.5f) * Width, (0.5f - ndc.y * 0.5f) * Height);
			return glm::uvec2(glm::clamp(pixel, glm::vec2(0.0f), glm::vec2(Width - 1, Height - 1)));
		}

		RenderCamera Camera() const
		{
			return RenderCamera::Perspective({ 0.0f, 4.0f, 8.0f }, Math::LookRotation(glm::vec3(0.0f, -4.0f, -8.0f)), 60.0f,
				static_cast<float>(Width) / static_cast<float>(Height), 0.1f, 100.0f);
		}
	};

	// Writes a 16x8 equirectangular HDR: bright blue sky above the horizon, dark ground below.
	void WriteSkyHDR(const std::filesystem::path& path)
	{
		std::vector<float> pixels(16 * 8 * 3);
		for (int y = 0; y < 8; y++)
		{
			for (int x = 0; x < 16; x++)
			{
				float* p = &pixels[(static_cast<size_t>(y) * 16 + x) * 3];
				const bool sky = y < 4;
				p[0] = sky ? 0.3f : 0.05f;
				p[1] = sky ? 0.5f : 0.04f;
				p[2] = sky ? 1.2f : 0.03f;
			}
		}
		std::filesystem::create_directories(path.parent_path());
		REQUIRE(stbi_write_hdr(path.string().c_str(), 16, 8, 3, pixels.data()) != 0);
	}

}

TEST_SUITE("Renderer")
{
	TEST_CASE("A lit scene renders correctly on WARP without validation errors")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		WriteSkyHDR(fixture.Project.GetAssetDirectory() / "Environment" / "Sky.hdr");

		Entity environment = scene.CreateEntity("Environment");
		auto& env = environment.AddComponent<EnvironmentComponent>();
		env.EnvironmentMap = "Environment/Sky.hdr";
		env.EnvironmentIntensity = 0.3f;

		Entity sun = scene.CreateEntity("Sun");
		// Low sun behind the cube (as seen from the camera): its shadow falls towards the viewer.
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.3f, -0.6f, 1.0f));
		auto& sunLight = sun.AddComponent<DirectionalLightComponent>();
		sunLight.Intensity = 2.0f;

		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
		Test::CreateBox(scene, "RedCube", { 0.0f, 0.75f, 0.0f }, { 0.75f, 0.75f, 0.75f }, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));

		Entity spot = scene.CreateEntity("Spot");
		spot.Transform().Translation = { 3.0f, 3.0f, 0.0f };
		spot.Transform().Rotation = Math::LookRotation(glm::vec3(0.0f, -1.0f, 0.0f));
		spot.AddComponent<SpotLightComponent>();
		Entity torch = scene.CreateEntity("Torch");
		torch.Transform().Translation = { -3.0f, 1.0f, 0.0f };
		auto& point = torch.AddComponent<PointLightComponent>();
		point.CastShadows = true;
		point.Flicker = 0.2f;

		Entity glass = Test::CreateBox(scene, "Glass", { 2.0f, 0.5f, 2.0f }, glm::vec3(0.5f), glm::vec4(0.2f, 0.8f, 1.0f, 0.4f));
		glass.GetComponent<MaterialComponent>().Translucent = true;
		Entity smoke = scene.CreateEntity("Smoke");
		smoke.Transform().Translation = { -2.0f, 1.0f, 2.0f };
		smoke.AddComponent<SmokeVolumeComponent>().Radius = 1.0f;

		scene.GetOverlay().AddRect({ { 0.0f, 0.0f }, { 20.0f, 20.0f }, { 0.0f, 1.0f, 0.0f, 1.0f } });
		scene.GetOverlay().AddText({ { 30.0f, 4.0f }, "HUD", 2.0f, { 1.0f, 1.0f, 1.0f, 1.0f } });
		fixture.Renderer->GetDebugDraw().Box(glm::vec3(0.0f, 0.75f, 0.0f), glm::vec3(0.8f), glm::quat(1, 0, 0, 0), { 1, 1, 0, 1 });

		fixture.RenderFrame(fixture.Camera()); // first frame builds the IBL maps
		CHECK(fixture.Renderer->GetStatistics().ShadowViews >= 4 + 1 + 6); // cascades + spot + point cube faces, all new
		const std::vector<uint8_t> pixels = fixture.RenderFrame(fixture.Camera()); // steady state (IBL built)

		const SceneRendererStatistics& stats = fixture.Renderer->GetStatistics();
		CHECK(stats.Lights == 3);
		CHECK(stats.ShadowMaps == 2);   // the spot and the torch keep their maps
		CHECK(stats.ShadowViews == 4); // nothing moved: only the sun's cascades (they follow the camera) are drawn again
		CHECK(stats.DrawCalls > 0);
		CHECK(fixture.Device->GetErrorCount() == 0);

		// HUD rectangle is drawn verbatim in the top-left corner.
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 5, 5), glm::vec3(0.0f, 1.0f, 0.0f), 0.02f));

		// The red cube is red.
		const RenderCamera camera = fixture.Camera();
		const glm::uvec2 cubePixel = RendererFixture::ToPixel(camera, { 0.0f, 1.5f, 0.0f }); // sunlit top face
		const glm::vec3 cube = RendererFixture::Pixel(pixels, cubePixel.x, cubePixel.y);
		CHECK(cube.r > cube.g * 2.0f);
		CHECK(cube.r > 0.2f);

		// The cube's shadow darkens the ground in front of it compared with open ground beside it.
		const glm::uvec2 shadowPixel = RendererFixture::ToPixel(camera, { 0.5f, 0.0f, 1.6f });
		const glm::uvec2 litPixel = RendererFixture::ToPixel(camera, { -3.0f, 0.0f, 1.6f });
		const float shadowed = Math::Luminance(RendererFixture::Pixel(pixels, shadowPixel.x, shadowPixel.y));
		const float lit = Math::Luminance(RendererFixture::Pixel(pixels, litPixel.x, litPixel.y));
		CHECK(shadowed < lit * 0.8f);

		// The sky at the top of the image shows the blue environment.
		const glm::vec3 sky = RendererFixture::Pixel(pixels, RendererFixture::Width - 10, 3);
		CHECK(sky.b > sky.r);

		// PENUMBRA_TEST_OUTPUT=<dir> keeps the rendered image for inspection.
		std::filesystem::path screenshot = fixture.Project.GetDirectory() / "screenshot.png";
		if (const char* outputDirectory = std::getenv("PENUMBRA_TEST_OUTPUT"))
			screenshot = std::filesystem::path(outputDirectory) / "RendererLitScene.png";
		CHECK(fixture.Renderer->SaveScreenshot(screenshot));
		CHECK(std::filesystem::file_size(screenshot) > 100);
	}

	TEST_CASE("Skinned meshes are posed on the GPU and parts can be hidden")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		fixture.Project.WriteAsset("Models/Bar.gltf", Test::MakeSkinnedGltf());
		AssetManager::Clear();

		Entity bar = scene.CreateEntity("Bar");
		bar.AddComponent<MeshComponent>().Mesh = "Models/Bar.gltf";
		auto& material = bar.AddComponent<MaterialComponent>();
		material.BaseColor = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
		material.EmissiveColor = glm::vec3(1.0f, 0.0f, 0.0f);
		material.EmissiveIntensity = 2.0f;
		auto& animator = bar.AddComponent<AnimatorComponent>();

		const RenderCamera camera = fixture.Camera();
		auto isRed = [&](const std::vector<uint8_t>& pixels, const glm::vec3& world) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, world);
			const glm::vec3 color = RendererFixture::Pixel(pixels, pixel.x, pixel.y);
			return color.r > 0.3f && color.r > color.g * 2.0f;
		};

		// No clip: the bind pose, standing upright.
		std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		CHECK(isRed(pixels, { 0.0f, 1.75f, 0.0f }));
		CHECK_FALSE(isRed(pixels, { -0.8f, 1.0f, 0.0f }));
		const uint32_t drawsWithHat = fixture.Renderer->GetStatistics().DrawCalls;

		// "Bend" at its end: the upper half lies along -x. The skinned vertex buffer feeds the
		// prepass, forward and shadow passes alike.
		animator.Clip = "Bend";
		animator.RuntimeClip = "Bend";
		animator.RuntimeTime = 1.0f;
		pixels = fixture.RenderFrame(camera);
		CHECK_FALSE(isRed(pixels, { 0.0f, 1.75f, 0.0f }));
		CHECK(isRed(pixels, { -0.8f, 1.0f, 0.0f }));
		CHECK(isRed(pixels, { 0.0f, 0.3f, 0.0f })); // the lower half stays put

		// Hidden nodes are not drawn at all.
		bar.GetComponent<MeshComponent>().HiddenNodes = { "Hat" };
		fixture.RenderFrame(camera);
		CHECK(fixture.Renderer->GetStatistics().DrawCalls < drawsWithHat);
		CHECK(fixture.Device->GetErrorCount() == 0);

		if (const char* outputDirectory = std::getenv("PENUMBRA_TEST_OUTPUT"))
			CHECK(fixture.Renderer->SaveScreenshot(std::filesystem::path(outputDirectory) / "RendererSkinned.png"));
		AssetManager::Clear();
	}

	TEST_CASE("A mesh draws the material variant its Mesh component names, else the file's own materials")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		nlohmann::json gltf = nlohmann::json::parse(Test::MakeSkinnedGltf());
		auto glowing = [](const char* name, const glm::vec3& color) {
			return nlohmann::json{ { "name", name }, { "pbrMetallicRoughness", { { "baseColorFactor", { color.r, color.g, color.b, 1.0 } } } },
				{ "emissiveFactor", { color.r, color.g, color.b } } };
		};
		gltf["materials"] = { glowing("Red", { 1.0f, 0.0f, 0.0f }), glowing("Green", { 0.0f, 1.0f, 0.0f }) };
		gltf["extensionsUsed"] = { "KHR_materials_variants" };
		gltf["extensions"]["KHR_materials_variants"]["variants"] = { { { "name", "Green" } } };
		nlohmann::json& body = gltf["meshes"][0]["primitives"][0];
		body["material"] = 0;
		body["extensions"]["KHR_materials_variants"]["mappings"] = { { { "material", 1 }, { "variants", { 0 } } } };
		fixture.Project.WriteAsset("Models/Bar.gltf", gltf.dump());
		AssetManager::Clear();

		Entity bar = scene.CreateEntity("Bar");
		MeshComponent& mesh = bar.AddComponent<MeshComponent>();
		mesh.Mesh = "Models/Bar.gltf";
		bar.AddComponent<AnimatorComponent>();

		const RenderCamera camera = fixture.Camera();
		const glm::uvec2 pixel = RendererFixture::ToPixel(camera, { 0.0f, 1.0f, 0.0f });
		auto colorNow = [&]() {
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			return RendererFixture::Pixel(pixels, pixel.x, pixel.y);
		};
		glm::vec3 color = colorNow();
		CHECK(color.r > color.g * 2.0f);
		mesh.Variant = "Green";
		color = colorNow();
		CHECK(color.g > color.r * 2.0f);
		mesh.Variant = "Purple"; // not in the file: its own materials
		color = colorNow();
		CHECK(color.r > color.g * 2.0f);
		CHECK(fixture.Device->GetErrorCount() == 0);
		AssetManager::Clear();
	}

	TEST_CASE("A skinned mesh draws the shapes its Mesh component blends in")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		fixture.Project.WriteAsset("Models/Leaning.gltf", Test::MakeSkinnedGltf(true));
		AssetManager::Clear();

		Entity bar = scene.CreateEntity("Bar");
		MeshComponent& mesh = bar.AddComponent<MeshComponent>();
		mesh.Mesh = "Models/Leaning.gltf";
		mesh.HiddenNodes = { "Hat" };
		auto& material = bar.AddComponent<MaterialComponent>();
		material.BaseColor = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
		material.EmissiveColor = glm::vec3(1.0f, 0.0f, 0.0f);
		material.EmissiveIntensity = 2.0f;
		bar.AddComponent<AnimatorComponent>();

		const RenderCamera camera = fixture.Camera();
		auto isRed = [&](const std::vector<uint8_t>& pixels, const glm::vec3& world) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, world);
			const glm::vec3 color = RendererFixture::Pixel(pixels, pixel.x, pixel.y);
			return color.r > 0.3f && color.r > color.g * 2.0f;
		};
		std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		CHECK(isRed(pixels, { 0.0f, 1.9f, 0.0f }));
		CHECK_FALSE(isRed(pixels, { 0.95f, 1.9f, 0.0f }));

		// "Lean" at full weight: the top leans a metre to +x, the bottom stays.
		mesh.Shapes = { { "Lean", 1.0f } };
		pixels = fixture.RenderFrame(camera);
		CHECK_FALSE(isRed(pixels, { 0.0f, 1.9f, 0.0f }));
		CHECK(isRed(pixels, { 0.95f, 1.9f, 0.0f }));
		CHECK(isRed(pixels, { 0.0f, 0.3f, 0.0f }));

		// Back to none, and a name the file does not have changes nothing.
		mesh.Shapes = { { "Slouch", 1.0f } };
		pixels = fixture.RenderFrame(camera);
		CHECK(isRed(pixels, { 0.0f, 1.9f, 0.0f }));
		CHECK(fixture.Device->GetErrorCount() == 0);
		AssetManager::Clear();
	}

	TEST_CASE("Rendering without environment, lights or meshes is valid")
	{
		RendererFixture fixture;
		const std::vector<uint8_t> pixels = fixture.RenderFrame(fixture.Camera());
		CHECK(fixture.Device->GetErrorCount() == 0);
		CHECK(pixels.size() == static_cast<size_t>(RendererFixture::Width) * RendererFixture::Height * 4);

		fixture.Renderer->SetViewportSize(64, 64);
		CHECK(fixture.Renderer->GetViewportWidth() == 64);
	}

	TEST_CASE("The UI draws at the framebuffer's density: on Retina (2x) a clip rectangle in window units covers twice the pixels")
	{
		RendererFixture fixture;
		nvrhi::IDevice* device = fixture.Device->GetDevice();
		constexpr uint32_t width = 200, height = 100; // a 100x50 window at 2x
		nvrhi::TextureHandle target = device->createTexture(nvrhi::TextureDesc()
				.setDimension(nvrhi::TextureDimension::Texture2D)
				.setWidth(width)
				.setHeight(height)
				.setFormat(nvrhi::Format::RGBA8_UNORM)
				.setIsRenderTarget(true)
				.setClearValue(nvrhi::Color(0.0f))
				.setInitialState(nvrhi::ResourceStates::RenderTarget)
				.setKeepInitialState(true)
				.setDebugName("UiTarget"));
		nvrhi::FramebufferHandle framebuffer = device->createFramebuffer(nvrhi::FramebufferDesc().addColorAttachment(target));
		nvrhi::CommandListHandle commandList = device->createCommandList();
		commandList->open();
		commandList->clearTextureFloat(target, nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f));
		commandList->close();
		device->executeCommandList(commandList);

		ImGui::CreateContext();
		ImGuiIO& io = ImGui::GetIO();
		io.IniFilename = nullptr;
		io.DisplaySize = ImVec2(100.0f, 50.0f);
		io.DisplayFramebufferScale = ImVec2(2.0f, 2.0f);
		CHECK(ImGuiFonts::Load(io));
		CHECK(ImGuiFonts::Monospace() != nullptr);
		{
			ImGuiRenderer renderer(device);
			ImGui::NewFrame();
			ImDrawList* draw = ImGui::GetForegroundDrawList();
			draw->PushClipRect(ImVec2(10.0f, 10.0f), ImVec2(20.0f, 20.0f));
			draw->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(100.0f, 50.0f), IM_COL32_WHITE);
			draw->PopClipRect();
			ImGui::TextUnformatted("Sharp"); // the fonts bake into the atlas texture the renderer uploads
			ImGui::Render();
			renderer.Render(ImGui::GetDrawData(), framebuffer);
			device->waitForIdle();
			renderer.Shutdown();
		}
		ImGui::DestroyContext();

		nvrhi::TextureDesc stagingDesc = target->getDesc();
		stagingDesc.isRenderTarget = false;
		stagingDesc.initialState = nvrhi::ResourceStates::CopyDest;
		nvrhi::StagingTextureHandle staging = device->createStagingTexture(stagingDesc, nvrhi::CpuAccessMode::Read);
		commandList->open();
		commandList->copyTexture(staging, nvrhi::TextureSlice(), target, nvrhi::TextureSlice());
		commandList->close();
		device->executeCommandList(commandList);
		device->waitForIdle();
		size_t rowPitch = 0;
		const auto* data = static_cast<const uint8_t*>(device->mapStagingTexture(staging, nvrhi::TextureSlice(), nvrhi::CpuAccessMode::Read, &rowPitch));
		REQUIRE(data);
		auto red = [&](uint32_t x, uint32_t y) { return data[y * rowPitch + x * 4]; };
		// Window units 10..20 are pixels 20..40.
		CHECK(red(30, 30) > 200);
		CHECK(red(21, 21) > 200);
		CHECK(red(39, 39) > 200);
		CHECK(red(15, 15) < 50); // inside the unscaled rectangle: drawn there before the fix
		CHECK(red(45, 30) < 50);
		CHECK(red(30, 45) < 50);
		device->unmapStagingTexture(staging);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A window screenshot fails cleanly when there is no window")
	{
		RendererFixture fixture;
		std::vector<uint8_t> pixels;
		uint32_t width = 0, height = 0;
		CHECK_FALSE(fixture.Device->ReadBackBuffer(pixels, width, height));
		CHECK(pixels.empty());
	}

	TEST_CASE("The GPU time of a frame and the video memory in use are measured for the performance overlay")
	{
		RendererFixture fixture;
		CHECK_FALSE(fixture.Renderer->GetGpuTimeMs().has_value()); // nothing rendered yet
		// Results arrive frames later; a few frames are always enough.
		for (int frame = 0; frame < 8; ++frame)
			fixture.RenderFrame(fixture.Camera());
		fixture.Device->WaitForIdle();
		fixture.RenderFrame(fixture.Camera());
		REQUIRE(fixture.Renderer->GetGpuTimeMs().has_value());
		CHECK(*fixture.Renderer->GetGpuTimeMs() >= 0.0f);
		CHECK(*fixture.Renderer->GetGpuTimeMs() < 10000.0f);
		// The same frame by pass: each part of the frame, together no more than the whole (timestamps round a little).
		const std::optional<GpuPassTimes> passTimes = fixture.Renderer->GetGpuPassTimesMs();
		REQUIRE(passTimes.has_value());
		float passes = 0.0f;
		for (float milliseconds : *passTimes)
		{
			CHECK(milliseconds >= 0.0f);
			passes += milliseconds;
		}
		CHECK(passes <= *fixture.Renderer->GetGpuTimeMs() + 0.05f);
		CHECK(std::string(GetGpuPassName(GpuPass::Lighting)) == "lighting");
		CHECK(fixture.Device->GetErrorCount() == 0);

		VideoMemoryInfo memory;
		if (fixture.Device->QueryVideoMemory(memory)) // the driver may not tell
		{
			CHECK(memory.BudgetBytes > 0);
			if (memory.HasUsage)
				CHECK(memory.UsedBytes <= memory.BudgetBytes * 2);
		}
	}

	TEST_CASE("Shadow maps go to the lamps whose light reaches the view, nearest first; the rest are left out")
	{
		const RenderCamera camera = RenderCamera::Perspective(glm::vec3(0.0f), glm::quat(1, 0, 0, 0), 60.0f, 1.0f, 0.1f, 100.0f);
		const Frustum frustum(camera.Projection * camera.View);
		const std::vector<ShadowCandidate> candidates = {
			{ 0, { 0.0f, 0.0f, -9.0f }, 4.0f },  // ahead, 9 m
			{ 1, { 0.0f, 0.0f, 12.0f }, 4.0f },  // behind, its light never reaches the view
			{ 2, { 0.0f, 0.0f, 2.0f }, 4.0f },   // behind the eye but its light does (2 m)
			{ 3, { 30.0f, 0.0f, -5.0f }, 4.0f }, // far to the side
			{ 4, { 0.0f, 0.0f, -5.0f }, 4.0f },  // ahead, 5 m
			{ 5, { 3.0f, 0.0f, -4.0f }, 4.0f },  // ahead to the right, 5 m: ties with 4 and goes after it
		};
		const ShadowSlotAssignment two = AssignShadowSlots(candidates, frustum, glm::vec3(0.0f), 2);
		CHECK(two.Shadowed == std::vector<size_t>{ 2, 4 });
		CHECK(two.Overflow == 2); // 5 and 0 are in view but find no map
		std::vector<size_t> leftOut = two.LeftOut;
		std::sort(leftOut.begin(), leftOut.end());
		CHECK(leftOut == std::vector<size_t>{ 0, 1, 3, 5 });

		const ShadowSlotAssignment eight = AssignShadowSlots(candidates, frustum, glm::vec3(0.0f), 8);
		CHECK(eight.Shadowed == std::vector<size_t>{ 2, 4, 5, 0 });
		CHECK(eight.Overflow == 0);
		CHECK(eight.LeftOut.size() == 2);
	}

	TEST_CASE("The shadow map cache: a lamp keeps its slot while it keeps a map; newcomers take the slots longest unused")
	{
		std::vector<ShadowCacheSlot> cache(3);
		CHECK(AssignCacheSlots({ 11, 22 }, cache, 1) == std::vector<uint32_t>{ 0, 1 });
		cache[0].Pose = cache[0].Content = 5; // drawn
		CHECK(AssignCacheSlots({ 22, 11 }, cache, 2) == std::vector<uint32_t>{ 1, 0 }); // nearest first changed: slots did not
		CHECK(cache[0].Content == 5);                                                  // and the drawn map is kept
		CHECK(AssignCacheSlots({ 33, 11 }, cache, 3) == std::vector<uint32_t>{ 2, 0 }); // 33 takes the free slot
		CHECK(cache[2].Lamp == 33);
		CHECK(cache[2].Content == 0); // nothing drawn for it yet
		// 44 comes: the slot unused longest (22's, last used in frame 2) is cleared for it.
		CHECK(AssignCacheSlots({ 44, 33 }, cache, 4) == std::vector<uint32_t>{ 1, 2 });
		CHECK(cache[1].Lamp == 44);
		CHECK(cache[1].Pose == 0);
	}

	TEST_CASE("Ambient occlusion dims a lamp's light in the crease where a wall meets the floor, not on the open floor")
	{
		// The owner, 2026-12-17: in the lamp-lit tavern the corners were as bright as the open walls, because SSAO only
		// dimmed the sky's ambient light. SSAODirect lets it dim the lamps' light too.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		environment.FogDensity = 0.0f;
		environment.SSAOEnabled = true;
		environment.SSAORadius = 1.0f;
		environment.SSAOIntensity = 2.0f;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.5f, -2.0f }, { 4.0f, 1.5f, 0.1f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 2.0f, 0.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 6.0f;
		light.Range = 8.0f;
		light.Flicker = 0.0f;
		scene.OnRuntimeStart();

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const glm::vec3 eye(0.0f, 1.6f, 2.5f);
		// Looking at the foot of the wall from 2.5 m out, the lamp above the floor between.
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::normalize(glm::vec3(0.0f, 0.3f, -1.9f) - eye)),
			60.0f, aspect, 0.1f, 50.0f);
		const glm::uvec2 crease = RendererFixture::ToPixel(camera, { 0.0f, 0.04f, -1.85f });
		const glm::uvec2 open = RendererFixture::ToPixel(camera, { 0.0f, 0.0f, 0.6f });
		auto brightness = [&](float direct) {
			environment.SSAODirect = direct;
			fixture.RenderFrame(camera);
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			return std::pair(Math::Luminance(RendererFixture::Pixel(pixels, crease.x, crease.y)),
				Math::Luminance(RendererFixture::Pixel(pixels, open.x, open.y)));
		};
		const auto [creaseLit, openLit] = brightness(0.0f);
		const auto [creaseDimmed, openDimmed] = brightness(1.0f);
		CAPTURE(creaseLit);
		CAPTURE(creaseDimmed);
		CAPTURE(openLit);
		CAPTURE(openDimmed);
		CHECK(creaseLit > 0.05f);
		CHECK(creaseDimmed < creaseLit * 0.85f);   // the crease darkens
		CHECK(openDimmed > openLit * 0.95f);       // the open floor stays as it was
	}

	TEST_CASE("Contact shadows: a small box casts a sharp shadow beside it under a lamp with no shadow map; the open floor is untouched")
	{
		// The owner approved contact shadows (2026-12-17, Roadmap): a tankard, a foot or a crate grounded under any lamp,
		// not only the few with shadow maps. Here the lamp has none, low to the side, so the box's shadow lies on the
		// floor right beside it.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		environment.FogDensity = 0.0f;
		environment.SSAOEnabled = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 4.0f, 0.5f, 4.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Test::CreateBox(scene, "Box", { 0.0f, 0.1f, 0.0f }, { 0.1f, 0.1f, 0.1f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 1.2f, 0.35f, 0.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 3.0f;
		light.Range = 6.0f;
		light.Flicker = 0.0f;
		light.CastShadows = false;
		scene.OnRuntimeStart();

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const glm::vec3 eye(0.0f, 0.9f, 0.9f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::normalize(glm::vec3(0.0f, 0.0f, 0.0f) - eye)),
			60.0f, aspect, 0.05f, 20.0f);
		const glm::uvec2 beside = RendererFixture::ToPixel(camera, { -0.16f, 0.0f, 0.0f }); // behind the box from the lamp
		const glm::uvec2 open = RendererFixture::ToPixel(camera, { -0.16f, 0.0f, 0.35f });  // as far from the lamp, in the open
		auto brightness = [&](float length) {
			environment.ContactShadowLength = length;
			fixture.RenderFrame(camera);
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			return std::pair(Math::Luminance(RendererFixture::Pixel(pixels, beside.x, beside.y)),
				Math::Luminance(RendererFixture::Pixel(pixels, open.x, open.y)));
		};
		const auto [besideOff, openOff] = brightness(0.0f);
		const auto [besideOn, openOn] = brightness(0.25f);
		CAPTURE(besideOff);
		CAPTURE(besideOn);
		CAPTURE(openOff);
		CAPTURE(openOn);
		CHECK(besideOff > 0.05f);                     // without them the lamp lights the floor behind the box
		CHECK(besideOn < besideOff * 0.5f);           // with them the box shades it
		CHECK(openOn > openOff * 0.95f);              // the open floor stays as it was
		CHECK(openOn < openOff * 1.05f);
	}

	TEST_CASE("Quality levels: named, Medium is the renderer's default, and switching remakes the shadow maps without breaking the picture")
	{
		// The owner chose the target (2026-12-20): High is an RTX 3060 at 1080p, Medium the M1 Pro at 60 fps.
		CHECK(RenderQualityFromName("HIGH") == RenderQuality::High);
		CHECK_FALSE(RenderQualityFromName("best"));
		for (RenderQuality quality : AllRenderQualities)
			CHECK(RenderQualityFromName(RenderQualityName(quality)) == quality);
		SceneRendererSettings medium;
		ApplyRenderQuality(RenderQuality::Medium, medium);
		const SceneRendererSettings defaults;
		CHECK(medium.CascadeResolution == defaults.CascadeResolution);
		CHECK(medium.SpotShadowResolution == defaults.SpotShadowResolution);
		CHECK(medium.PointShadowResolution == defaults.PointShadowResolution);
		CHECK(medium.FogGridWidth == defaults.FogGridWidth);
		CHECK(medium.ShadowDistance == defaults.ShadowDistance);
		CHECK(medium.TemporalAA == defaults.TemporalAA);
		CHECK(medium.HighShadows == defaults.HighShadows);
		CHECK_FALSE(medium.HighShadows);
		CHECK(medium.SceneScale == defaults.SceneScale);
		SceneRendererSettings low = defaults, high = defaults;
		ApplyRenderQuality(RenderQuality::Low, low);
		ApplyRenderQuality(RenderQuality::High, high);
		CHECK(low.PointShadowResolution < medium.PointShadowResolution);
		CHECK(high.CascadeResolution > medium.CascadeResolution);
		CHECK(high.HighShadows);
		CHECK(high.EyeMapResolution == medium.EyeMapResolution); // the fog of war is gameplay: the same at every level

		// The picture before and after switching up and back: a lit, shadowed floor, alike at Medium after the round trip.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>().BloomIntensity = 0.0f;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 4.0f, 0.5f, 4.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Test::CreateBox(scene, "Box", { 0.0f, 0.5f, 0.0f }, { 0.5f, 0.5f, 0.5f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 1.5f, 2.0f, 1.5f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 4.0f;
		light.Range = 8.0f;
		light.Flicker = 0.0f;
		scene.OnRuntimeStart();
		const RenderCamera camera = fixture.Camera();
		fixture.RenderFrame(camera);
		const std::vector<uint8_t> before = fixture.RenderFrame(camera);
		fixture.Renderer->SetQuality(RenderQuality::High);
		CHECK(fixture.Renderer->GetSettings().Quality == RenderQuality::High);
		CHECK(fixture.Renderer->GetSettings().PointShadowResolution == high.PointShadowResolution);
		fixture.RenderFrame(camera);
		const std::vector<uint8_t> atHigh = fixture.RenderFrame(camera);
		fixture.Renderer->SetQuality(RenderQuality::Medium);
		fixture.RenderFrame(camera);
		const std::vector<uint8_t> after = fixture.RenderFrame(camera);
		const glm::uvec2 shaded = RendererFixture::ToPixel(camera, { -0.8f, 0.0f, -0.8f }); // behind the box from the lamp
		const glm::uvec2 lit = RendererFixture::ToPixel(camera, { 1.0f, 0.0f, 2.0f });
		for (const std::vector<uint8_t>* pixels : { &before, &atHigh, &after })
			CHECK(Math::Luminance(RendererFixture::Pixel(*pixels, shaded.x, shaded.y)) < 0.5f * Math::Luminance(RendererFixture::Pixel(*pixels, lit.x, lit.y)));
		CHECK(Math::Luminance(RendererFixture::Pixel(after, lit.x, lit.y)) == doctest::Approx(Math::Luminance(RendererFixture::Pixel(before, lit.x, lit.y))).epsilon(0.02));
	}

	TEST_CASE("Per-copy variation: copies of one box differ in shade by their place, drawn together, and the guards read each as drawn")
	{
		// The owner approved per-copy variation (2026-12-17, Roadmap): a row of crates must not look stamped out. Six
		// copies of one box under an even ambient light: alike without variation, apart with it, in as many draw calls.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.6f);
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		environment.FogDensity = 0.0f;
		environment.SSAOEnabled = false;
		environment.ContactShadowLength = 0.0f;
		std::vector<Entity> boxes;
		for (int i = 0; i < 6; i++)
			boxes.push_back(Test::CreateBox(scene, "Box", { -2.5f + static_cast<float>(i), 0.3f, 2.0f }, { 0.3f, 0.3f, 0.3f },
				glm::vec4(0.4f, 0.4f, 0.4f, 1.0f)));
		scene.OnRuntimeStart();
		const RenderCamera camera = fixture.Camera();
		auto shades = [&]() {
			fixture.RenderFrame(camera);
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			std::vector<glm::vec3> result;
			for (Entity box : boxes)
			{
				const glm::uvec2 top = RendererFixture::ToPixel(camera, box.Transform().Translation + glm::vec3(0.0f, 0.3f, 0.0f));
				result.push_back(RendererFixture::Pixel(pixels, top.x, top.y));
			}
			return result;
		};

		const std::vector<glm::vec3> plain = shades();
		const uint32_t plainDraws = fixture.Renderer->GetStatistics().DrawCalls;
		for (Entity box : boxes)
			box.GetComponent<MeshComponent>().Variation = 1.0f;
		const std::vector<glm::vec3> varied = shades();
		CHECK(fixture.Renderer->GetStatistics().DrawCalls == plainDraws); // still drawn together

		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		float lightest = 0.0f, darkest = 10.0f;
		for (size_t i = 0; i < boxes.size(); i++)
		{
			CAPTURE(i);
			CHECK(Math::Luminance(plain[i]) == doctest::Approx(Math::Luminance(plain[0])).epsilon(0.01));
			const CopyVariation v = VariationAt(boxes[i].Transform().Translation, 1.0f);
			const float ratio = Math::Luminance(varied[i]) / Math::Luminance(plain[i]);
			CAPTURE(v.Shade);
			CAPTURE(ratio);
			// Lighter where the copy is lighter, darker where darker (the tone curve bends the ratio, not its side).
			if (v.Shade > 0.03f)
				CHECK(ratio > 1.0f);
			if (v.Shade < -0.03f)
				CHECK(ratio < 1.0f);
			// Warmer: redder than blue.
			if (v.Warmth > 0.03f)
				CHECK(varied[i].r > varied[i].b);
			if (v.Warmth < -0.03f)
				CHECK(varied[i].r < varied[i].b);
			lightest = std::max(lightest, ratio);
			darkest = std::min(darkest, ratio);
			// The guards read the copy's albedo as drawn.
			CHECK(provider.GetSurface(boxes[i].GetUUID()).Albedo ==
				  doctest::Approx(Math::Luminance(glm::vec3(0.4f)) * VariationAlbedo(v)).epsilon(0.001));
		}
		CHECK(lightest - darkest > 0.1f); // the row is visibly uneven
	}

	TEST_CASE("Sixteen shadowed lamps in view all light the floor, and the light gem agrees with the picture under each")
	{
		// The renderer used to give its shadow maps to the eight nearest lamps and leave the rest dark, while the guards
		// (and the gem) counted them all: under the far lamps the thief was lit for one and dark on screen. Sixteen lamps
		// of four strengths in a grid, each lighting a spot of floor beside it where a thief stands; a wall hides four of
		// those spots from their lamps. Both must say the same: which spots are lit, and which brighter.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		environment.FogDensity = 0.0f;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		struct Spot
		{
			Entity Thief;
			glm::vec3 Floor;
			float Intensity;
			bool Walled;
		};
		std::vector<Spot> spots;
		for (int i = 0; i < 4; i++)
		{
			for (int j = 0; j < 4; j++)
			{
				const glm::vec3 position(-9.0f + 6.0f * static_cast<float>(i), 2.5f, -9.0f + 6.0f * static_cast<float>(j));
				Entity lamp = scene.CreateEntity("Lamp");
				lamp.Transform().Translation = position;
				auto& light = lamp.AddComponent<PointLightComponent>();
				light.Intensity = 3.0f + 2.0f * static_cast<float>(j);
				light.Range = 4.5f;
				light.Flicker = 0.0f;
				light.CastShadows = true;
				const bool walled = i == 0;
				if (walled)
					Test::CreateBox(scene, "Wall", position + glm::vec3(0.8f, -1.0f, 0.0f), { 0.1f, 1.5f, 1.0f });
				Entity thief = scene.CreateEntity("Thief");
				thief.Transform().Translation = { position.x + 1.6f, 0.0f, position.z };
				thief.AddComponent<PerceptionTargetComponent>();
				spots.push_back({ thief, { position.x + 1.6f, 0.0f, position.z }, light.Intensity, walled });
			}
		}
		scene.OnRuntimeStart();
		Test::Simulate(scene, 0.3f); // perception updates the bodies' light

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const glm::quat down = Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.0003f));
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 30.0f, 0.01f }, down, 60.0f, aspect, 0.5f, 100.0f);
		fixture.RenderFrame(above);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(above);
		const SceneRendererStatistics& stats = fixture.Renderer->GetStatistics();
		CHECK(stats.ShadowMaps == 16);
		CHECK(stats.LeftOutLamps == 0);

		float darkest = 1.0f, brightestWalled = 0.0f, highestWalledLevel = 0.0f, lowestLitLevel = 1e9f;
		std::map<float, std::pair<float, float>> byIntensity; // open spots: intensity -> (picture, gem level), averaged
		std::map<float, int> counts;
		for (const Spot& spot : spots)
		{
			const glm::uvec2 pixel = RendererFixture::ToPixel(above, spot.Floor);
			const float picture = Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
			const float level = spot.Thief.GetComponent<PerceptionTargetComponent>().RuntimeLightLevel;
			CAPTURE(spot.Floor);
			CAPTURE(picture);
			CAPTURE(level);
			if (spot.Walled)
			{
				brightestWalled = std::max(brightestWalled, picture);
				highestWalledLevel = std::max(highestWalledLevel, level);
			}
			else
			{
				darkest = std::min(darkest, picture);
				lowestLitLevel = std::min(lowestLitLevel, level);
				byIntensity[spot.Intensity].first += picture;
				byIntensity[spot.Intensity].second += level;
				counts[spot.Intensity]++;
			}
		}
		// Every open spot is lit on screen and for the guards; every walled one dark for both.
		CHECK(darkest > brightestWalled + 0.03f);
		CHECK(lowestLitLevel > 10.0f * std::max(highestWalledLevel, 1e-4f));
		// The brighter the lamp, the brighter the floor on screen and the higher the gem.
		float previousPicture = 0.0f, previousLevel = 0.0f;
		for (const auto& [intensity, sums] : byIntensity)
		{
			const float picture = sums.first / static_cast<float>(counts[intensity]);
			const float level = sums.second / static_cast<float>(counts[intensity]);
			CAPTURE(intensity);
			CHECK(picture > previousPicture);
			CHECK(level > previousLevel);
			previousPicture = picture;
			previousLevel = level;
		}
		CHECK(fixture.Device->GetErrorCount() == 0);
		scene.OnRuntimeStop();
	}

	TEST_CASE("A lamp's map: still casters drawn once, movers drawn over a copy of them, a mover at rest joins the still layer")
	{
		ShadowCacheSlot slot;
		// Never drawn: in full, whatever the budget.
		CHECK(UpdateShadowSlot(slot, { 7, 100, 0 }, false) == ShadowRefresh::Full);
		CHECK(slot.Pose == 7);
		CHECK(slot.Content == 100);
		CHECK(UpdateShadowSlot(slot, { 7, 100, 0 }, true) == ShadowRefresh::None);
		// The thief walks into its reach: only the copy and his body, every frame he moves, budget or not.
		CHECK(UpdateShadowSlot(slot, { 7, 100, 55 }, false) == ShadowRefresh::Moving);
		CHECK(UpdateShadowSlot(slot, { 7, 100, 56 }, false) == ShadowRefresh::Moving);
		CHECK(UpdateShadowSlot(slot, { 7, 100, 56 }, false) == ShadowRefresh::None);
		// He leaves: one more copy takes him off the map.
		CHECK(UpdateShadowSlot(slot, { 7, 100, 0 }, false) == ShadowRefresh::Moving);
		CHECK(slot.Moving == 0);
		// A door comes to rest: the still layer is drawn again when the budget allows, meanwhile the map stays.
		CHECK(UpdateShadowSlot(slot, { 7, 101, 0 }, false) == ShadowRefresh::None);
		CHECK(slot.Content == 100);
		CHECK(UpdateShadowSlot(slot, { 7, 101, 0 }, true) == ShadowRefresh::Full);
		CHECK(slot.Content == 101);
		// The lamp itself moved (carried): in full at once.
		CHECK(UpdateShadowSlot(slot, { 8, 101, 0 }, false) == ShadowRefresh::Full);
	}

	TEST_CASE("Shadow motion: a mesh is a mover while it moves and for a while after, then joins the still casters")
	{
		ShadowMotion motion;
		const glm::mat4 here(1.0f);
		const glm::mat4 there = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
		CHECK_FALSE(motion.Update(1, here, 1)); // first seen: still (a level's props never count as moving)
		CHECK_FALSE(motion.Update(1, here, 2));
		CHECK(motion.Update(1, there, 3));        // moved
		CHECK(motion.Update(1, there, 3 + ShadowMotion::SettleFrames - 1));
		CHECK_FALSE(motion.Update(1, there, 3 + ShadowMotion::SettleFrames)); // at rest long enough
		CHECK_FALSE(motion.Update(2, here, 100));
		motion.Prune(100 + ShadowMotion::SettleFrames + 1);
		CHECK(motion.Size() == 0); // neither seen lately
	}

	TEST_CASE("A shadow map is drawn once and kept; a box moved in the lamp's reach has its shadow drawn again")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.7f, 0.7f, 0.7f, 1.0f));
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 2.5f, 0.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 10.0f;
		light.Range = 6.0f;
		light.Flicker = 0.0f;
		light.CastShadows = true;
		Entity box = Test::CreateBox(scene, "Box", { 1.0f, 0.5f, 0.0f }, { 0.25f, 0.5f, 0.25f });

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const glm::quat down = Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f));
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 9.0f, 0.01f }, down, 60.0f, aspect, 0.5f, 100.0f);
		const glm::uvec2 right = RendererFixture::ToPixel(above, { 1.75f, 0.0f, 0.0f });
		const glm::uvec2 left = RendererFixture::ToPixel(above, { -1.75f, 0.0f, 0.0f });
		auto at = [&](const std::vector<uint8_t>& pixels, glm::uvec2 p) {
			return Math::Luminance(RendererFixture::Pixel(pixels, p.x, p.y));
		};

		std::vector<uint8_t> pixels = fixture.RenderFrame(above);
		CHECK(fixture.Renderer->GetStatistics().ShadowViews == 6); // the lamp's six faces, new
		pixels = fixture.RenderFrame(above);
		CHECK(fixture.Renderer->GetStatistics().ShadowViews == 0); // kept
		CHECK(at(pixels, right) + 0.1f < at(pixels, left));      // the box's shadow falls to the right

		box.Transform().Translation = { 0.0f, 0.5f, 1.0f };
		pixels = fixture.RenderFrame(above);
		// It starts to move: the still layer is drawn once more without it (it was in it), the box over a copy of it.
		CHECK(fixture.Renderer->GetStatistics().ShadowViews == 6);
		box.Transform().Translation = { -1.0f, 0.5f, 0.0f };
		pixels = fixture.RenderFrame(above);
		// It keeps moving: only the copy of the still layer (the ground) and the box drawn over it.
		CHECK(fixture.Renderer->GetStatistics().ShadowViews == 0);
		// Only the faces it stands in or has left, not the lamp's whole cube.
		CHECK(fixture.Renderer->GetStatistics().ShadowCopies >= 1);
		CHECK(fixture.Renderer->GetStatistics().ShadowCopies < 6);
		CHECK(at(pixels, left) + 0.1f < at(pixels, right)); // and the shadow went with the box, none left behind
		const float leftMoving = at(pixels, left), rightMoving = at(pixels, right);

		// At rest, the box joins the still layer: drawn in full once, then kept; the picture does not change.
		uint32_t views = 0, copies = 0;
		for (uint64_t frame = 0; frame <= ShadowMotion::SettleFrames + 2; frame++)
		{
			pixels = fixture.RenderFrame(above);
			views += fixture.Renderer->GetStatistics().ShadowViews;
			copies += fixture.Renderer->GetStatistics().ShadowCopies;
		}
		CHECK(views == 6);
		CHECK(copies == 0); // at rest: the moving layer was the same every frame
		CHECK(fixture.Renderer->GetStatistics().ShadowViews == 0);
		CHECK(at(pixels, left) == doctest::Approx(leftMoving).epsilon(0.02));
		CHECK(at(pixels, right) == doctest::Approx(rightMoving).epsilon(0.02));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Instancing: copies of one mesh are one draw call, each copy in its own place and its own colour")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// Sixteen cubes in a grid, red and blue by turns (MaterialComponent per entity), on black ground, lit from above.
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.2f, -1.0f, 0.1f));
		auto& light = sun.AddComponent<DirectionalLightComponent>();
		light.Intensity = 3.0f;
		light.CastShadows = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
		std::vector<std::pair<glm::vec3, bool>> cubes;
		for (int i = 0; i < 16; i++)
		{
			const glm::vec3 position((i % 4) * 1.5f - 2.25f, 0.25f, (i / 4) * 1.5f - 2.25f);
			const bool red = (i + i / 4) % 2 == 0;
			Test::CreateBox(scene, "Cube" + std::to_string(i), position, glm::vec3(0.25f),
				red ? glm::vec4(1.0f, 0.0f, 0.0f, 1.0f) : glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
			cubes.emplace_back(position, red);
		}
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const glm::quat down = Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f));
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 9.0f, 0.01f }, down, 60.0f, aspect, 0.5f, 100.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(above);

		// The ground is a cube too: all seventeen in one call for the prepass and one for the lighting (no shadow maps).
		CHECK(fixture.Renderer->GetStatistics().DrawCalls == 2);
		CHECK(fixture.Renderer->GetStatistics().Triangles == 2 * 17 * 12);
		for (const auto& [position, red] : cubes)
		{
			const glm::uvec2 at = RendererFixture::ToPixel(above, position + glm::vec3(0.0f, 0.25f, 0.0f));
			const glm::vec3 colour = RendererFixture::Pixel(pixels, at.x, at.y);
			CAPTURE(position);
			CHECK((red ? colour.r - colour.b : colour.b - colour.r) > 0.4f); // its own colour, not its neighbour's
		}
		// Between the cubes: the grey-black ground, no copy drawn where it does not stand.
		const glm::uvec2 gap = RendererFixture::ToPixel(above, { 0.0f, 0.0f, 0.0f });
		const glm::vec3 ground = RendererFixture::Pixel(pixels, gap.x, gap.y);
		CHECK(std::abs(ground.r - ground.b) < 0.1f);

		// One call per copy (the earlier way) draws the same picture.
		fixture.Renderer->GetSettings().Instancing = false;
		const std::vector<uint8_t> oneByOne = fixture.RenderFrame(above);
		CHECK(fixture.Renderer->GetStatistics().DrawCalls == 2 * 17);
		CHECK(fixture.Renderer->GetStatistics().Triangles == 2 * 17 * 12);
		CHECK(oneByOne == pixels);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Alpha-tested materials: a sheet's transparent half is cut out on screen and in its shadow; both sides are drawn")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// The sun from up and to the side: the canopy's shadow falls a metre beyond its +x edge, onto bare ground.
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(1.0f, -1.0f, 0.0f));
		auto& light = sun.AddComponent<DirectionalLightComponent>();
		light.Intensity = 3.0f;
		light.CastShadows = true;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.7f, 0.7f, 0.7f, 1.0f));

		// A 4 x 1 texture: its first half fully transparent, its second opaque. The plane's u runs along +z.
		std::vector<uint8_t> texels(4 * 4, 255);
		texels[3] = 0;
		texels[7] = 0;
		REQUIRE(TextureImporter::WritePNG(fixture.Project.GetAssetDirectory() / "Textures" / "Holes.png", 4, 1, texels.data(), 16));
		Entity canopy = scene.CreateEntity("Canopy");
		canopy.Transform().Translation = { 0.0f, 1.0f, 0.0f };
		canopy.Transform().Scale = { 4.0f, 1.0f, 4.0f };
		canopy.AddComponent<MeshComponent>().Mesh = "builtin:plane";
		auto& material = canopy.AddComponent<MaterialComponent>();
		material.BaseColor = glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
		material.EmissiveColor = glm::vec3(1.0f, 0.0f, 0.0f);
		material.EmissiveIntensity = 1.0f; // red from either side, lit or not
		material.AlbedoTexture = "Textures/Holes.png";

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 9.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 60.0f,
			aspect, 0.5f, 100.0f);
		const glm::uvec2 solid = RendererFixture::ToPixel(above, { 0.0f, 1.0f, 1.2f });
		const glm::uvec2 hole = RendererFixture::ToPixel(above, { 0.0f, 1.0f, -1.2f });
		const glm::uvec2 shadowUnderSolid = RendererFixture::ToPixel(above, { 2.5f, 0.0f, 1.2f });
		const glm::uvec2 shadowUnderHole = RendererFixture::ToPixel(above, { 2.5f, 0.0f, -1.2f });
		auto redness = [](const glm::vec3& c) { return c.r - std::max(c.g, c.b); };
		auto brightness = [](const glm::vec3& c) { return Math::Luminance(c); };

		// Opaque (no cutoff): the whole sheet is red and its whole shadow dark.
		std::vector<uint8_t> pixels = fixture.RenderFrame(above);
		CHECK(redness(RendererFixture::Pixel(pixels, solid.x, solid.y)) > 0.5f);
		CHECK(redness(RendererFixture::Pixel(pixels, hole.x, hole.y)) > 0.5f);
		const float shadowed = brightness(RendererFixture::Pixel(pixels, shadowUnderSolid.x, shadowUnderSolid.y));
		CHECK(brightness(RendererFixture::Pixel(pixels, shadowUnderHole.x, shadowUnderHole.y)) == doctest::Approx(shadowed).epsilon(0.05));

		// Alpha tested: the transparent half is gone, the ground shows through it and is lit through it.
		material.AlphaCutoff = 0.5f;
		pixels = fixture.RenderFrame(above);
		CHECK(redness(RendererFixture::Pixel(pixels, solid.x, solid.y)) > 0.5f);
		const glm::vec3 throughHole = RendererFixture::Pixel(pixels, hole.x, hole.y);
		CHECK(redness(throughHole) < 0.05f);
		CHECK(brightness(throughHole) > 0.1f); // the grey ground, lit by the sun through the hole
		CHECK(brightness(RendererFixture::Pixel(pixels, shadowUnderSolid.x, shadowUnderSolid.y)) == doctest::Approx(shadowed).epsilon(0.05));
		CHECK(brightness(RendererFixture::Pixel(pixels, shadowUnderHole.x, shadowUnderHole.y)) > shadowed + 0.1f);

		// From below, a one-sided sheet shows nothing (its back is culled); a double-sided one its red half.
		const RenderCamera below = RenderCamera::Perspective({ 0.0f, 0.2f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, 1.0f, -0.001f)), 60.0f,
			aspect, 0.1f, 100.0f);
		const glm::uvec2 solidFromBelow = RendererFixture::ToPixel(below, { 0.0f, 1.0f, 0.8f });
		const glm::uvec2 holeFromBelow = RendererFixture::ToPixel(below, { 0.0f, 1.0f, -0.8f });
		material.AlphaCutoff = 0.0f;
		pixels = fixture.RenderFrame(below);
		CHECK(redness(RendererFixture::Pixel(pixels, solidFromBelow.x, solidFromBelow.y)) < 0.05f);
		material.DoubleSided = true;
		pixels = fixture.RenderFrame(below);
		CHECK(redness(RendererFixture::Pixel(pixels, solidFromBelow.x, solidFromBelow.y)) > 0.5f);
		CHECK(redness(RendererFixture::Pixel(pixels, holeFromBelow.x, holeFromBelow.y)) > 0.5f);
		material.AlphaCutoff = 0.5f;
		pixels = fixture.RenderFrame(below);
		CHECK(redness(RendererFixture::Pixel(pixels, solidFromBelow.x, solidFromBelow.y)) > 0.5f);
		CHECK(redness(RendererFixture::Pixel(pixels, holeFromBelow.x, holeFromBelow.y)) < 0.05f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Compressed textures look as the 8-bit ones: a lit, normal-mapped sheet in BC7 and BC5, kept in the cache")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.05f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.6f, -1.0f, 0.3f));
		sun.AddComponent<DirectionalLightComponent>().Intensity = 3.0f;

		// A 64 x 64 colour gradient with a checker, and bumps in the normal map; each written twice, so the second
		// pair is a new upload once compression is switched on.
		std::vector<uint8_t> albedo(64 * 64 * 4), normal(64 * 64 * 4);
		for (uint32_t y = 0; y < 64; y++)
		{
			for (uint32_t x = 0; x < 64; x++)
			{
				uint8_t* a = &albedo[(y * 64 + x) * 4];
				const bool dark = ((x / 8) + (y / 8)) % 2 == 0;
				a[0] = static_cast<uint8_t>(60 + x * 2 - (dark ? 40 : 0));
				a[1] = static_cast<uint8_t>(80 + y * 2 - (dark ? 40 : 0));
				a[2] = 120;
				a[3] = 255;
				const glm::vec2 slope(std::sin(x * 0.4f) * 0.4f, std::cos(y * 0.3f) * 0.4f);
				const glm::vec3 n = glm::normalize(glm::vec3(slope, 1.0f));
				uint8_t* m = &normal[(y * 64 + x) * 4];
				m[0] = static_cast<uint8_t>((n.x * 0.5f + 0.5f) * 255.0f + 0.5f);
				m[1] = static_cast<uint8_t>((n.y * 0.5f + 0.5f) * 255.0f + 0.5f);
				m[2] = static_cast<uint8_t>((n.z * 0.5f + 0.5f) * 255.0f + 0.5f);
				m[3] = 255;
			}
		}
		const std::filesystem::path textures = fixture.Project.GetAssetDirectory() / "Textures";
		for (const char* name : { "Plain", "Packed" })
		{
			REQUIRE(TextureImporter::WritePNG(textures / std::format("{}_albedo.png", name), 64, 64, albedo.data(), 64 * 4));
			REQUIRE(TextureImporter::WritePNG(textures / std::format("{}_normal.png", name), 64, 64, normal.data(), 64 * 4));
		}
		Entity sheet = scene.CreateEntity("Sheet");
		sheet.Transform().Scale = { 4.0f, 1.0f, 4.0f };
		sheet.AddComponent<MeshComponent>().Mesh = "builtin:plane";
		auto& material = sheet.AddComponent<MaterialComponent>();
		material.AlbedoTexture = "Textures/Plain_albedo.png";
		material.NormalTexture = "Textures/Plain_normal.png";

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 3.5f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 60.0f,
			aspect, 0.1f, 100.0f);
		REQUIRE(fixture.Renderer);
		fixture.Renderer->GetSettings().TextureCompression = false;
		const std::vector<uint8_t> plain = fixture.RenderFrame(above);

		const std::filesystem::path cache = fixture.Project.GetDirectory() / ".cache" / "Textures";
		fixture.Renderer->GetSettings().TextureCompression = true;
		material.AlbedoTexture = "Textures/Packed_albedo.png";
		material.NormalTexture = "Textures/Packed_normal.png";
		const std::vector<uint8_t> packed = fixture.RenderFrame(above);
		CHECK(fixture.Device->GetErrorCount() == 0);

		double difference = 0.0, brightness = 0.0;
		for (size_t i = 0; i < plain.size(); i += 4)
		{
			for (size_t c = 0; c < 3; c++)
			{
				difference += std::abs(static_cast<double>(plain[i + c]) - static_cast<double>(packed[i + c]));
				brightness += plain[i + c];
			}
		}
		const double channels = static_cast<double>(plain.size() / 4 * 3);
		CHECK(brightness / channels > 40.0); // the sheet is lit and fills the view
		CHECK(difference / channels < 2.0);   // under 2 levels of 255 on average

		// Compressed (every D3D12 GPU, WARP and Apple silicon sample BC7 and BC5) and kept in the project's cache: the
		// albedo (BC7, sRGB) and the normal map (BC5); the plain pair was never compressed.
		std::error_code ec;
		size_t files = 0;
		for (const auto& entry : std::filesystem::directory_iterator(cache, ec))
			files += entry.path().extension() == ".pntex";
		CHECK(files == 2);
	}

	TEST_CASE("Levels of detail: a prop far away is drawn from its lighter files, and not at all past its draw distance")
	{
		RendererFixture fixture;
		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.3f, -0.6f, -1.0f));
		// From behind the eye: the keg's near side lit, on black (no sky).
		auto& light = sun.AddComponent<DirectionalLightComponent>();
		light.Intensity = 3.0f;
		light.CastShadows = false;
		// PropGen's keg: 304 triangles, 172 at LOD1, 38 at LOD2 (the files next to it).
		const std::string kegPath = "Models/Props/barrel/barrel_keg.glb";
		Entity keg = scene.CreateEntity("Keg");
		keg.AddComponent<MeshComponent>().Mesh = kegPath;
		const auto full = AssetManager::GetMesh(kegPath);
		REQUIRE(full);
		const uint32_t fullTriangles = static_cast<uint32_t>(full->Indices.size() / 3);
		const uint32_t lightestTriangles = static_cast<uint32_t>(AssetManager::GetMeshLevel(kegPath, 2)->Indices.size() / 3);

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 0.25f, 0.0f }, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 60.0f, aspect, 0.1f, 500.0f);
		auto placeAt = [&](float distance) {
			keg.Transform().Translation = glm::vec3(0.0f, 0.0f, -distance);
			return SelectLevelOfDetail(ScreenHeightShare(full->Bounds, scene.GetWorldTransform(keg), camera.Position, camera.Projection));
		};
		const glm::uvec2 center = RendererFixture::ToPixel(camera, { 0.0f, 0.25f, -15.0f });
		const glm::uvec2 beside = RendererFixture::ToPixel(camera, { 3.0f, 0.25f, -15.0f });
		const SceneRendererStatistics& statistics = fixture.Renderer->GetStatistics();

		// Near: full detail (a prepass and a lighting pass: each triangle twice).
		REQUIRE(placeAt(3.0f) == 0);
		fixture.RenderFrame(camera);
		CHECK(statistics.LighterObjects == 0);
		CHECK(statistics.Triangles == 2 * fullTriangles);

		// 15 m: the lighter file, the keg still where it stands, its colour much as at full detail.
		REQUIRE(placeAt(15.0f) == 1);
		const std::vector<uint8_t> lighter = fixture.RenderFrame(camera);
		CHECK(statistics.LighterObjects == 1);
		CHECK(statistics.Triangles < 2 * fullTriangles);
		fixture.Renderer->GetSettings().LevelsOfDetail = false;
		const std::vector<uint8_t> detailed = fixture.RenderFrame(camera);
		CHECK(statistics.LighterObjects == 0);
		CHECK(statistics.Triangles == 2 * fullTriangles);
		fixture.Renderer->GetSettings().LevelsOfDetail = true;
		const glm::vec3 kegColour = RendererFixture::Pixel(lighter, center.x, center.y);
		const glm::vec3 sky = RendererFixture::Pixel(lighter, beside.x, beside.y);
		CHECK(glm::length(kegColour - sky) > 0.1f);
		CHECK(glm::length(kegColour - RendererFixture::Pixel(detailed, center.x, center.y)) < 0.1f);

		// 30 m: the lightest; 250 m: not drawn at all.
		REQUIRE(placeAt(30.0f) == 2);
		fixture.RenderFrame(camera);
		CHECK(statistics.LighterObjects == 1);
		CHECK(statistics.Triangles == 2 * lightestTriangles);
		REQUIRE(placeAt(250.0f) == -1);
		fixture.RenderFrame(camera);
		CHECK(statistics.Triangles == 0);
		CHECK(statistics.CulledObjects == 1);

		// A lamp beside the keg keeps its shadow map while the eye walks away and the keg turns lighter: its still layer
		// knows the keg by its model and place, not by the level it is drawn at.
		placeAt(8.0f);
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.5f, 1.0f, -8.0f };
		auto& lampLight = lamp.AddComponent<PointLightComponent>();
		lampLight.Range = 3.0f;
		lampLight.Flicker = 0.0f;
		lampLight.CastShadows = true;
		auto eyeAt = [&](float z) {
			return RenderCamera::Perspective({ 0.0f, 0.25f, z }, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), 60.0f, aspect, 0.1f, 500.0f);
		};
		fixture.RenderFrame(eyeAt(4.0f)); // 12 m: LOD1
		CHECK(statistics.LighterObjects == 1);
		CHECK(statistics.ShadowViews == 6); // the lamp's six faces, new
		fixture.RenderFrame(eyeAt(-4.0f)); // 4 m: full detail
		CHECK(statistics.LighterObjects == 0);
		CHECK(statistics.ShadowViews == 0); // kept
		fixture.RenderFrame(eyeAt(20.0f)); // 28 m: LOD2
		CHECK(statistics.LighterObjects == 1);
		CHECK(statistics.ShadowViews == 0);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Frustum culling")
	{
		const RenderCamera camera = RenderCamera::Perspective(glm::vec3(0.0f), glm::quat(1, 0, 0, 0), 60.0f, 1.0f, 0.1f, 100.0f);
		const Frustum frustum(camera.Projection * camera.View);
		CHECK(frustum.IntersectsSphere({ 0.0f, 0.0f, -10.0f }, 1.0f));
		CHECK_FALSE(frustum.IntersectsSphere({ 0.0f, 0.0f, 10.0f }, 1.0f));
		CHECK_FALSE(frustum.IntersectsSphere({ 0.0f, 0.0f, -200.0f }, 1.0f));
		BoundingBox box;
		box.Expand(glm::vec3(-0.5f));
		box.Expand(glm::vec3(0.5f));
		CHECK(frustum.IntersectsBox(box, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -5.0f))));
		CHECK_FALSE(frustum.IntersectsBox(box, glm::translate(glm::mat4(1.0f), glm::vec3(50.0f, 0.0f, -5.0f))));
	}
}

TEST_SUITE("Renderer")
{
	TEST_CASE("Direct3D 12 and Vulkan render the same picture")
	{
		// Needs both APIs: Windows with a Vulkan driver. CI's GPU-less Windows has no Vulkan device, and
		// macOS has no D3D12; there the other renderer tests cover the one API that exists.
		if (!RenderDevice::IsGraphicsApiAvailable(GraphicsApi::D3D12))
			return;
		RendererFixture vulkan(GraphicsApi::Vulkan, false);
		if (!vulkan.Device)
		{
			MESSAGE("No Vulkan device: D3D12/Vulkan comparison skipped");
			return;
		}
		RendererFixture d3d12(GraphicsApi::D3D12);

		auto build = [](RendererFixture& fixture) {
			Scene& scene = fixture.SceneInstance;
			WriteSkyHDR(fixture.Project.GetAssetDirectory() / "Environment" / "Sky.hdr");
			Entity environment = scene.CreateEntity("Environment");
			auto& env = environment.AddComponent<EnvironmentComponent>();
			env.EnvironmentMap = "Environment/Sky.hdr";
			env.EnvironmentIntensity = 0.3f;
			Entity sun = scene.CreateEntity("Sun");
			sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.3f, -0.6f, 1.0f));
			sun.AddComponent<DirectionalLightComponent>().Intensity = 2.0f;
			Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
			Test::CreateBox(scene, "RedCube", { 0.0f, 0.75f, 0.0f }, { 0.75f, 0.75f, 0.75f }, glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
			Entity spot = scene.CreateEntity("Spot");
			spot.Transform().Translation = { 3.0f, 3.0f, 0.0f };
			spot.Transform().Rotation = Math::LookRotation(glm::vec3(0.0f, -1.0f, 0.0f));
			spot.AddComponent<SpotLightComponent>();
			scene.GetOverlay().AddRect({ { 0.0f, 0.0f }, { 20.0f, 20.0f }, { 0.0f, 1.0f, 0.0f, 1.0f } });
			fixture.RenderFrame(fixture.Camera()); // builds the IBL maps
			return fixture.RenderFrame(fixture.Camera());
		};
		const std::vector<uint8_t> a = build(d3d12);
		const std::vector<uint8_t> b = build(vulkan);
		REQUIRE(a.size() == b.size());

		// Same orientation, colours and lighting: per-pixel differences stay small on average (WARP and a
		// GPU round and filter shadows a little differently), and nearly no pixel is far off.
		double total = 0.0;
		size_t farOff = 0;
		for (size_t i = 0; i < a.size(); i += 4)
		{
			int worst = 0;
			for (size_t c = 0; c < 3; c++)
			{
				const int difference = std::abs(static_cast<int>(a[i + c]) - static_cast<int>(b[i + c]));
				total += difference;
				worst = std::max(worst, difference);
			}
			if (worst > 48)
				farOff++;
		}
		const size_t pixelCount = a.size() / 4;
		const double meanDifference = total / (pixelCount * 3.0) / 255.0;
		CHECK(meanDifference < 0.02);
		CHECK(farOff < pixelCount / 100);
		CHECK(RendererFixture::Pixel(b, 5, 5).g > 0.95f); // the HUD in the top-left corner: not upside down
		CHECK(vulkan.Device->GetErrorCount() == 0);
		CHECK(d3d12.Device->GetErrorCount() == 0);
		if (const char* outputDirectory = std::getenv("PENUMBRA_TEST_OUTPUT"))
			CHECK(vulkan.Renderer->SaveScreenshot(std::filesystem::path(outputDirectory) / "RendererVulkan.png"));
	}

	TEST_CASE("Flames render as warm fire and disappear when disabled")
	{
		RendererFixture fixture;
		Entity fire = fixture.SceneInstance.CreateEntity("Fire");
		auto& flame = fire.AddComponent<FlameComponent>();
		flame.Height = 2.0f;
		flame.Radius = 0.6f;
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.0f, 3.0f }, glm::quat(1, 0, 0, 0), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 50.0f);

		auto brightestWarmth = [&]() {
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			float best = 0.0f;
			for (uint32_t y = 0; y < RendererFixture::Height; y += 2)
				for (uint32_t x = 0; x < RendererFixture::Width; x += 2)
				{
					const glm::vec3 c = RendererFixture::Pixel(pixels, x, y);
					best = std::max(best, c.r - c.b);
				}
			return best;
		};
		CHECK(brightestWarmth() > 0.3f); // orange/red fire on a black background
		flame.Enabled = false;
		CHECK(brightestWarmth() < 0.05f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A material's UVScale repeats its texture and UVOffset shifts it")
	{
		// A texture dark on its left half and bright on its right, on a flat box facing the camera. Brightness
		// is read at the middle of each quarter of the face: once over it the halves cover two quarters each,
		// twice over they alternate, and shifted by half a repeat they swap.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		std::vector<uint8_t> texels(64 * 8 * 4, 255);
		for (uint32_t y = 0; y < 8; y++)
			for (uint32_t x = 0; x < 32; x++)
				for (uint32_t c = 0; c < 3; c++)
					texels[(y * 64 + x) * 4 + c] = 0;
		REQUIRE(TextureImporter::WritePNG(fixture.Project.GetAssetDirectory() / "Textures" / "Halves.png", 64, 8, texels.data(), 64 * 4));

		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.6f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f));
		sun.AddComponent<DirectionalLightComponent>().Intensity = 2.0f;
		Entity panel = Test::CreateBox(scene, "Panel", { 0.0f, 0.0f, 0.0f }, { 2.0f, 1.0f, 0.05f }, glm::vec4(1.0f));
		auto& material = panel.GetComponent<MaterialComponent>();
		material.AlbedoTexture = "Textures/Halves.png";

		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 0.0f, 4.0f }, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		auto quarters = [&]() {
			const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
			std::array<float, 4> brightness{};
			for (int i = 0; i < 4; i++)
			{
				const glm::uvec2 pixel = RendererFixture::ToPixel(camera, { -1.5f + static_cast<float>(i), 0.0f, 0.05f });
				brightness[static_cast<size_t>(i)] = Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
			}
			return brightness;
		};

		const std::array<float, 4> once = quarters();
		CHECK(std::abs(once[0] - once[1]) < 0.05f);
		CHECK(std::abs(once[2] - once[3]) < 0.05f);
		CHECK(std::abs(once[0] - once[2]) > 0.2f);

		material.UVScale = { 2.0f, 1.0f };
		const std::array<float, 4> twice = quarters();
		CHECK(std::abs(twice[0] - twice[2]) < 0.05f);
		CHECK(std::abs(twice[1] - twice[3]) < 0.05f);
		CHECK(std::abs(twice[0] - twice[1]) > 0.2f);

		material.UVScale = { 1.0f, 1.0f };
		material.UVOffset = { 0.5f, 0.0f };
		const std::array<float, 4> shifted = quarters();
		CHECK(shifted[0] == doctest::Approx(once[2]).epsilon(0.1));
		CHECK(shifted[3] == doctest::Approx(once[0]).epsilon(0.1));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("World-space HUD faces the camera and is hidden by what stands in front of it")
	{
		RendererFixture fixture;
		Test::CreateBox(fixture.SceneInstance, "Wall", { 0.0f, 1.0f, 0.0f }, { 2.0f, 1.0f, 0.1f }, glm::vec4(0.2f, 0.2f, 0.2f, 1.0f));
		// Seen at an angle: the quads still face the camera.
		const RenderCamera camera = RenderCamera::Perspective({ 1.5f, 1.2f, 4.0f }, Math::LookRotation(glm::vec3(-1.5f, -0.2f, -4.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 50.0f);
		const glm::vec3 inFront(-0.5f, 1.0f, 1.0f), behind(0.5f, 1.0f, -1.0f);
		OverlayList& overlay = fixture.SceneInstance.GetOverlay();
		auto draw = [&]() {
			overlay.Clear();
			overlay.AddWorldRect({ inFront, { 0.4f, 0.2f }, { 0.0f, 1.0f, 0.0f, 1.0f } });
			overlay.AddWorldRect({ behind, { 0.4f, 0.2f }, { 0.0f, 1.0f, 0.0f, 1.0f } });
			overlay.AddWorldText({ inFront + glm::vec3(0.0f, -0.3f, 0.0f), "WASD", 0.15f, { 1.0f, 0.0f, 1.0f, 1.0f } });
			return fixture.RenderFrame(camera);
		};
		auto isGreen = [](const glm::vec3& c) { return c.g > 0.8f && c.r < 0.2f && c.b < 0.2f; };

		const std::vector<uint8_t> pixels = draw();
		const glm::uvec2 front = RendererFixture::ToPixel(camera, inFront);
		const glm::uvec2 hidden = RendererFixture::ToPixel(camera, behind);
		CHECK(isGreen(RendererFixture::Pixel(pixels, front.x, front.y)));
		CHECK_FALSE(isGreen(RendererFixture::Pixel(pixels, hidden.x, hidden.y)));
		// The letters are drawn too (magenta somewhere under the bar).
		int magenta = 0;
		for (uint32_t y = 0; y < RendererFixture::Height; y++)
			for (uint32_t x = 0; x < RendererFixture::Width; x++)
			{
				const glm::vec3 c = RendererFixture::Pixel(pixels, x, y);
				magenta += c.r > 0.8f && c.b > 0.8f && c.g < 0.2f ? 1 : 0;
			}
		CHECK(magenta > 10);

		// Without the wall the far one shows as well.
		fixture.SceneInstance.DestroyEntity(fixture.SceneInstance.FindEntityByName("Wall"));
		const std::vector<uint8_t> open = draw();
		CHECK(isGreen(RendererFixture::Pixel(open, hidden.x, hidden.y)));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("HUD pictures: drawn as authored, in the script's order, cropped and tinted")
	{
		RendererFixture fixture;
		// Left half red, right half blue, written in sRGB as an artist's file is: the HUD shows the bytes unchanged.
		std::vector<uint8_t> texels(16 * 8 * 4);
		for (uint32_t y = 0; y < 8; y++)
			for (uint32_t x = 0; x < 16; x++)
			{
				uint8_t* texel = &texels[(y * 16 + x) * 4];
				texel[0] = x < 8 ? 200 : 0;
				texel[1] = 0;
				texel[2] = x < 8 ? 0 : 200;
				texel[3] = 255;
			}
		REQUIRE(TextureImporter::WritePNG(fixture.Project.GetAssetDirectory() / "HudPicture.png", 16, 8, texels.data(), 16 * 4));
		const std::shared_ptr<const TextureData> picture = AssetManager::GetTexture("HudPicture.png");
		REQUIRE(picture);

		OverlayList& overlay = fixture.SceneInstance.GetOverlay();
		auto image = [&](glm::vec2 position, glm::vec2 size, glm::vec4 color = glm::vec4(1.0f), glm::vec2 uvMin = glm::vec2(0.0f),
						 glm::vec2 uvMax = glm::vec2(1.0f)) {
			OverlayImage result;
			result.Position = position;
			result.Size = size;
			result.Texture = picture;
			result.Color = color;
			result.UvMin = uvMin;
			result.UvMax = uvMax;
			overlay.AddImage(result);
		};
		overlay.Clear();
		overlay.AddRect({ { 0.0f, 0.0f }, { 160.0f, 40.0f }, { 0.0f, 1.0f, 0.0f, 1.0f } }); // a green panel under the picture
		image({ 0.0f, 0.0f }, { 160.0f, 40.0f });
		image({ 0.0f, 60.0f }, { 80.0f, 40.0f }, glm::vec4(1.0f), { 0.5f, 0.0f }, { 1.0f, 1.0f }); // only the blue half
		image({ 200.0f, 60.0f }, { 80.0f, 40.0f });
		overlay.AddRect({ { 200.0f, 60.0f }, { 40.0f, 40.0f }, { 0.0f, 0.0f, 0.0f, 0.5f } }); // a dimming panel over it
		image({ 0.0f, 120.0f }, { 160.0f, 40.0f }, { 1.0f, 1.0f, 1.0f, 0.5f }); // half transparent over the scene
		const std::vector<uint8_t> pixels = fixture.RenderFrame(fixture.Camera());
		CHECK(fixture.Device->GetErrorCount() == 0);

		const float authored = 200.0f / 255.0f;
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 40, 20), glm::vec3(authored, 0.0f, 0.0f), 0.02f));  // over the panel
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 120, 20), glm::vec3(0.0f, 0.0f, authored), 0.02f));
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 10, 80), glm::vec3(0.0f, 0.0f, authored), 0.02f));  // cropped: blue throughout
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 70, 80), glm::vec3(0.0f, 0.0f, authored), 0.02f));
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 220, 80), glm::vec3(authored * 0.5f, 0.0f, 0.0f), 0.03f)); // dimmed after
		CHECK(Test::Near(RendererFixture::Pixel(pixels, 260, 80), glm::vec3(0.0f, 0.0f, authored), 0.02f));
		const glm::vec3 faded = RendererFixture::Pixel(pixels, 40, 140);
		CHECK(faded.r > 0.3f);
		CHECK(faded.r < authored - 0.05f); // the scene shows through
	}

	TEST_CASE("Volumetric fog glows round a lamp, and a lamp's shadow keeps the fog dark behind a wall")
	{
		// A dark, foggy void: a lamp ahead of the camera, a wall to its right (edge-on to the camera) that
		// shades the air beyond it. Nothing else is lit, so what shows in the air is the fog's own light.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.FogColor = glm::vec3(0.0f);
		environment.FogDensity = 0.15f;
		environment.FogScattering = 0.8f;
		environment.FogAnisotropy = 0.0f;
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Test::CreateBox(scene, "Wall", { 0.0f, 1.5f, -6.0f }, { 0.05f, 3.0f, 3.0f }, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { -1.0f, 1.5f, -6.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 20.0f;
		light.Range = 8.0f;
		light.CastShadows = true;

		const glm::vec3 eye(0.0f, 1.5f, 4.0f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		// Air beside the lamp on its own side, and the same distance away behind the wall.
		const glm::uvec2 litAir = RendererFixture::ToPixel(camera, { -3.0f, 1.5f, -6.0f });
		const glm::uvec2 shadedAir = RendererFixture::ToPixel(camera, { 1.0f, 1.5f, -6.0f });
		auto brightness = [&](const std::vector<uint8_t>& pixels, const glm::uvec2& pixel) {
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};

		const std::vector<uint8_t> foggy = fixture.RenderFrame(camera);
		CHECK(brightness(foggy, litAir) > 0.15f);                          // the air glows
		CHECK(brightness(foggy, shadedAir) < brightness(foggy, litAir) * 0.6f); // the wall's shadow in the fog

		// Without volumetric fog the same air stays black (the fog only hides things).
		environment.VolumetricFog = false;
		const std::vector<uint8_t> plain = fixture.RenderFrame(camera);
		CHECK(brightness(plain, litAir) < 0.02f);

		// A lamp without a shadow map lights the fog on both sides (half as much: it would shine through walls).
		environment.VolumetricFog = true;
		light.CastShadows = false;
		fixture.RenderFrame(camera);
		const std::vector<uint8_t> unshadowed = fixture.RenderFrame(camera);
		CHECK(brightness(unshadowed, shadedAir) > brightness(unshadowed, litAir) * 0.6f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A lightning flash takes the shadow map: it lights the yard, not a roofed room, whatever the order of entities")
	{
		for (const bool flashFirst : { true, false })
		{
			RendererFixture fixture;
			Scene& scene = fixture.SceneInstance;
			auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
			environment.AmbientColor = glm::vec3(0.0f);
			environment.SSAOEnabled = false;
			environment.BloomIntensity = 0.0f;
			Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
			// A closed room with a roof; the camera stands inside it.
			Test::CreateBox(scene, "North", { 0.0f, 1.5f, -2.1f }, { 2.2f, 1.5f, 0.1f });
			Test::CreateBox(scene, "South", { 0.0f, 1.5f, 2.1f }, { 2.2f, 1.5f, 0.1f });
			Test::CreateBox(scene, "East", { 2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
			Test::CreateBox(scene, "West", { -2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
			Test::CreateBox(scene, "Roof", { 0.0f, 3.1f, 0.0f }, { 2.3f, 0.1f, 2.3f });
			auto add = [&](const char* name, float intensity, const glm::vec3& direction) {
				Entity entity = scene.CreateEntity(name);
				entity.Transform().Rotation = Math::LookRotation(direction);
				auto& light = entity.AddComponent<DirectionalLightComponent>();
				light.Intensity = intensity;
				light.CastShadows = true;
				return entity;
			};
			Entity flash = flashFirst ? add("Lightning", 3.0f, { 0.4f, -1.0f, 0.2f }) : Entity();
			add("Moon", 0.08f, { -0.5f, -1.0f, 0.3f });
			if (!flashFirst)
				flash = add("Lightning", 3.0f, { 0.4f, -1.0f, 0.2f });

			const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
			const RenderCamera inside = RenderCamera::Perspective({ 0.0f, 1.5f, 1.5f }, Math::LookRotation(glm::vec3(0.0f, -1.5f, -2.5f)), 60.0f,
				aspect, 0.05f, 100.0f);
			const RenderCamera yard = RenderCamera::Perspective({ 0.0f, 4.0f, 14.0f }, Math::LookRotation(glm::vec3(0.0f, -4.0f, -6.0f)), 60.0f,
				aspect, 0.1f, 100.0f);
			const glm::uvec2 floorInside = RendererFixture::ToPixel(inside, { 0.0f, 0.0f, -1.0f });
			const glm::uvec2 groundOutside = RendererFixture::ToPixel(yard, { 0.0f, 0.0f, 8.0f });
			auto brightness = [](const std::vector<uint8_t>& pixels, const glm::uvec2& pixel) {
				return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
			};

			flash.GetComponent<DirectionalLightComponent>().Enabled = false;
			const float insideDark = brightness(fixture.RenderFrame(inside), floorInside);
			const float yardDark = brightness(fixture.RenderFrame(yard), groundOutside);
			flash.GetComponent<DirectionalLightComponent>().Enabled = true;
			const float insideFlash = brightness(fixture.RenderFrame(inside), floorInside);
			const float yardFlash = brightness(fixture.RenderFrame(yard), groundOutside);
			CHECK(yardFlash > yardDark + 0.3f); // the yard lights up
			CHECK(insideFlash < insideDark + 0.02f); // the room does not
			CHECK(fixture.Device->GetErrorCount() == 0);
		}
	}

	TEST_CASE("A lamp never lights a room through its wall, even when nearer lamps take every shadow map")
	{
		// A closed room with the camera inside; a shadow-casting lamp stands just outside its north wall. Little lamps
		// inside, nearer to the eye, take the shadow maps first when there are more of them than maps.
		for (const int innerLamps : { 0, static_cast<int>(GPU::MaxPointShadows) + 4 })
		{
			RendererFixture fixture;
			Scene& scene = fixture.SceneInstance;
			auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
			environment.AmbientColor = glm::vec3(0.0f);
			environment.SSAOEnabled = false;
			environment.BloomIntensity = 0.0f;
			environment.VolumetricFog = false;
			Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
			Test::CreateBox(scene, "North", { 0.0f, 1.5f, -2.1f }, { 2.2f, 1.5f, 0.1f });
			Test::CreateBox(scene, "South", { 0.0f, 1.5f, 2.1f }, { 2.2f, 1.5f, 0.1f });
			Test::CreateBox(scene, "East", { 2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
			Test::CreateBox(scene, "West", { -2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
			Test::CreateBox(scene, "Roof", { 0.0f, 3.1f, 0.0f }, { 2.3f, 0.1f, 2.3f });
			auto addLamp = [&](const char* name, const glm::vec3& position, float intensity, float range) {
				Entity entity = scene.CreateEntity(name);
				entity.Transform().Translation = position;
				auto& light = entity.AddComponent<PointLightComponent>();
				light.Intensity = intensity;
				light.Range = range;
				light.Flicker = 0.0f;
				light.CastShadows = true;
				return entity;
			};
			Entity outside = addLamp("Torch outside", { 0.0f, 1.5f, -3.0f }, 40.0f, 8.0f);
			for (int i = 0; i < innerLamps; i++)
				addLamp("Candle", { -1.8f + 0.1f * static_cast<float>(i), 0.3f, 0.3f }, 0.5f, 0.3f);

			const RenderCamera inside = RenderCamera::Perspective({ 0.0f, 1.5f, 1.5f }, Math::LookRotation(glm::vec3(0.0f, -1.5f, -2.5f)), 60.0f,
				static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.05f, 100.0f);
			const glm::uvec2 floor = RendererFixture::ToPixel(inside, { 0.0f, 0.0f, -1.0f });
			auto brightness = [&](const std::vector<uint8_t>& pixels) { return Math::Luminance(RendererFixture::Pixel(pixels, floor.x, floor.y)); };

			outside.GetComponent<PointLightComponent>().Enabled = false;
			const float dark = brightness(fixture.RenderFrame(inside));
			outside.GetComponent<PointLightComponent>().Enabled = true;
			const float withTorch = brightness(fixture.RenderFrame(inside));
			CAPTURE(innerLamps);
			CHECK(withTorch < dark + 0.02f);
			if (innerLamps > 0)
				CHECK(fixture.Renderer->GetStatistics().LeftOutLamps > 0);

			// The same torch inside the room lights the floor (the test sees light where there is some), as long as
			// it finds a shadow map: with the candles taking all of them it is the last and is left out.
			if (innerLamps == 0)
			{
				outside.Transform().Translation = { 0.0f, 1.5f, -1.5f };
				CHECK(brightness(fixture.RenderFrame(inside)) > dark + 0.1f);
			}
			CHECK(fixture.Device->GetErrorCount() == 0);
		}
	}

	TEST_CASE("A far lamp's shadow still falls where its wall stands")
	{
		// A shadowed lamp 20 m down the view, a low wall beside it: the floor behind the wall is dark, beside it lit.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, -20.0f }, { 20.0f, 0.5f, 20.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.0f, -18.0f }, { 1.5f, 1.0f, 0.1f });
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 1.0f, -20.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 40.0f;
		light.Range = 10.0f;
		light.Flicker = 0.0f;
		light.CastShadows = true;

		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 4.0f, -2.0f }, Math::LookRotation(glm::vec3(0.0f, -0.25f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		auto at = [&](const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};
		const float behind = at({ 0.0f, 0.0f, -16.5f }); // 14 m from the eye, in the wall's shadow
		const float beside = at({ 3.5f, 0.0f, -16.5f });
		CAPTURE(behind);
		CAPTURE(beside);
		CHECK(beside > 0.1f);
		CHECK(behind < beside * 0.3f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("HighShadows: a lamp casts its shadow from High up, takes only a map left over, and changes no fog")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 20.0f, 0.5f, 20.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.0f, 0.0f }, { 1.5f, 1.0f, 0.1f });
		auto addLamp = [&](const char* name, const glm::vec3& position, float intensity, float range) -> PointLightComponent& {
			Entity entity = scene.CreateEntity(name);
			entity.Transform().Translation = position;
			auto& light = entity.AddComponent<PointLightComponent>();
			light.Intensity = intensity;
			light.Range = range;
			light.Flicker = 0.0f;
			return light;
		};
		addLamp("Torch", { 0.0f, 1.0f, -2.0f }, 40.0f, 10.0f).HighShadows = true;

		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 5.0f, 7.0f }, Math::LookRotation(glm::vec3(0.0f, -5.0f, -6.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const glm::uvec2 behind = RendererFixture::ToPixel(camera, { 0.0f, 0.0f, 1.5f }); // in the wall's shadow
		auto brightness = [&] { return Math::Luminance(RendererFixture::Pixel(fixture.RenderFrame(camera), behind.x, behind.y)); };
		SceneRendererSettings& settings = fixture.Renderer->GetSettings();

		settings.HighShadows = false; // Medium: as a lamp without CastShadows
		const float medium = brightness();
		CHECK(medium > 0.1f);
		CHECK(fixture.Renderer->GetStatistics().ShadowMaps == 0);
		settings.HighShadows = true;
		CHECK(brightness() < medium * 0.3f);
		CHECK(fixture.Renderer->GetStatistics().ShadowMaps == 1);

		// The guards see through the same fog at every level, so the lit fog does not change either.
		environment.VolumetricFog = true;
		environment.FogDensity = 0.15f;
		environment.FogScattering = 1.0f;
		environment.FogColor = glm::vec3(0.0f);
		auto litFog = [&](bool highShadows) {
			settings.HighShadows = highShadows;
			for (int i = 0; i < 40; i++) // the fog's history settles
				fixture.RenderFrame(camera);
			std::vector<glm::vec4> volume;
			glm::uvec3 size(0);
			REQUIRE(fixture.Renderer->ReadFogVolume(volume, size));
			// Behind the wall as seen from the camera: the columns through the middle, at the far end of the fog.
			float light = 0.0f;
			for (uint32_t y = size.y / 3; y < size.y * 2 / 3; y++)
				for (uint32_t x = size.x * 2 / 5; x < size.x * 3 / 5; x++)
					light += Math::Luminance(glm::vec3(volume[(static_cast<size_t>(size.z - 1) * size.y + y) * size.x + x]));
			return light;
		};
		litFog(false);
		const float fogMedium = litFog(false);
		CHECK(fogMedium > 0.0f);
		CHECK(litFog(true) == doctest::Approx(fogMedium).epsilon(0.05)); // the froxels' jitter alone moves it by 2%
		environment.VolumetricFog = false;
		environment.FogDensity = 0.0f;

		// Lamps that must cast shadows take every map: the torch shines on without one, it is not left out.
		for (int i = 0; i < static_cast<int>(GPU::MaxPointShadows); i++)
			addLamp("Candle", { -1.6f + 0.1f * static_cast<float>(i), 0.3f, 3.0f }, 0.01f, 0.3f).CastShadows = true;
		CHECK(brightness() == doctest::Approx(medium).epsilon(0.05));
		CHECK(fixture.Renderer->GetStatistics().LeftOutLamps == 0);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A lamp in a room lights only its room: with no shadow map left it still lights its own floor, never the next room's")
	{
		// The closed room of the test above with the camera inside, a room beyond its north wall. The torch inside
		// gets no shadow map (nearer candles take them all); the lamp next door casts no shadows at all.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Test::CreateBox(scene, "North", { 0.0f, 1.5f, -2.1f }, { 2.2f, 1.5f, 0.1f });
		Test::CreateBox(scene, "South", { 0.0f, 1.5f, 2.1f }, { 2.2f, 1.5f, 0.1f });
		Test::CreateBox(scene, "East", { 2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
		Test::CreateBox(scene, "West", { -2.1f, 1.5f, 0.0f }, { 0.1f, 1.5f, 2.2f });
		Test::CreateBox(scene, "Roof", { 0.0f, 3.1f, 0.0f }, { 2.3f, 0.1f, 2.3f });
		auto addLamp = [&](const char* name, const glm::vec3& position, float intensity, float range, bool shadows) {
			Entity entity = scene.CreateEntity(name);
			entity.Transform().Translation = position;
			auto& light = entity.AddComponent<PointLightComponent>();
			light.Intensity = intensity;
			light.Range = range;
			light.Flicker = 0.0f;
			light.CastShadows = shadows;
			return entity;
		};
		Entity torch = addLamp("Torch", { 0.0f, 1.5f, -1.5f }, 40.0f, 8.0f, true);
		for (int i = 0; i < static_cast<int>(GPU::MaxPointShadows) + 4; i++)
			addLamp("Candle", { -1.8f + 0.1f * static_cast<float>(i), 0.3f, 0.3f }, 0.5f, 0.3f, true);
		Entity nextDoor = addLamp("Next door", { 0.0f, 1.5f, -3.5f }, 40.0f, 8.0f, false);
		auto addRoom = [&](const char* name, const glm::vec3& center) {
			Entity room = scene.CreateEntity(name);
			room.Transform().Translation = center;
			room.AddComponent<RoomComponent>().HalfExtents = { 2.0f, 1.5f, 2.0f };
			return room;
		};

		const RenderCamera inside = RenderCamera::Perspective({ 0.0f, 1.5f, 1.5f }, Math::LookRotation(glm::vec3(0.0f, -1.5f, -2.5f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.05f, 100.0f);
		const glm::vec3 floorPoint(0.0f, 0.0f, -1.0f);
		const glm::uvec2 floor = RendererFixture::ToPixel(inside, floorPoint);
		auto brightness = [&]() { return Math::Luminance(RendererFixture::Pixel(fixture.RenderFrame(inside), floor.x, floor.y)); };
		auto perceived = [&]() {
			AnalyticLuminanceProvider provider(scene);
			provider.BeginFrame(0.0f);
			float total = 0.0f;
			for (const IncomingLight& light : provider.GatherLighting(floorPoint, {}).Lights)
				total += light.Illuminance;
			return total;
		};

		// No rooms: the torch is left out (no map), the unshadowed lamp next door shines through the wall.
		torch.GetComponent<PointLightComponent>().Enabled = false;
		const float dark = [&] {
			nextDoor.GetComponent<PointLightComponent>().Enabled = false;
			const float value = brightness();
			nextDoor.GetComponent<PointLightComponent>().Enabled = true;
			return value;
		}();
		CHECK(brightness() > dark + 0.1f); // the leak the rooms stop
		torch.GetComponent<PointLightComponent>().Enabled = true;
		nextDoor.GetComponent<PointLightComponent>().Enabled = false;
		CHECK(brightness() < dark + 0.02f);
		CHECK(fixture.Renderer->GetStatistics().LeftOutLamps > 0);

		// With the two rooms: the torch lights its own floor without a map, and the lamp next door stays next door,
		// for the picture and for the guards alike.
		addRoom("Room", { 0.0f, 1.5f, 0.0f });
		addRoom("Room next door", { 0.0f, 1.5f, -4.2f });
		const float torchLit = brightness();
		CHECK(torchLit > dark + 0.1f);
		CHECK(fixture.Renderer->GetStatistics().LeftOutLamps == 0);
		CHECK(perceived() > 0.0f);
		torch.GetComponent<PointLightComponent>().Enabled = false;
		nextDoor.GetComponent<PointLightComponent>().Enabled = true;
		CHECK(brightness() < dark + 0.02f);
		CHECK(perceived() == 0.0f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Light culling changes nothing on screen: lamps, rooms, a sun and lit fog look the same with each pixel's lights only")
	{
		// Forty lamps over a floor (two with shadow maps, a few bounded by rooms), a sun and lit fog, seen by two
		// renderers, one listing each cluster's lights (LightClusters.h), one looping over every light. The first frame
		// of each has no fog history: the same picture is expected to the last bit but for rounding.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.01f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = true;
		environment.FogDensity = 0.03f;
		environment.FogScattering = 1.0f;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.5f, -3.0f }, { 3.0f, 1.5f, 0.1f });
		Entity sun = scene.CreateEntity("Sun");
		sun.Transform().Rotation = Math::LookRotation(glm::vec3(0.3f, -1.0f, -0.4f));
		auto& sunLight = sun.AddComponent<DirectionalLightComponent>();
		sunLight.Intensity = 0.3f;
		sunLight.CastShadows = true;
		for (int i = 0; i < 40; i++)
		{
			Entity lamp = scene.CreateEntity("Lamp");
			lamp.Transform().Translation = { -9.0f + 2.0f * static_cast<float>(i % 10), 0.4f + 0.3f * static_cast<float>(i % 3),
				-12.0f + 3.0f * static_cast<float>(i / 10) };
			auto& light = lamp.AddComponent<PointLightComponent>();
			light.Color = glm::vec3(1.0f, 0.6f + 0.1f * static_cast<float>(i % 4), 0.3f);
			light.Intensity = 2.0f;
			light.Range = 1.5f + 0.5f * static_cast<float>(i % 5);
			light.Flicker = 0.0f;
			light.CastShadows = i < 2;
		}
		Entity spot = scene.CreateEntity("Spot");
		spot.Transform().Translation = { 2.0f, 3.0f, -1.0f };
		spot.Transform().Rotation = Math::LookRotation(glm::vec3(0.0f, -1.0f, 0.2f));
		auto& spotLight = spot.AddComponent<SpotLightComponent>();
		spotLight.Intensity = 20.0f;
		spotLight.Range = 6.0f;
		spotLight.CastShadows = false;
		Entity room = scene.CreateEntity("Room");
		room.Transform().Translation = { -5.0f, 1.5f, -9.0f };
		room.AddComponent<RoomComponent>().HalfExtents = { 2.5f, 1.5f, 2.0f };

		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 3.0f, 6.0f }, Math::LookRotation(glm::vec3(0.0f, -1.2f, -4.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.05f, 100.0f);
		const std::vector<uint8_t> culled = fixture.RenderFrame(camera);
		CHECK(fixture.Renderer->GetStatistics().MostClusterLights > 0);
		CHECK(fixture.Renderer->GetStatistics().MostClusterLights < fixture.Renderer->GetStatistics().Lights - 1);

		SceneRendererSettings settings = fixture.Renderer->GetSettings();
		settings.LightCulling = false;
		Scope<SceneRenderer> everyLight = CreateScope<SceneRenderer>(*fixture.Device, settings);
		everyLight->SetViewportSize(RendererFixture::Width, RendererFixture::Height);
		std::swap(fixture.Renderer, everyLight);
		const std::vector<uint8_t> all = fixture.RenderFrame(camera);
		CHECK(fixture.Renderer->GetStatistics().MostClusterLights == fixture.Renderer->GetStatistics().Lights - 1);
		std::swap(fixture.Renderer, everyLight);

		REQUIRE(culled.size() == all.size());
		int worst = 0;
		double lit = 0.0;
		for (size_t i = 0; i < culled.size(); i++)
		{
			if (i % 4 == 3)
				continue;
			worst = std::max(worst, std::abs(static_cast<int>(culled[i]) - static_cast<int>(all[i])));
			lit += all[i];
		}
		CHECK(lit / static_cast<double>(culled.size()) > 10.0); // the lamps light the picture
		CHECK(worst <= 1);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A room dims the sky's ambient light inside it, on screen as for the guards, with or without light culling")
	{
		// Only the ambient light (no lamps, no sun): a floor under a room's box with SkyLight 0.25 next to open floor.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.4f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		const RenderCamera camera = fixture.Camera();
		const glm::vec3 insidePoint(-2.0f, 0.0f, 0.0f), outsidePoint(2.0f, 0.0f, 0.0f);
		const glm::uvec2 inside = RendererFixture::ToPixel(camera, insidePoint), outside = RendererFixture::ToPixel(camera, outsidePoint);
		auto perceived = [&](const glm::vec3& point) {
			AnalyticLuminanceProvider provider(scene);
			provider.BeginFrame(0.0f);
			return provider.GatherLighting(point, {}).Ambient;
		};

		const std::vector<uint8_t> open = fixture.RenderFrame(camera);
		const float openInside = Math::Luminance(RendererFixture::Pixel(open, inside.x, inside.y));
		CHECK(openInside == doctest::Approx(Math::Luminance(RendererFixture::Pixel(open, outside.x, outside.y))).epsilon(0.02));
		const float openAmbient = perceived(insidePoint);
		CHECK(openAmbient > 0.0f);

		Entity room = scene.CreateEntity("Room");
		room.Transform().Translation = { -2.0f, 1.5f, 0.0f };
		auto& bounds = room.AddComponent<RoomComponent>();
		bounds.HalfExtents = { 1.5f, 1.5f, 3.0f };
		bounds.SkyLight = 0.25f;
		for (bool culling : { true, false })
		{
			CAPTURE(culling);
			fixture.Renderer->GetSettings().LightCulling = culling;
			const std::vector<uint8_t> dimmed = fixture.RenderFrame(camera);
			const float dimInside = Math::Luminance(RendererFixture::Pixel(dimmed, inside.x, inside.y));
			const float dimOutside = Math::Luminance(RendererFixture::Pixel(dimmed, outside.x, outside.y));
			CHECK(dimOutside == doctest::Approx(openInside).epsilon(0.02));
			// A quarter of the light, through the tonemap's curve: clearly darker, not black.
			CHECK(dimInside < openInside * 0.75f);
			CHECK(dimInside > 0.02f);
		}
		CHECK(perceived(insidePoint) == doctest::Approx(openAmbient * 0.25f));
		CHECK(perceived(outsidePoint) == doctest::Approx(openAmbient));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A room's grime darkens its creases, on screen as for the guards; the open floor stays clean")
	{
		// The owner, 2026-12-17: dirt and dust where hands and brooms do not reach. Only the ambient light, a floor under
		// a room with Grime 0.8: the strip along its side wall darkens, the middle of its floor and the floor outside do not.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.4f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Entity room = scene.CreateEntity("Room");
		room.Transform().Translation = { -2.0f, 1.5f, 0.0f };
		auto& bounds = room.AddComponent<RoomComponent>();
		bounds.HalfExtents = { 1.5f, 1.5f, 3.0f };
		bounds.SkyLight = 1.0f;
		bounds.Grime = 0.8f;
		bounds.GrimeReach = 0.6f;
		const RenderCamera camera = fixture.Camera();
		const glm::vec3 creasePoint(-3.4f, 0.0f, 0.0f), middlePoint(-2.0f, 0.0f, 0.0f), outsidePoint(2.0f, 0.0f, 0.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		auto luminance = [&](const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};
		const float crease = luminance(creasePoint), middle = luminance(middlePoint), outside = luminance(outsidePoint);
		CAPTURE(crease);
		CAPTURE(middle);
		CHECK(middle == doctest::Approx(outside).epsilon(0.02));
		CHECK(crease < middle * 0.6f);
		CHECK(crease > 0.01f);

		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		CHECK(provider.GrimeAt(creasePoint) == doctest::Approx(GrimeAt(GatherRooms(scene), creasePoint)));
		CHECK(provider.GrimeAt(creasePoint) < 0.35f);
		CHECK(provider.GrimeAt(middlePoint) == doctest::Approx(1.0f));
		CHECK(provider.GrimeAt(outsidePoint) == doctest::Approx(1.0f));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Edge smoothing: a slanted edge gets in-between shades, flat areas stay exactly as they were")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// A white glowing slab turned 20 degrees against black: its sides cross the pixel grid at a slant.
		Entity slab = Test::CreateBox(scene, "Slab", { 0.0f, 0.5f, 0.0f }, { 1.0f, 0.5f, 1.0f }, glm::vec4(1.0f));
		slab.Transform().Rotation = glm::angleAxis(glm::radians(20.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		auto& material = slab.AddOrReplaceComponent<MaterialComponent>();
		material.EmissiveColor = glm::vec3(1.0f);
		material.EmissiveIntensity = 1.0f;
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 6.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 50.0f,
			aspect, 0.5f, 50.0f);
		auto between = [](const std::vector<uint8_t>& pixels) {
			size_t count = 0;
			for (size_t i = 0; i < pixels.size(); i += 4)
				count += pixels[i] > 40 && pixels[i] < 215 ? 1 : 0;
			return count;
		};

		fixture.Renderer->GetSettings().EdgeSmoothing = false;
		const std::vector<uint8_t> hard = fixture.RenderFrame(above);
		fixture.Renderer->GetSettings().EdgeSmoothing = true;
		const std::vector<uint8_t> smooth = fixture.RenderFrame(above);
		CHECK(between(smooth) > between(hard) + 40); // the edges' steps blended
		const glm::uvec2 middle = RendererFixture::ToPixel(above, { 0.0f, 1.0f, 0.0f });
		const glm::uvec2 away = RendererFixture::ToPixel(above, { 2.5f, 0.0f, 2.0f });
		CHECK(RendererFixture::Pixel(smooth, middle.x, middle.y) == RendererFixture::Pixel(hard, middle.x, middle.y));
		CHECK(RendererFixture::Pixel(smooth, away.x, away.y) == RendererFixture::Pixel(hard, away.x, away.y));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Temporal jitter: eight sub-pixel offsets spread over the pixel, the same every run; the projection moves every depth alike")
	{
		std::vector<glm::vec2> offsets;
		glm::vec2 sum(0.0f);
		for (uint32_t i = 0; i < TemporalJitterPhases; i++)
		{
			const glm::vec2 offset = TemporalJitter(i);
			CHECK(std::abs(offset.x) < 0.5f);
			CHECK(std::abs(offset.y) < 0.5f);
			for (const glm::vec2& other : offsets)
				CHECK(glm::distance(offset, other) > 0.1f);
			offsets.push_back(offset);
			sum += offset;
			CHECK(TemporalJitter(i + TemporalJitterPhases) == offset);
		}
		CHECK(glm::length(sum / static_cast<float>(TemporalJitterPhases)) < 0.1f); // centred on the pixel

		// A quarter pixel right and a half pixel down on a 320 x 180 picture, near and far alike.
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.0f, 5.0f }, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			320.0f / 180.0f, 0.1f, 100.0f);
		const glm::mat4 jittered = JitterProjection(camera.Projection, { 0.25f, 0.5f }, 320, 180);
		for (const glm::vec3& point : { glm::vec3(0.3f, 1.2f, 3.0f), glm::vec3(-4.0f, 0.0f, -40.0f) })
		{
			auto screen = [&](const glm::mat4& projection) {
				const glm::vec4 clip = projection * camera.View * glm::vec4(point, 1.0f);
				return glm::vec2((clip.x / clip.w * 0.5f + 0.5f) * 320.0f, (0.5f - clip.y / clip.w * 0.5f) * 180.0f);
			};
			const glm::vec2 moved = screen(jittered) - screen(camera.Projection);
			CHECK(moved.x == doctest::Approx(0.25f).epsilon(0.01));
			CHECK(moved.y == doctest::Approx(0.5f).epsilon(0.01));
		}
	}

	TEST_CASE("Temporal anti-aliasing: a slanted edge gathers in-between shades over frames, flat areas keep their colour, a cut starts afresh")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// The edge smoothing's test picture: a white glowing slab turned 20 degrees against black.
		Entity slab = Test::CreateBox(scene, "Slab", { 0.0f, 0.5f, 0.0f }, { 1.0f, 0.5f, 1.0f }, glm::vec4(1.0f));
		slab.Transform().Rotation = glm::angleAxis(glm::radians(20.0f), glm::vec3(0.0f, 1.0f, 0.0f));
		auto& material = slab.AddOrReplaceComponent<MaterialComponent>();
		material.EmissiveColor = glm::vec3(1.0f);
		material.EmissiveIntensity = 1.0f;
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 6.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 50.0f,
			aspect, 0.5f, 50.0f);
		auto between = [](const std::vector<uint8_t>& pixels) {
			size_t count = 0;
			for (size_t i = 0; i < pixels.size(); i += 4)
				count += pixels[i] > 40 && pixels[i] < 215 ? 1 : 0;
			return count;
		};

		SceneRendererSettings& settings = fixture.Renderer->GetSettings();
		settings.EdgeSmoothing = false;
		const std::vector<uint8_t> hard = fixture.RenderFrame(above);
		settings.TemporalAA = true;
		// Its first frame has no history: drawn unjittered, it is the frame alone.
		CHECK(fixture.RenderFrame(above) == hard);
		std::vector<uint8_t> resolved;
		for (int frame = 0; frame < 24; frame++)
			resolved = fixture.RenderFrame(above);
		CHECK(between(resolved) > between(hard) + 40); // the steps filled in from the jittered frames
		const glm::uvec2 middle = RendererFixture::ToPixel(above, { 0.0f, 1.0f, 0.0f });
		const glm::uvec2 away = RendererFixture::ToPixel(above, { 2.5f, 0.0f, 2.0f });
		CHECK(glm::distance(RendererFixture::Pixel(resolved, middle.x, middle.y), RendererFixture::Pixel(hard, middle.x, middle.y)) < 0.02f);
		CHECK(glm::distance(RendererFixture::Pixel(resolved, away.x, away.y), RendererFixture::Pixel(hard, away.x, away.y)) < 0.02f);

		// A cut (the camera somewhere else): the history is dropped, the first frame is that view alone.
		const RenderCamera side = RenderCamera::Perspective({ 5.0f, 3.0f, 5.0f }, Math::LookRotation(glm::vec3(-5.0f, -2.5f, -5.0f)), 50.0f,
			aspect, 0.5f, 50.0f);
		const std::vector<uint8_t> afterCut = fixture.RenderFrame(side);
		settings.TemporalAA = false;
		CHECK(fixture.RenderFrame(side) == afterCut);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Temporal anti-aliasing: a moving box leaves no trail; where it was shows the floor again within a few frames")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// A dim grey floor and a bright box sliding across it, as a guard's lantern or a thrown crate would.
		Entity floor = Test::CreateBox(scene, "Floor", { 0.0f, -0.05f, 0.0f }, { 8.0f, 0.05f, 8.0f }, glm::vec4(1.0f));
		auto& floorMaterial = floor.AddOrReplaceComponent<MaterialComponent>();
		floorMaterial.EmissiveColor = glm::vec3(0.1f);
		floorMaterial.EmissiveIntensity = 1.0f;
		Entity box = Test::CreateBox(scene, "Box", { -3.0f, 0.5f, 0.0f }, { 0.5f, 0.5f, 0.5f }, glm::vec4(1.0f));
		auto& boxMaterial = box.AddOrReplaceComponent<MaterialComponent>();
		boxMaterial.EmissiveColor = glm::vec3(1.0f);
		boxMaterial.EmissiveIntensity = 1.0f;
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 8.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 60.0f,
			aspect, 0.5f, 50.0f);

		fixture.Renderer->GetSettings().TemporalAA = true;
		SUBCASE("full size") { fixture.Renderer->GetSettings().SceneScale = 1.0f; }
		SUBCASE("upscaled") { fixture.Renderer->GetSettings().SceneScale = 0.75f; }
		const glm::uvec2 start = RendererFixture::ToPixel(above, { -3.0f, 0.0f, 0.0f });
		std::vector<uint8_t> pixels;
		for (int frame = 0; frame < 16; frame++)
			pixels = fixture.RenderFrame(above);
		const float boxShade = RendererFixture::Pixel(pixels, start.x, start.y).r; // the box, settled
		CHECK(boxShade > 0.7f);
		// It slides 3 m right, 0.1 m a frame (about 4 pixels).
		for (int frame = 1; frame <= 30; frame++)
		{
			box.Transform().Translation.x = -3.0f + 0.1f * static_cast<float>(frame);
			pixels = fixture.RenderFrame(above);
		}
		const std::vector<uint8_t> floorOnly = [&] {
			fixture.Renderer->GetSettings().TemporalAA = false;
			box.Transform().Translation.x = 100.0f;
			std::vector<uint8_t> alone = fixture.RenderFrame(above);
			box.Transform().Translation.x = 0.0f;
			return alone;
		}();
		// Where it started and along the way: the floor's shade, no bright smear.
		for (float x : { -3.0f, -2.0f, -1.2f })
		{
			const glm::uvec2 at = RendererFixture::ToPixel(above, { x, 0.0f, 0.0f });
			CHECK(glm::distance(RendererFixture::Pixel(pixels, at.x, at.y), RendererFixture::Pixel(floorOnly, at.x, at.y)) < 0.04f);
		}
		const glm::uvec2 now = RendererFixture::ToPixel(above, { 0.0f, 0.0f, 0.0f });
		CHECK(RendererFixture::Pixel(pixels, now.x, now.y).r == doctest::Approx(boxShade).epsilon(0.03)); // and the box where it is, as bright
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Upscaling: the render size and the jitter's length follow the scale, held to sensible values")
	{
		CHECK(ScaledRenderSize(1600, 900, 0.75f) == glm::uvec2(1200, 675));
		CHECK(ScaledRenderSize(1600, 900, 1.0f) == glm::uvec2(1600, 900));
		CHECK(ScaledRenderSize(1600, 900, 3.0f) == glm::uvec2(1600, 900));
		CHECK(ScaledRenderSize(1600, 900, 0.01f) == glm::uvec2(800, 450));
		CHECK(ScaledRenderSize(1600, 900, std::numeric_limits<float>::quiet_NaN()) == glm::uvec2(1600, 900));
		CHECK(ScaledRenderSize(1, 1, 0.5f) == glm::uvec2(1, 1));
		CHECK(TemporalJitterPhaseCount(1.0f) == TemporalJitterPhases);
		CHECK(TemporalJitterPhaseCount(0.75f) == 15);
		CHECK(TemporalJitterPhaseCount(0.5f) == 32);
		CHECK(TemporalJitter(15, 15) == TemporalJitter(0, 15));
		CHECK(TemporalJitter(8, 15) != TemporalJitter(0, 15));
	}

	TEST_CASE("Upscaling: a scene drawn smaller gathers the full-size picture over frames, in place, with the HUD at full size")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// Thin glowing slats at a slant, about two pixels wide: the detail a smaller picture loses.
		for (int i = 0; i < 9; i++)
		{
			Entity slat = Test::CreateBox(scene, "Slat", { -2.0f + 0.5f * static_cast<float>(i), 0.0f, 0.0f }, { 0.035f, 0.02f, 1.5f }, glm::vec4(1.0f));
			slat.Transform().Rotation = glm::angleAxis(glm::radians(12.0f), glm::vec3(0.0f, 1.0f, 0.0f));
			auto& material = slat.AddOrReplaceComponent<MaterialComponent>();
			material.EmissiveColor = glm::vec3(1.0f);
			material.EmissiveIntensity = 1.0f;
		}
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 6.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 50.0f,
			aspect, 0.5f, 50.0f);
		auto difference = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
			double sum = 0.0;
			for (size_t i = 0; i < a.size(); i += 4)
				sum += std::abs(static_cast<int>(a[i]) - static_cast<int>(b[i]));
			return sum / static_cast<double>(a.size() / 4);
		};
		SceneRendererSettings& settings = fixture.Renderer->GetSettings();
		settings.EdgeSmoothing = false;
		auto settle = [&](float scale) {
			settings.TemporalAA = true;
			settings.SceneScale = scale;
			std::vector<uint8_t> pixels;
			for (int frame = 0; frame < 96; frame++)
				pixels = fixture.RenderFrame(above);
			return pixels;
		};

		const std::vector<uint8_t> full = settle(1.0f);
		CHECK(fixture.Renderer->GetRenderSize() == glm::uvec2(RendererFixture::Width, RendererFixture::Height));
		settings.SceneScale = 0.75f;
		const std::vector<uint8_t> first = fixture.RenderFrame(above); // no history: the small picture stretched
		CHECK(fixture.Renderer->GetRenderSize() == glm::uvec2(240, 135));
		const std::vector<uint8_t> gathered = settle(0.75f);
		MESSAGE("difference from full size: one frame ", difference(first, full), ", gathered ", difference(gathered, full));
		CHECK(difference(gathered, full) < 0.5 * difference(first, full));
		// And it stands still: one frame to the next changes little, though each draws other points.
		double shimmer = 0.0;
		std::vector<uint8_t> previous = gathered;
		for (int frame = 0; frame < 15; frame++)
		{
			std::vector<uint8_t> next = fixture.RenderFrame(above);
			shimmer = std::max(shimmer, difference(next, previous));
			previous = std::move(next);
		}
		MESSAGE("frame to frame at most ", shimmer);
		CHECK(shimmer < 0.25 * difference(first, full));

		// Without the temporal anti-aliasing there is nothing to gather with: full size again.
		settings.TemporalAA = false;
		fixture.RenderFrame(above);
		CHECK(fixture.Renderer->GetRenderSize() == glm::uvec2(RendererFixture::Width, RendererFixture::Height));

		// A HUD rectangle keeps its pixels: laid out for the screen's size, drawn at it.
		settings.TemporalAA = true;
		scene.GetOverlay().AddRect(OverlayRect{ { 200.0f, 100.0f }, { 50.0f, 40.0f }, { 0.0f, 1.0f, 0.0f, 1.0f } });
		const std::vector<uint8_t> hud = fixture.RenderFrame(above);
		const float scale = scene.GetUIScale();
		CHECK(scale == doctest::Approx(1.0f));
		CHECK(RendererFixture::Pixel(hud, 201, 101).g > 0.95f);
		CHECK(RendererFixture::Pixel(hud, 248, 138).g > 0.95f);
		CHECK(RendererFixture::Pixel(hud, 198, 98).r == doctest::Approx(RendererFixture::Pixel(hud, 198, 98).g).epsilon(0.02));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Upscaling: the fire drawn over the picture still hides behind what stands before it")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Entity fire = scene.CreateEntity("Fire");
		auto& flame = fire.AddComponent<FlameComponent>();
		flame.Height = 2.0f;
		flame.Radius = 0.8f;
		flame.Intensity = 4.0f;
		// A wall over the right half of the flame.
		Test::CreateBox(scene, "Wall", { 1.0f, 1.0f, 1.0f }, { 1.0f, 2.0f, 0.1f }, glm::vec4(1.0f));
		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera camera = RenderCamera::Perspective({ 0.0f, 1.0f, 6.0f }, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 40.0f, aspect,
			0.5f, 50.0f);
		SceneRendererSettings& settings = fixture.Renderer->GetSettings();
		settings.TemporalAA = true;
		settings.SceneScale = 0.6f;
		std::vector<uint8_t> pixels;
		for (int frame = 0; frame < 4; frame++)
			pixels = fixture.RenderFrame(camera);
		float left = 0.0f, right = 0.0f;
		for (uint32_t y = 0; y < RendererFixture::Height; y++)
		{
			for (uint32_t x = 0; x < RendererFixture::Width; x++)
				(x < RendererFixture::Width / 2 - 1 ? left : right) += x > RendererFixture::Width / 2 - 2 && x < RendererFixture::Width / 2 + 3
					? 0.0f
					: RendererFixture::Pixel(pixels, x, y).r;
		}
		CHECK(left > 50.0f);
		CHECK(right < 0.02f * left);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Decals darken what is drawn inside their box, on screen as for the guards; nothing outside it")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.6f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Entity ground = Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Entity stain = scene.CreateEntity("Stain");
		stain.Transform().Translation = { -1.0f, 0.0f, 0.0f };
		auto& decal = stain.AddComponent<DecalComponent>();
		decal.HalfExtents = { 1.0f, 0.2f, 1.0f };
		decal.Color = glm::vec3(0.02f);
		decal.Strength = 0.9f;
		decal.Breakup = 0.0f;
		decal.Softness = 0.3f;
		const RenderCamera camera = fixture.Camera();
		const glm::vec3 inside(-1.0f, 0.0f, 0.0f), outside(1.5f, 0.0f, 0.0f);
		auto luminance = [&](const std::vector<uint8_t>& pixels, const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};

		decal.Enabled = false;
		const std::vector<uint8_t> clean = fixture.RenderFrame(camera);
		decal.Enabled = true;
		const std::vector<uint8_t> stained = fixture.RenderFrame(camera);
		CHECK(luminance(stained, inside) < 0.5f * luminance(clean, inside));
		CHECK(luminance(stained, outside) == doctest::Approx(luminance(clean, outside)).epsilon(0.02));

		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		const UUID id = ground.GetUUID();
		const float drawn = Math::Luminance(ApplyDecals(GatherDecals(scene, glm::vec3(0.0f)), inside, glm::vec3(0.8f)));
		CHECK(provider.MarkedAlbedo(id, inside, 0.8f) == doctest::Approx(drawn));
		CHECK(provider.MarkedAlbedo(id, inside, 0.8f) < 0.2f);
		CHECK(provider.MarkedAlbedo(id, outside, 0.8f) == doctest::Approx(0.8f));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Wet after rain: static surfaces darken (as for the guards) and glisten under a lamp; puddles only in hollows")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.15f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Entity ground = Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 10.0f, 0.5f, 10.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		ground.GetComponent<MaterialComponent>().Roughness = 0.9f;
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 1.0f, 0.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 0.6f; // dim: the glints stay below white, where the tone curve would flatten them
		light.Range = 10.0f;
		light.Flicker = 0.0f;
		scene.OnRuntimeStart();
		const RenderCamera camera = fixture.Camera(); // from (0, 4, 8): the lamp's mirror image lies on the floor at z 1.6
		auto luminance = [&](const std::vector<uint8_t>& pixels, const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};
		const glm::vec3 glint(0.0f, 0.0f, 1.6f), aside(-3.5f, 0.0f, 5.5f);
		// The brightest pixel within a few of the lamp's mirror image (a smooth surface's glint is small).
		auto peak = [&](const std::vector<uint8_t>& pixels) {
			const glm::uvec2 centre = RendererFixture::ToPixel(camera, glint);
			float best = 0.0f;
			for (uint32_t y = centre.y - 6; y <= centre.y + 6; y++)
				for (uint32_t x = centre.x - 6; x <= centre.x + 6; x++)
					best = std::max(best, Math::Luminance(RendererFixture::Pixel(pixels, x, y)));
			return best;
		};

		const std::vector<uint8_t> dry = fixture.RenderFrame(camera);
		environment.Wetness = 1.0f;
		environment.PuddleLevel = 1.0f; // no relief (no metallic/roughness texture): no hollow, so no puddle
		const std::vector<uint8_t> wet = fixture.RenderFrame(camera);
		CHECK(luminance(wet, aside) < 0.85f * luminance(dry, aside)); // darker where the lamp's gloss does not reach
		CHECK(luminance(wet, glint) > 1.2f * luminance(dry, glint));  // its reflection glistens
		environment.PuddleLevel = 0.0f;
		CHECK(fixture.RenderFrame(camera) == wet);

		// The guards see the same darkening on the ground; a character stays as it is.
		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		CHECK(provider.MarkedAlbedo(ground.GetUUID(), aside, 0.6f) == doctest::Approx(0.6f * WetAlbedo(1.0f)));
		Entity walker = Test::CreateBox(scene, "Walker", { 3.0f, 1.0f, 0.0f }, { 0.3f, 0.9f, 0.3f }, glm::vec4(0.6f));
		walker.AddComponent<AnimatorComponent>();
		CHECK(provider.MarkedAlbedo(walker.GetUUID(), { 3.0f, 1.0f, 0.0f }, 0.6f) == doctest::Approx(0.6f));
		CHECK(WetAlbedo(0.0f) == 1.0f);
		CHECK(WetAlbedo(0.5f) == doctest::Approx(1.0f - 0.5f * (1.0f - WetAlbedoFloor)));
		CHECK(WetAlbedo(7.0f) == WetAlbedo(1.0f));

		// Relief: the whole floor sunk (height 0 in the metallic/roughness texture's red channel). Below the puddle
		// level it is mirror-smooth water: the lamp's reflection sharpens and brightens.
		std::vector<uint8_t> mr(4 * 4 * 4, 255);
		for (size_t i = 0; i < mr.size(); i += 4)
		{
			mr[i] = 0;
			mr[i + 2] = 0;
		}
		REQUIRE(TextureImporter::WritePNG(fixture.Project.GetAssetDirectory() / "Textures" / "Sunk.png", 4, 4, mr.data(), 16));
		ground.GetComponent<MaterialComponent>().MetallicRoughnessTexture = "Textures/Sunk.png";
		environment.PuddleLevel = 0.0f;
		const std::vector<uint8_t> noPuddle = fixture.RenderFrame(camera);
		environment.PuddleLevel = 0.5f;
		const std::vector<uint8_t> puddle = fixture.RenderFrame(camera);
		CHECK(puddle != noPuddle);
		CHECK(peak(puddle) >= peak(noPuddle));
		environment.Wetness = 0.0f; // dry: no puddle whatever the level
		const std::vector<uint8_t> dried = fixture.RenderFrame(camera);
		CHECK(peak(dried) < peak(noPuddle));

		// A decal's own puddles, in a scene that is dry: water in the hollows inside its box, the rest untouched.
		Entity pool = scene.CreateEntity("Pool");
		pool.Transform().Translation = glint;
		auto& decal = pool.AddComponent<DecalComponent>();
		decal.HalfExtents = { 1.5f, 0.2f, 1.5f };
		decal.Strength = 0.01f;
		decal.Breakup = 0.0f;
		decal.Puddles = 0.0f;
		const float without = peak(fixture.RenderFrame(camera));
		decal.Puddles = 0.6f;
		const std::vector<uint8_t> pooled = fixture.RenderFrame(camera);
		CHECK(peak(pooled) > 1.2f * without);
		CHECK(luminance(pooled, aside) == doctest::Approx(luminance(dried, aside)).epsilon(0.02));
		CHECK(provider.MarkedAlbedo(ground.GetUUID(), glint, 0.6f) == doctest::Approx(0.6f * WetAlbedo(1.0f))); // the guards: as gathered
		ground.GetComponent<MaterialComponent>().MetallicRoughnessTexture.clear(); // no relief, no hollow: no water
		const float flat = peak(fixture.RenderFrame(camera));
		decal.Puddles = 0.0f;
		CHECK(peak(fixture.RenderFrame(camera)) == doctest::Approx(flat));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Parallax occlusion: raised stripes shift as the view turns, not seen straight down, nothing when flat")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.5f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		// 8 x 8 texels: white and raised in the first half of u, black and sunk in the second (the height is the
		// metallic-roughness texture's red channel).
		std::vector<uint8_t> albedo(8 * 8 * 4, 255), mr(8 * 8 * 4, 255);
		for (int y = 0; y < 8; y++)
		{
			for (int x = 0; x < 8; x++)
			{
				uint8_t* a = &albedo[static_cast<size_t>((y * 8 + x) * 4)];
				uint8_t* m = &mr[static_cast<size_t>((y * 8 + x) * 4)];
				const uint8_t high = x < 4 ? 255 : 0;
				a[0] = a[1] = a[2] = high;
				m[0] = high;
				m[2] = 0;
			}
		}
		const auto textures = fixture.Project.GetAssetDirectory() / "Textures";
		REQUIRE(TextureImporter::WritePNG(textures / "Stripes.png", 8, 8, albedo.data(), 32));
		REQUIRE(TextureImporter::WritePNG(textures / "StripesHeight.png", 8, 8, mr.data(), 32));
		Entity ground = Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 3.0f, 0.5f, 3.0f }, glm::vec4(1.0f));
		auto& material = ground.AddOrReplaceComponent<MaterialComponent>();
		material.AlbedoTexture = "Textures/Stripes.png";
		material.MetallicRoughnessTexture = "Textures/StripesHeight.png";
		material.UVScale = { 3.0f, 3.0f };

		const float aspect = static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height);
		const RenderCamera above = RenderCamera::Perspective({ 0.0f, 3.0f, 0.01f }, Math::LookRotation(glm::vec3(0.0f, -1.0f, -0.001f)), 50.0f,
			aspect, 0.1f, 50.0f);
		const RenderCamera oblique = RenderCamera::Perspective({ 0.0f, 0.6f, 2.5f }, Math::LookRotation(glm::normalize(glm::vec3(0.0f, -0.6f, -2.5f))),
			50.0f, aspect, 0.1f, 50.0f);
		const RenderCamera obliqueSide = RenderCamera::Perspective({ 2.5f, 0.6f, 0.0f }, Math::LookRotation(glm::normalize(glm::vec3(-2.5f, -0.6f, 0.0f))),
			50.0f, aspect, 0.1f, 50.0f);
		auto white = [](const std::vector<uint8_t>& pixels) {
			size_t count = 0;
			for (size_t i = 0; i < pixels.size(); i += 4)
				count += pixels[i] > 128 ? 1 : 0;
			return static_cast<float>(count) / static_cast<float>(pixels.size() / 4);
		};

		const std::vector<uint8_t> flatAbove = fixture.RenderFrame(above), flatOblique = fixture.RenderFrame(oblique),
								   flatSide = fixture.RenderFrame(obliqueSide);
		material.Parallax = 0.0f;
		CHECK(fixture.RenderFrame(oblique) == flatOblique); // 0: as before, to the bit
		material.Parallax = 0.1f;
		CHECK(white(fixture.RenderFrame(above)) == doctest::Approx(white(flatAbove)).epsilon(0.03)); // straight down: no shift
		// Seen at a slant, the raised white stripes hide part of the sunk black ones (or the other way), along the
		// stripes' axis whichever way u runs on the face.
		const float slant = std::abs(white(fixture.RenderFrame(oblique)) - white(flatOblique)) +
							std::abs(white(fixture.RenderFrame(obliqueSide)) - white(flatSide));
		CHECK(slant > 0.015f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Colour grading: neutral values change nothing; tints, saturation, contrast and the vignette do what they say")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.3f, 0.2f, 0.1f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 60.0f, 0.5f, 60.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		const RenderCamera camera = fixture.Camera();
		const uint32_t middleX = RendererFixture::Width / 2, middleY = RendererFixture::Height * 3 / 4;
		auto middle = [&](const std::vector<uint8_t>& pixels) { return RendererFixture::Pixel(pixels, middleX, middleY); };
		auto corner = [&](const std::vector<uint8_t>& pixels) { return RendererFixture::Pixel(pixels, 1, RendererFixture::Height - 2); };

		const std::vector<uint8_t> plain = fixture.RenderFrame(camera);
		environment.ShadowTint = environment.HighlightTint = glm::vec3(1.0f);
		environment.Saturation = environment.Contrast = 1.0f;
		CHECK(fixture.RenderFrame(camera) == plain);                       // neutral: the same picture to the bit
		const glm::vec3 base = middle(plain);
		REQUIRE(base.r > base.b + 0.05f);                                  // a warm floor

		environment.Saturation = 0.0f;
		const glm::vec3 grey = middle(fixture.RenderFrame(camera));
		CHECK(std::abs(grey.r - grey.b) < 0.01f);
		environment.Saturation = 1.0f;

		environment.ShadowTint = environment.HighlightTint = glm::vec3(0.8f, 0.9f, 1.2f);
		const glm::vec3 cool = middle(fixture.RenderFrame(camera));
		CHECK(cool.b - cool.r > base.b - base.r);                          // cooler
		environment.ShadowTint = environment.HighlightTint = glm::vec3(1.0f);

		environment.Contrast = 1.5f;
		const glm::vec3 contrasted = middle(fixture.RenderFrame(camera));
		CHECK(Math::Luminance(contrasted) != doctest::Approx(Math::Luminance(base)).epsilon(0.02));
		environment.Contrast = 1.0f;

		environment.Vignette = 0.8f;
		const std::vector<uint8_t> vignetted = fixture.RenderFrame(camera);
		CHECK(Math::Luminance(corner(vignetted)) < 0.7f * Math::Luminance(corner(plain)));
		CHECK(Math::Luminance(middle(vignetted)) == doctest::Approx(Math::Luminance(base)).epsilon(0.03));
		environment.Vignette = 0.0f;

		environment.Grain = 0.5f;
		const std::vector<uint8_t> grainy = fixture.RenderFrame(camera);
		CHECK(grainy != plain);
		CHECK(Math::Luminance(middle(grainy)) == doctest::Approx(Math::Luminance(base)).epsilon(0.3));
		environment.Grain = 0.0f;

		// Values that are not numbers (a script's 0/0) count as neutral: the same picture, not a black one.
		const float nan = std::numeric_limits<float>::quiet_NaN();
		environment.ShadowTint = environment.HighlightTint = glm::vec3(nan);
		environment.Saturation = environment.Contrast = environment.Vignette = environment.Grain = nan;
		CHECK(fixture.RenderFrame(camera) == plain);
		environment.ShadowTint = environment.HighlightTint = glm::vec3(1.0f);
		environment.Saturation = environment.Contrast = 1.0f;
		environment.Vignette = environment.Grain = 0.0f;

		// A look volume: the same change, only while the camera stands in it.
		Entity place = scene.CreateEntity("Look");
		auto& look = place.AddComponent<LookVolumeComponent>();
		look.HalfExtents = glm::vec3(3.0f);
		look.EdgeFade = 0.5f;
		look.BloomIntensity = 0.0f;
		look.Vignette = 0.8f;
		place.Transform().Translation = camera.Position;
		CHECK(fixture.RenderFrame(camera) == vignetted);
		place.Transform().Translation = camera.Position + glm::vec3(10.0f, 0.0f, 0.0f);
		CHECK(fixture.RenderFrame(camera) == plain);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("True black: below the floor every pixel is 0 whatever is laid over it, well above it nothing changes, and off is off")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.012f);
		environment.SkyboxIntensity = 0.0f;
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 60.0f, 0.5f, 60.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		// Somebody in the dark, against a floor much lighter than he is.
		Test::CreateBox(scene, "Figure", { 0.0f, 0.9f, 0.0f }, { 0.3f, 0.9f, 0.3f }, glm::vec4(0.05f, 0.05f, 0.05f, 1.0f));
		const RenderCamera camera = fixture.Camera();
		auto brightest = [](const std::vector<uint8_t>& pixels) {
			uint8_t most = 0;
			for (size_t i = 0; i < pixels.size(); i++)
				if (i % 4 != 3)
					most = std::max(most, pixels[i]);
			return static_cast<int>(most);
		};

		const std::vector<uint8_t> plain = fixture.RenderFrame(camera);
		CHECK(brightest(plain) >= 3); // hardly seen, but a screen turned brighter would show him
		environment.BlackFloor = 0.01f;
		CHECK(brightest(fixture.RenderFrame(camera)) == 0);

		// Everything that is laid over the picture, and a lamp in view whose bloom spreads over the dark.
		environment.BloomIntensity = 0.3f;
		environment.Grain = 1.0f;
		environment.Contrast = 0.6f;
		environment.ShadowTint = glm::vec3(1.5f);
		Entity glow = Test::CreateBox(scene, "Glow", { 1.5f, 1.0f, 0.0f }, { 0.2f, 0.2f, 0.2f }, glm::vec4(1.0f), 20.0f);
		const std::vector<uint8_t> withGlow = fixture.RenderFrame(camera);
		size_t lit = 0;
		for (size_t i = 0; i < withGlow.size(); i += 4)
			lit += withGlow[i] != 0 || withGlow[i + 1] != 0 || withGlow[i + 2] != 0;
		CHECK(lit > 0);
		CHECK(lit < withGlow.size() / 4 / 20); // the glowing thing itself, and no halo with a figure in it
		scene.DestroyEntity(glow);
		environment.BloomIntensity = environment.Grain = 0.0f;
		environment.Contrast = 1.0f;
		environment.ShadowTint = glm::vec3(1.0f);

		environment.BlackFloor = std::numeric_limits<float>::quiet_NaN();
		CHECK(fixture.RenderFrame(camera) == plain); // not a number: off
		// In the light the floor changes nothing.
		environment.AmbientColor = glm::vec3(0.5f);
		environment.BlackFloor = 0.0f;
		const std::vector<uint8_t> bright = fixture.RenderFrame(camera);
		environment.BlackFloor = 0.0001f;
		CHECK(fixture.RenderFrame(camera) == bright);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Blackness takes a mesh and nothing around it: 1 is exactly black, half is half the light, 0 and nonsense change nothing")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.1f);
		environment.EnvironmentIntensity = environment.SkyboxIntensity = environment.BloomIntensity = 0.0f;
		environment.SSAOEnabled = false;
		environment.VolumetricFog = false;
		environment.BlackFloor = 0.0001f; // no dithering on what is black
		Entity ball = scene.CreateEntity("Ball");
		ball.AddComponent<MeshComponent>().Mesh = "builtin:sphere";
		ball.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.0f, 0.0f);
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 60.0f, 0.5f, 60.0f }, glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));
		const RenderCamera camera = fixture.Camera();

		const std::vector<uint8_t> plain = fixture.RenderFrame(camera);
		ball.GetComponent<MeshComponent>().Blackness = 1.0f;
		const std::vector<uint8_t> dark = fixture.RenderFrame(camera);
		size_t black = 0, lighter = 0;
		for (size_t i = 0; i < dark.size(); i += 4)
		{
			if (dark[i] == plain[i] && dark[i + 1] == plain[i + 1] && dark[i + 2] == plain[i + 2])
				continue;
			black += dark[i] == 0 && dark[i + 1] == 0 && dark[i + 2] == 0;
			lighter += dark[i] > plain[i] + 1; // its edge is smoothed with what is behind it: darker or the same
		}
		CHECK(black > 100);
		CHECK(lighter < black / 10);

		auto sum = [](const std::vector<uint8_t>& pixels) {
			uint64_t total = 0;
			for (size_t i = 0; i < pixels.size(); i++)
				total += i % 4 != 3 ? pixels[i] : 0;
			return total;
		};
		ball.GetComponent<MeshComponent>().Blackness = 0.5f;
		const uint64_t half = sum(fixture.RenderFrame(camera));
		CHECK(half > sum(dark));
		CHECK(half < sum(plain));
		ball.GetComponent<MeshComponent>().Blackness = 7.0f;
		CHECK(fixture.RenderFrame(camera) == dark);
		ball.GetComponent<MeshComponent>().Blackness = std::numeric_limits<float>::quiet_NaN();
		CHECK(fixture.RenderFrame(camera) == plain);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A room's bounce light fills its corners its lamp does not reach, on screen as for the guards")
	{
		// A lamp of short range in a room: without Bounce the far end of its floor is black; with Bounce 0.4 the room's
		// sides give back a soft fill there, and the guards' light (GatherLighting) rises by the same amount.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f }, glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
		Entity room = scene.CreateEntity("Room");
		room.Transform().Translation = { -2.0f, 1.5f, 0.0f };
		auto& bounds = room.AddComponent<RoomComponent>();
		bounds.HalfExtents = { 2.0f, 1.5f, 3.0f };
		bounds.SkyLight = 0.0f;
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { -2.0f, 2.5f, -2.5f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Color = glm::vec3(1.0f);
		light.Intensity = 20.0f;
		light.Range = 1.5f;
		light.Flicker = 0.0f;
		const RenderCamera camera = fixture.Camera();
		const glm::vec3 farPoint(-2.0f, 0.0f, 2.0f), outsidePoint(2.0f, 0.0f, 0.0f);
		auto luminance = [&](const std::vector<uint8_t>& pixels, const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};
		auto perceived = [&](const glm::vec3& point) {
			AnalyticLuminanceProvider provider(scene);
			provider.BeginFrame(0.0f);
			return provider.GatherLighting(point + glm::vec3(0.0f, 0.02f, 0.0f), {}).Ambient;
		};

		const std::vector<uint8_t> dark = fixture.RenderFrame(camera);
		CHECK(luminance(dark, farPoint) < 0.01f);
		CHECK(perceived(farPoint) == doctest::Approx(0.0f));

		bounds.Bounce = 0.4f;
		const std::vector<uint8_t> filled = fixture.RenderFrame(camera);
		const float expected = 0.4f * 4.0f * glm::pi<float>() * 20.0f / (8.0f * (2.0f * 1.5f + 1.5f * 3.0f + 2.0f * 3.0f) * 0.6f);
		CHECK(GatherRooms(scene).front().Fill.x == doctest::Approx(expected));
		CHECK(luminance(filled, farPoint) > 0.05f);
		CHECK(luminance(filled, outsidePoint) < 0.01f);   // nothing outside the room
		CHECK(perceived(farPoint) == doctest::Approx(expected));
		CHECK(perceived(outsidePoint) == doctest::Approx(0.0f));
		light.Enabled = false;                            // a lamp put out takes its bounce with it
		CHECK(GatherRooms(scene).front().Fill.x == doctest::Approx(0.0f));
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("The probes' bounce light on screen is what the guards read: two rooms, one turned, floor and wall")
	{
		// The picture's tone mapping hides the light's amount, so it is asked the other way round: with the scene
		// stopped the room is filled evenly (Fill, a known amount); a lamp made so strong that Fill equals what the
		// guards read at a point must draw that point as the running scene does.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		environment.VolumetricFog = false;
		environment.ContactShadowLength = 0.0f;
		Test::CreateBox(scene, "Ground", { 0.0f, -0.5f, 0.0f }, { 30.0f, 0.5f, 30.0f });
		Test::CreateBox(scene, "Back", { 0.0f, 1.5f, -3.25f }, { 8.0f, 1.5f, 0.25f });
		constexpr float Strength = 80.0f;
		std::vector<Entity> lamps;
		auto addRoom = [&](const glm::vec3& centre, const glm::vec3& halfExtents, float degrees, const glm::vec3& lampAt) {
			Entity room = scene.CreateEntity("Room");
			room.Transform().Translation = centre;
			room.Transform().Rotation = glm::angleAxis(glm::radians(degrees), glm::vec3(0.0f, 1.0f, 0.0f));
			auto& bounds = room.AddComponent<RoomComponent>();
			bounds.HalfExtents = halfExtents;
			bounds.SkyLight = 0.0f;
			bounds.Bounce = 0.4f;
			Entity lamp = scene.CreateEntity("Lamp");
			lamp.Transform().Translation = lampAt;
			auto& light = lamp.AddComponent<PointLightComponent>();
			light.Color = glm::vec3(1.0f);
			light.Intensity = Strength;
			light.Range = 1.5f; // the points below lie beyond it: bounce light only
			light.Flicker = 0.0f;
			lamps.push_back(lamp);
		};
		addRoom({ -2.5f, 1.5f, 0.0f }, { 2.0f, 1.5f, 3.0f }, 0.0f, { -3.8f, 1.0f, -2.5f });
		addRoom({ 2.5f, 1.5f, 0.0f }, { 3.0f, 1.5f, 2.0f }, 90.0f, { 3.8f, 1.0f, -2.5f }); // long along world Z once turned

		struct Probe
		{
			glm::vec3 Point, Normal;
			size_t Lamp;
		};
		const std::vector<Probe> points = { { { -1.5f, 0.0f, -1.0f }, { 0.0f, 1.0f, 0.0f }, 0 }, { { -2.5f, 0.0f, 1.5f }, { 0.0f, 1.0f, 0.0f }, 0 },
			{ { -1.5f, 1.2f, -3.0f }, { 0.0f, 0.0f, 1.0f }, 0 }, { { 1.5f, 0.0f, -1.0f }, { 0.0f, 1.0f, 0.0f }, 1 },
			{ { 1.5f, 1.2f, -3.0f }, { 0.0f, 0.0f, 1.0f }, 1 } };
		const RenderCamera camera = fixture.Camera();
		auto drawn = [&](const std::vector<uint8_t>& pixels, const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};

		scene.OnRuntimeStart();
		const std::vector<RoomBox> rooms = GatherRooms(scene);
		REQUIRE(rooms.size() == 2);
		REQUIRE(rooms[0].Probes);
		REQUIRE(rooms[1].Probes);
		const std::vector<uint8_t> running = fixture.RenderFrame(camera);
		std::vector<float> read;
		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		for (const Probe& at : points)
			read.push_back(provider.GatherLighting(at.Point, {}).AmbientFacing(at.Normal));
		scene.OnRuntimeStop();

		CHECK(*std::max_element(read.begin(), read.end()) > 1.5f * *std::min_element(read.begin(), read.end())); // not even
		for (size_t i = 0; i < points.size(); i++)
		{
			CAPTURE(i);
			CAPTURE(read[i]);
			auto& light = lamps[points[i].Lamp].GetComponent<PointLightComponent>();
			const float fill = FillAt(GatherRooms(scene), points[i].Point, points[i].Normal).x;
			light.Intensity = Strength * read[i] / fill;
			const std::vector<uint8_t> even = fixture.RenderFrame(camera);
			light.Intensity = Strength;
			const float expected = drawn(even, points[i].Point);
			CHECK(expected > 0.1f);
			CHECK(std::abs(drawn(running, points[i].Point) - expected) < 0.006f + 0.02f * expected);
		}
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Guards' fog glow agrees with the renderer's: the CPU estimate along sight lines matches the froxels")
	{
		// Perception integrates the fog's glow on the CPU (FogMedium::Integrate with the lamps' FogLight); the
		// renderer in its froxel grid. Lit fog with a lamp shadowed by a wall, a lamp without a shadow map, a
		// bank of mist and the fog's own glow; sight lines at eye level through all of it, compared at several
		// depths. The first frame of a scene has no temporal history (jitter 0.5): the grid is deterministic.
		// Tolerance (docs/Perception.md): glow within 20% or 0.002, transmittance within 0.03. Measured on an M1 Pro:
		// worst 16% on dim lines in the wall's shadow (the GPU's coarse one-tap shadow), 2-5% elsewhere.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.FogColor = glm::vec3(0.01f);
		environment.FogDensity = 0.06f;
		environment.FogScattering = 0.5f;
		environment.FogAnisotropy = 0.3f;
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Test::CreateBox(scene, "Wall", { 0.6f, 1.5f, -8.0f }, { 0.05f, 3.0f, 3.0f }, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
		auto addLamp = [&](const glm::vec3& position, float intensity, float range, bool shadows) {
			Entity lamp = scene.CreateEntity("Lamp");
			lamp.Transform().Translation = position;
			auto& light = lamp.AddComponent<PointLightComponent>();
			light.Intensity = intensity;
			light.Range = range;
			light.Flicker = 0.0f;
			light.CastShadows = shadows;
		};
		addLamp({ -1.5f, 1.5f, -8.0f }, 20.0f, 8.0f, true);   // the wall at x = 0.6 shades the air beyond it
		addLamp({ 3.0f, 1.5f, -15.0f }, 15.0f, 6.0f, false);  // no shadow map: FogUnshadowedLight
		Entity mist = scene.CreateEntity("Mist");
		mist.Transform().Translation = { -2.0f, 1.5f, -20.0f };
		auto& bank = mist.AddComponent<FogVolumeComponent>();
		bank.HalfExtents = { 3.0f, 2.0f, 3.0f };
		bank.Density = 0.3f;
		bank.EdgeFade = 1.0f;
		scene.OnRuntimeStart();

		const glm::vec3 eye(0.0f, 1.5f, 4.0f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		fixture.RenderFrame(camera);
		std::vector<glm::vec4> volume;
		glm::uvec3 size(0);
		REQUIRE(fixture.Renderer->ReadFogVolume(volume, size));
		REQUIRE(size == glm::uvec3(fixture.Renderer->GetSettings().FogGridWidth, fixture.Renderer->GetSettings().FogGridHeight,
							 fixture.Renderer->GetSettings().FogGridDepth));
		const float fogDistance = fixture.Renderer->GetSettings().FogDistance;

		AnalyticLuminanceProvider provider(scene);
		provider.BeginFrame(0.0f);
		const FogMedium medium = FogMedium::FromScene(scene);
		const glm::mat4 inverseViewProjection = glm::inverse(camera.Projection * camera.View);
		const glm::vec3 forward(0.0f, 0.0f, -1.0f);

		int compared = 0, glowing = 0;
		float worstGlow = 0.0f, worstTransmittance = 0.0f;
		for (const uint32_t column : { 40u, 60u, 72u, 88u, 100u, 120u })
		{
			for (const uint32_t slice : { 20u, 30u, 38u, 44u, 50u })
			{
				// The froxel column's ray, as shaders/Fog.hlsl builds it, out to the slice's far end.
				const uint32_t row = size.y / 2;
				const glm::vec2 uv = (glm::vec2(column, row) + 0.5f) / glm::vec2(size.x, size.y);
				const glm::vec4 farPlane = inverseViewProjection * glm::vec4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
				const glm::vec3 direction = glm::normalize(glm::vec3(farPlane) / farPlane.w - eye);
				const float w = static_cast<float>(slice + 1) / static_cast<float>(size.z);
				const float distance = fogDistance * w * w / glm::dot(direction, forward);
				const FogPath cpu = medium.Integrate(eye, eye + direction * distance, [&](const glm::vec3& point) {
					return provider.FogLight(point, glm::normalize(eye - point), medium.Anisotropy);
				});
				const glm::vec4 gpu = volume[(static_cast<size_t>(slice) * size.y + row) * size.x + column];
				const float gpuGlow = Math::Luminance(glm::vec3(gpu));
				CAPTURE(column);
				CAPTURE(slice);
				CAPTURE(cpu.InScattered);
				CAPTURE(gpuGlow);
				CAPTURE(cpu.Transmittance);
				CAPTURE(gpu.a);
				CHECK(std::abs(cpu.Transmittance - gpu.a) <= 0.03f);
				CHECK(std::abs(cpu.InScattered - gpuGlow) <= std::max(0.2f * gpuGlow, 0.002f));
				compared++;
				glowing += gpuGlow > 0.05f ? 1 : 0;
				if (gpuGlow > 0.01f)
					worstGlow = std::max(worstGlow, std::abs(cpu.InScattered - gpuGlow) / gpuGlow);
				worstTransmittance = std::max(worstTransmittance, std::abs(cpu.Transmittance - gpu.a));
			}
		}
		MESSAGE("worst glow difference ", worstGlow * 100.0f, "% (where it glows), worst transmittance difference ", worstTransmittance);
		CHECK(compared == 30);
		CHECK(glowing >= 10); // most lines pass through lamp-lit fog: the comparison is about the glow
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A fog volume shows as a bank of haze lit by the lamp inside it; clear air around it stays black")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.FogColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Entity bank = scene.CreateEntity("Bank");
		bank.Transform().Translation = { -2.0f, 1.0f, -5.0f };
		auto& volume = bank.AddComponent<FogVolumeComponent>();
		volume.HalfExtents = { 1.5f, 1.5f, 1.5f };
		volume.Density = 0.5f;
		volume.EdgeFade = 0.2f;
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 1.0f, -5.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 10.0f;
		light.Range = 8.0f;

		const glm::vec3 eye(0.0f, 1.0f, 3.0f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		const glm::uvec2 inBank = RendererFixture::ToPixel(camera, { -2.0f, 1.0f, -5.0f });
		const glm::uvec2 mirror = RendererFixture::ToPixel(camera, { 2.0f, 1.0f, -5.0f }); // as close to the lamp, no fog
		CHECK(Math::Luminance(RendererFixture::Pixel(pixels, inBank.x, inBank.y)) > 0.1f);
		CHECK(Math::Luminance(RendererFixture::Pixel(pixels, mirror.x, mirror.y)) < 0.02f);
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A gas bolt's mist: a green sphere of fog glowing in the dark with no edge, on screen as for the guards")
	{
		// No lamps, no fog colour, no ambient: all that shows is the cloud's own glow, in its colour.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.FogColor = glm::vec3(0.0f);
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Entity cloud = scene.CreateEntity("Cloud");
		cloud.Transform().Translation = { 0.0f, 1.0f, -5.0f };
		auto& mist = cloud.AddComponent<FogVolumeComponent>();
		mist.Shape = FogVolumeShape::Sphere;
		mist.HalfExtents = { 2.0f, 1.5f, 2.0f };
		mist.Density = 0.6f;
		mist.EdgeFade = 1.5f;
		mist.Color = { 0.5f, 1.0f, 0.4f };
		mist.Glow = 0.3f;
		scene.OnRuntimeStart();

		const glm::vec3 eye(0.0f, 1.0f, 3.0f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		auto luminanceAt = [&](const glm::vec3& point) {
			const glm::uvec2 pixel = RendererFixture::ToPixel(camera, point);
			return Math::Luminance(RendererFixture::Pixel(pixels, pixel.x, pixel.y));
		};
		const glm::uvec2 middlePixel = RendererFixture::ToPixel(camera, { 0.0f, 1.0f, -5.0f });
		const glm::vec3 middle = RendererFixture::Pixel(pixels, middlePixel.x, middlePixel.y);
		MESSAGE("the cloud's middle ", middle.r, " ", middle.g, " ", middle.b);
		CHECK(Math::Luminance(middle) > 0.1f);
		CHECK(middle.g > middle.r * 1.2f); // green (after tone mapping and sRGB, which bring the channels closer)
		CHECK(middle.g > middle.b * 1.2f);
		// Thinning out towards its side with no edge: brighter inside, nearly nothing by the rim, nothing outside.
		const float inner = luminanceAt({ 1.0f, 1.0f, -5.0f });
		const float rim = luminanceAt({ 1.85f, 1.0f, -5.0f });
		const float outside = luminanceAt({ 2.6f, 1.0f, -5.0f });
		MESSAGE("inner ", inner, ", rim ", rim, ", outside ", outside);
		CHECK(inner < Math::Luminance(middle));
		CHECK(rim < inner * 0.25f);
		CHECK(outside < 0.01f);

		// The froxels agree with FogMedium: what gets through and the glow on the way.
		std::vector<glm::vec4> volume;
		glm::uvec3 size(0);
		REQUIRE(fixture.Renderer->ReadFogVolume(volume, size));
		const FogMedium medium = FogMedium::FromScene(scene);
		REQUIRE(medium.Boxes.size() == 1);
		const float fogDistance = fixture.Renderer->GetSettings().FogDistance;
		const glm::mat4 inverseViewProjection = glm::inverse(camera.Projection * camera.View);
		float worstTransmittance = 0.0f, worstGlow = 0.0f;
		int glowing = 0;
		for (const uint32_t column : { 40u, 52u, 64u, 76u, 88u })
		{
			for (const uint32_t slice : { 30u, 36u, 42u, 50u })
			{
				const uint32_t row = size.y / 2;
				const glm::vec2 uv = (glm::vec2(column, row) + 0.5f) / glm::vec2(size.x, size.y);
				const glm::vec4 farPlane = inverseViewProjection * glm::vec4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
				const glm::vec3 direction = glm::normalize(glm::vec3(farPlane) / farPlane.w - eye);
				const float w = static_cast<float>(slice + 1) / static_cast<float>(size.z);
				const float distance = fogDistance * w * w / glm::dot(direction, glm::vec3(0.0f, 0.0f, -1.0f));
				const FogPath cpu = medium.Integrate(eye, eye + direction * distance, {});
				const glm::vec4 gpu = volume[(static_cast<size_t>(slice) * size.y + row) * size.x + column];
				const float gpuGlow = Math::Luminance(glm::vec3(gpu));
				CAPTURE(column);
				CAPTURE(slice);
				CAPTURE(cpu.InScattered);
				CAPTURE(gpuGlow);
				CHECK(std::abs(cpu.Transmittance - gpu.a) <= 0.03f);
				CHECK(std::abs(cpu.InScattered - gpuGlow) <= std::max(0.1f * gpuGlow, 0.005f));
				worstTransmittance = std::max(worstTransmittance, std::abs(cpu.Transmittance - gpu.a));
				if (gpuGlow > 0.01f)
				{
					glowing++;
					worstGlow = std::max(worstGlow, std::abs(cpu.InScattered - gpuGlow) / gpuGlow);
				}
			}
		}
		MESSAGE("worst glow difference ", worstGlow * 100.0f, "%, worst transmittance difference ", worstTransmittance);
		CHECK(glowing >= 6);
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("A Clear fog volume keeps the lit fog out of a room on screen as for the guards; outside it still glows")
	{
		// Fog over everything and a lamp in the middle; a long Clear room on the left, from just beside the eye to
		// past the lamp. The froxels through the room hold no fog (as FogMedium says); the right glows as before.
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto& environment = scene.CreateEntity("Environment").AddComponent<EnvironmentComponent>();
		environment.AmbientColor = glm::vec3(0.0f);
		environment.FogColor = glm::vec3(0.0f);
		environment.FogDensity = 0.15f;
		environment.SSAOEnabled = false;
		environment.BloomIntensity = 0.0f;
		Entity room = scene.CreateEntity("Room");
		room.Transform().Translation = { -2.5f, 1.0f, -3.0f };
		auto& clear = room.AddComponent<FogVolumeComponent>();
		clear.Mode = FogVolumeMode::Clear;
		clear.HalfExtents = { 2.0f, 2.0f, 7.0f };
		clear.EdgeFade = 0.25f;
		Entity lamp = scene.CreateEntity("Lamp");
		lamp.Transform().Translation = { 0.0f, 1.0f, -5.0f };
		auto& light = lamp.AddComponent<PointLightComponent>();
		light.Intensity = 10.0f;
		light.Range = 8.0f;
		light.Flicker = 0.0f;
		scene.OnRuntimeStart();

		const glm::vec3 eye(0.0f, 1.0f, 3.0f);
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(glm::vec3(0.0f, 0.0f, -1.0f)), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const std::vector<uint8_t> pixels = fixture.RenderFrame(camera);
		// Through the room: little glow (the line still crosses a little fog by the eye and past the room's back);
		// on the right of the lamp, as much as ever.
		const glm::uvec2 inRoom = RendererFixture::ToPixel(camera, { -2.0f, 1.0f, -5.0f });
		const glm::uvec2 mirror = RendererFixture::ToPixel(camera, { 2.0f, 1.0f, -5.0f });
		const float roomGlow = Math::Luminance(RendererFixture::Pixel(pixels, inRoom.x, inRoom.y));
		const float outsideGlow = Math::Luminance(RendererFixture::Pixel(pixels, mirror.x, mirror.y));
		MESSAGE("glow through the room ", roomGlow, ", outside it ", outsideGlow);
		CHECK(outsideGlow > 0.05f);
		CHECK(roomGlow < outsideGlow * 0.4f);

		// The froxels' transmittance agrees with FogMedium along lines through the room and beside it.
		std::vector<glm::vec4> volume;
		glm::uvec3 size(0);
		REQUIRE(fixture.Renderer->ReadFogVolume(volume, size));
		const FogMedium medium = FogMedium::FromScene(scene);
		REQUIRE(medium.Clears.size() == 1);
		const float fogDistance = fixture.Renderer->GetSettings().FogDistance;
		const glm::mat4 inverseViewProjection = glm::inverse(camera.Projection * camera.View);
		float worst = 0.0f;
		for (const uint32_t column : { 30u, 50u, 64u, 80u, 100u })
		{
			for (const uint32_t slice : { 30u, 38u, 44u })
			{
				const uint32_t row = size.y / 2;
				const glm::vec2 uv = (glm::vec2(column, row) + 0.5f) / glm::vec2(size.x, size.y);
				const glm::vec4 farPlane = inverseViewProjection * glm::vec4(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f, 1.0f, 1.0f);
				const glm::vec3 direction = glm::normalize(glm::vec3(farPlane) / farPlane.w - eye);
				const float w = static_cast<float>(slice + 1) / static_cast<float>(size.z);
				const float distance = fogDistance * w * w / glm::dot(direction, glm::vec3(0.0f, 0.0f, -1.0f));
				const float cpu = std::exp(-medium.OpticalDepth(eye, eye + direction * distance));
				const float gpu = volume[(static_cast<size_t>(slice) * size.y + row) * size.x + column].a;
				CAPTURE(column);
				CAPTURE(slice);
				CHECK(std::abs(cpu - gpu) <= 0.03f);
				worst = std::max(worst, std::abs(cpu - gpu));
			}
		}
		MESSAGE("worst transmittance difference ", worst);
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Fog of war darkens and greys what the thief does not see, and leaves out guards there")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		auto glowingBox = [&](const std::string& name, const glm::vec3& position, const glm::vec3& color) {
			Entity box = Test::CreateBox(scene, name, position, glm::vec3(0.5f), glm::vec4(color, 1.0f), 1.0f);
			box.GetComponent<MaterialComponent>().EmissiveColor = color;
			return box;
		};
		Test::CreateBox(scene, "Floor", { 0.0f, -0.5f, 0.0f }, { 20.0f, 0.5f, 20.0f }, glm::vec4(0.1f, 0.1f, 0.1f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.5f, -3.1f }, { 1.5f, 1.5f, 0.1f }, glm::vec4(0.1f, 0.1f, 0.1f, 1.0f));
		glowingBox("Seen", { 1.0f, 0.5f, -1.5f }, { 0.0f, 1.0f, 0.0f });
		glowingBox("BehindWall", { -0.6f, 0.5f, -6.0f }, { 1.0f, 0.0f, 0.0f });
		// A guard behind the wall: his body is a child without a collider.
		Entity guard = scene.CreateEntity("Guard");
		guard.Transform().Translation = { 0.8f, 0.0f, -6.0f };
		guard.AddComponent<PerceptionComponent>();
		Entity body = glowingBox("GuardBody", { 0.0f, 0.5f, 0.0f }, { 0.0f, 0.0f, 1.0f });
		body.RemoveComponent<BoxColliderComponent>();
		scene.SetParent(body, guard, false);
		// The lantern he carries: its light goes with him (a lamp on a wall would stay lit).
		Entity lantern = scene.CreateEntity("Lantern");
		lantern.AddComponent<PointLightComponent>().Range = 6.0f;
		scene.SetParent(lantern, guard, false);
		lantern.Transform().Translation = { 0.0f, 1.2f, 0.0f };

		Entity thief = scene.CreateEntity("Thief");
		thief.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		thief.AddComponent<CharacterControllerComponent>();
		auto& fog = thief.AddComponent<FogOfWarComponent>();
		fog.Brightness = 0.2f;
		fog.Saturation = 0.0f;
		// High above and behind him, looking over the wall: his cone faces -Z like the camera.
		const glm::vec3 eye(0.0f, 9.0f, 4.0f), target(0.0f, 0.0f, -4.0f);
		Entity cameraEntity = scene.CreateEntity("Camera");
		cameraEntity.Transform().Translation = eye;
		cameraEntity.Transform().Rotation = Math::LookRotation(target - eye);
		cameraEntity.AddComponent<CameraComponent>();
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(target - eye), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);

		scene.OnRuntimeStart();
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		REQUIRE(scene.GetFogOfWarSystem()->GetView());

		const glm::uvec2 seen = RendererFixture::ToPixel(camera, { 1.0f, 1.0f, -1.5f });
		const glm::uvec2 behind = RendererFixture::ToPixel(camera, { -0.6f, 1.0f, -6.0f });
		const glm::uvec2 guardPixel = RendererFixture::ToPixel(camera, { 0.8f, 1.0f, -6.0f });

		const std::vector<uint8_t> fogged = fixture.RenderFrame(camera);
		const glm::vec3 seenColor = RendererFixture::Pixel(fogged, seen.x, seen.y);
		const glm::vec3 behindColor = RendererFixture::Pixel(fogged, behind.x, behind.y);
		CHECK(seenColor.g > 0.5f); // in view: as it is
		CHECK(seenColor.g > seenColor.r + 0.4f);
		CHECK(std::abs(behindColor.r - behindColor.g) < 0.05f); // behind the wall: grey
		CHECK(scene.GetFogOfWarSystem()->IsHidden(guard));
		const uint32_t lightsFogged = fixture.Renderer->GetStatistics().Lights;

		// The testing switch shows everything as it is.
		scene.GetFogOfWarSystem()->SetForcedOff(true);
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const std::vector<uint8_t> clear = fixture.RenderFrame(camera);
		const glm::vec3 behindClear = RendererFixture::Pixel(clear, behind.x, behind.y);
		CHECK(behindClear.r > 0.5f);
		CHECK(behindClear.r > behindColor.r + 0.2f);
		CHECK(RendererFixture::Pixel(clear, guardPixel.x, guardPixel.y).b > 0.5f);
		CHECK(fixture.Renderer->GetStatistics().Lights == lightsFogged + 1); // his lantern shines again

		// Fog that changes nothing on screen still leaves the guard out: he is not drawn at all.
		scene.GetFogOfWarSystem()->SetForcedOff(false);
		fog.Brightness = 1.0f;
		fog.Saturation = 1.0f;
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const std::vector<uint8_t> unseen = fixture.RenderFrame(camera);
		CHECK(RendererFixture::Pixel(unseen, behind.x, behind.y).r > 0.5f);
		CHECK(RendererFixture::Pixel(unseen, guardPixel.x, guardPixel.y).b < 0.2f);
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Fog of war darkens what is not seen, not the mist in front of it")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		Test::CreateBox(scene, "Floor", { 0.0f, -0.5f, 0.0f }, { 20.0f, 0.5f, 20.0f }, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
		Test::CreateBox(scene, "Wall", { 0.0f, 1.5f, -3.1f }, { 3.0f, 1.5f, 0.1f }, glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
		Entity lit = Test::CreateBox(scene, "BehindWall", { -0.8f, 0.5f, -6.0f }, glm::vec3(0.5f), glm::vec4(1.0f), 1.0f);
		lit.GetComponent<MaterialComponent>().EmissiveColor = glm::vec3(1.0f);
		Entity sky = scene.CreateEntity("Environment");
		auto& environment = sky.AddComponent<EnvironmentComponent>();
		environment.FogColor = { 0.2f, 0.2f, 0.2f };
		environment.FogDensity = 0.05f;

		Entity thief = scene.CreateEntity("Thief");
		thief.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		thief.AddComponent<CharacterControllerComponent>();
		auto& fog = thief.AddComponent<FogOfWarComponent>();
		fog.Brightness = 0.2f;
		const glm::vec3 eye(0.0f, 9.0f, 4.0f), target(0.0f, 0.0f, -4.0f);
		Entity cameraEntity = scene.CreateEntity("Camera");
		cameraEntity.Transform().Translation = eye;
		cameraEntity.Transform().Rotation = Math::LookRotation(target - eye);
		cameraEntity.AddComponent<CameraComponent>();
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(target - eye), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const glm::uvec2 floor = RendererFixture::ToPixel(camera, { 1.2f, 0.0f, -5.5f });
		const glm::uvec2 box = RendererFixture::ToPixel(camera, { -0.8f, 1.0f, -6.0f });

		scene.OnRuntimeStart();
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const std::vector<uint8_t> fogged = fixture.RenderFrame(camera);
		scene.GetFogOfWarSystem()->SetForcedOff(true);
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const std::vector<uint8_t> clear = fixture.RenderFrame(camera);
		// The black floor behind the wall: all its light is the mist's, and it stays.
		const float mist = RendererFixture::Pixel(clear, floor.x, floor.y).g;
		CHECK(mist > 0.1f);
		CHECK(RendererFixture::Pixel(fogged, floor.x, floor.y).g > mist * 0.85f);
		// The glowing box beside it: its own light is dimmed.
		CHECK(RendererFixture::Pixel(fogged, box.x, box.y).g < RendererFixture::Pixel(clear, box.x, box.y).g * 0.8f);
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}

	TEST_CASE("Fog of war: what a character carries on a bone never hides what lies behind it, a post there does")
	{
		RendererFixture fixture;
		Scene& scene = fixture.SceneInstance;
		Test::CreateBox(scene, "Floor", { 0.0f, -0.5f, 0.0f }, { 20.0f, 0.5f, 20.0f }, glm::vec4(0.1f, 0.1f, 0.1f, 1.0f));
		Entity beyond = Test::CreateBox(scene, "Beyond", { 0.0f, 0.5f, -5.0f }, glm::vec3(0.5f), glm::vec4(0.0f, 1.0f, 0.0f, 1.0f), 1.0f);
		beyond.GetComponent<MaterialComponent>().EmissiveColor = { 0.0f, 1.0f, 0.0f };
		// A tall pole between the thief and the box, taller than his eyes, held by someone who is not a guard (no
		// collider: the physics rays of FogOfWarSystem do not meet it either way).
		Entity holder = scene.CreateEntity("Holder");
		holder.Transform().Translation = { 0.0f, 0.0f, -2.5f };
		Entity pole = Test::CreateBox(scene, "Pole", { 0.0f, 1.0f, 0.0f }, { 0.25f, 1.0f, 0.1f }, glm::vec4(0.1f, 0.1f, 0.1f, 1.0f));
		pole.RemoveComponent<BoxColliderComponent>();
		scene.SetParent(pole, holder, false);

		Entity thief = scene.CreateEntity("Thief");
		thief.Transform().Translation = { 0.0f, 0.05f, 0.0f };
		thief.AddComponent<CharacterControllerComponent>();
		auto& fog = thief.AddComponent<FogOfWarComponent>();
		fog.Brightness = 0.2f;
		fog.Saturation = 0.0f;
		const glm::vec3 eye(0.0f, 9.0f, 4.0f), target(0.0f, 0.0f, -4.0f);
		Entity cameraEntity = scene.CreateEntity("Camera");
		cameraEntity.Transform().Translation = eye;
		cameraEntity.Transform().Rotation = Math::LookRotation(target - eye);
		cameraEntity.AddComponent<CameraComponent>();
		const RenderCamera camera = RenderCamera::Perspective(eye, Math::LookRotation(target - eye), 60.0f,
			static_cast<float>(RendererFixture::Width) / static_cast<float>(RendererFixture::Height), 0.1f, 100.0f);
		const glm::uvec2 pixel = RendererFixture::ToPixel(camera, { 0.0f, 1.0f, -5.0f });

		scene.OnRuntimeStart();
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		// A post standing there: the box behind it is out of sight, grey.
		const glm::vec3 hidden = RendererFixture::Pixel(fixture.RenderFrame(camera), pixel.x, pixel.y);
		CHECK(hidden.g < 0.4f);
		// The same pole carried (on a bone of its holder's body): the box is seen, green.
		pole.AddComponent<BoneAttachmentComponent>().Bone = "hand_r";
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const glm::vec3 seen = RendererFixture::Pixel(fixture.RenderFrame(camera), pixel.x, pixel.y);
		CHECK(seen.g > 0.5f);
		CHECK(seen.g > seen.r + 0.4f);
		scene.OnRuntimeStop();
		CHECK(fixture.Device->GetErrorCount() == 0);
	}
}

TEST_SUITE("Renderer")
{
	TEST_CASE("Vulkan device choice prefers MoltenVK, can be forced to another driver and is otherwise stable")
	{
		// What vulkaninfo shows on an M1 Pro with the LunarG SDK: the same GPU through two drivers,
		// KosmicKrisp first.
		const std::vector<VulkanDeviceCandidate> mac = {
			{ "Apple M1 Pro", "KosmicKrisp", VulkanDeviceKind::Integrated, true },
			{ "Apple M1 Pro", "MoltenVK", VulkanDeviceKind::Integrated, true },
		};

		SUBCASE("MoltenVK wins a tie whatever its position")
		{
			const VulkanDeviceChoice choice = ChooseVulkanDevice(mac, "");
			REQUIRE(choice.Index);
			CHECK(mac[*choice.Index].DriverName == "MoltenVK");
			CHECK_FALSE(choice.Forced);
			CHECK_FALSE(choice.RequestIgnored);

			const std::vector<VulkanDeviceCandidate> reversed = { mac[1], mac[0] };
			CHECK(reversed[*ChooseVulkanDevice(reversed, "").Index].DriverName == "MoltenVK");
		}

		SUBCASE("The environment variable forces another driver, case-insensitively and by part of its name")
		{
			const VulkanDeviceChoice choice = ChooseVulkanDevice(mac, "kosmic");
			REQUIRE(choice.Index);
			CHECK(mac[*choice.Index].DriverName == "KosmicKrisp");
			CHECK(choice.Forced);
			CHECK(ChooseVulkanDevice(mac, "MOLTENVK").Forced);
		}

		SUBCASE("An unknown or unsuitable requested driver falls back to the default choice")
		{
			VulkanDeviceChoice choice = ChooseVulkanDevice(mac, "radv");
			REQUIRE(choice.Index);
			CHECK(mac[*choice.Index].DriverName == "MoltenVK");
			CHECK(choice.RequestIgnored);
			CHECK_FALSE(choice.Forced);

			std::vector<VulkanDeviceCandidate> broken = mac;
			broken[0].Suitable = false;
			choice = ChooseVulkanDevice(broken, "kosmickrisp");
			REQUIRE(choice.Index);
			CHECK(*choice.Index == 1);
			CHECK(choice.RequestIgnored);
		}

		SUBCASE("A discrete GPU beats the preferred driver on an integrated one; other ties keep the first device")
		{
			const std::vector<VulkanDeviceCandidate> pc = {
				{ "Intel UHD", "MoltenVK", VulkanDeviceKind::Integrated, true },
				{ "GeForce", "NVIDIA", VulkanDeviceKind::Discrete, true },
				{ "Radeon", "AMD proprietary driver", VulkanDeviceKind::Discrete, true },
			};
			CHECK(*ChooseVulkanDevice(pc, "").Index == 1);
		}

		SUBCASE("No suitable device, no choice")
		{
			std::vector<VulkanDeviceCandidate> none = mac;
			for (VulkanDeviceCandidate& candidate : none)
				candidate.Suitable = false;
			CHECK_FALSE(ChooseVulkanDevice(none, "").Index);
			CHECK_FALSE(ChooseVulkanDevice({}, "moltenvk").Index);
		}
	}

	TEST_CASE("A Vulkan device reports the driver it runs on")
	{
		if (!RenderDevice::IsGraphicsApiAvailable(GraphicsApi::Vulkan))
			return;
		RenderDeviceSpecification spec;
		spec.Api = GraphicsApi::Vulkan;
		Scope<RenderDevice> device = RenderDevice::Create(spec);
		if (!device)
			return; // a Windows machine without a Vulkan driver (the D3D12 tests cover it)
		CHECK_FALSE(device->GetDriverName().empty());
#ifdef __APPLE__
		// The driver CI runs on, unless a developer asked for another one.
		if (!std::getenv(VulkanDriverEnvironmentVariable))
			CHECK(device->GetDriverName() == "MoltenVK");
#endif
	}
}
