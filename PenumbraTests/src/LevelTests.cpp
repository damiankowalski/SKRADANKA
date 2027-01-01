#include "TestHelpers.h"

#include "Penumbra/Animation/Animation.h"
#include "Penumbra/Animation/AnimationSystem.h"
#include "Penumbra/Asset/AssetManager.h"
#include "Penumbra/Asset/Importers.h"
#include "Penumbra/Core/Input.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Navigation/NavigationSystem.h"
#include "Penumbra/Physics/PhysicsWorld.h"
#include "Penumbra/Project/Project.h"
#include "Penumbra/Scene/FogUtils.h"
#include "Penumbra/Scene/SceneSerializer.h"
#include "Penumbra/Scripting/ScriptEngine.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <algorithm>
#include <array>
#include <set>
#include <tuple>
#include <unordered_set>

using namespace Penumbra;

// The demo's test levels with the real scripts: the physics sandbox (Scenes/PhysicsLab.pscene: a
// table and a copper jug at the top of a ramp) and the cloister (Scenes/Cloister.pscene: a garden
// ringed by corridors, two guards, from the east wing to the west wing).

namespace {

	struct Level
	{
		Scene SceneInstance;

		explicit Level(const std::string& scenePath)
		{
			std::string error;
			REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
			SceneInstance.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(SceneInstance, Project::GetAssetDirectory() / scenePath, error), error);
			// The thief unseen: these tests are about the levels, not about being spotted.
			Entity("Player").GetComponent<PerceptionTargetComponent>().SilhouettePoints.clear();
			Input::Reset();
			SceneInstance.OnRuntimeStart();
		}

		~Level()
		{
			Input::Reset();
			SceneInstance.OnRuntimeStop();
			Project::Unload();
		}

		Penumbra::Entity Entity(const std::string& name)
		{
			Penumbra::Entity entity = SceneInstance.FindEntityByName(name);
			REQUIRE_MESSAGE(entity, name);
			return entity;
		}

		std::string Lua(const std::string& code)
		{
			std::string output;
			REQUIRE_MESSAGE(SceneInstance.GetScriptEngine()->Execute(code, output), output);
			return output;
		}

		glm::vec3 Position(const std::string& name) { return SceneInstance.GetWorldPosition(Entity(name)); }
		void Run(float seconds) { Test::Simulate(SceneInstance, seconds); }
	};

	// The vertices of a skinned file's part (its node's name).
	std::vector<uint32_t> VerticesOf(const MeshData& mesh, const std::string& node)
	{
		std::set<uint32_t> vertices;
		for (const Submesh& submesh : mesh.Submeshes)
			if (submesh.Node == node)
				vertices.insert(mesh.Indices.begin() + submesh.IndexOffset, mesh.Indices.begin() + submesh.IndexOffset + submesh.IndexCount);
		return std::vector<uint32_t>(vertices.begin(), vertices.end());
	}

	// How far a body pokes through a garment over it, in every clip at its start, a third and two thirds through: each
	// of the body's vertices against the garment's inner sheet (its vertices whose normal faces the vertical axis at
	// x = 0, z = axis; its edges left out) nearest it, posed alike.
	struct Clipping
	{
		float Deepest = 1.0f; // the farthest a body vertex lies outside the inner sheet's inner side (negative: through it)
		std::string Where;    // the clip it happens in
		size_t Samples = 0;   // body vertices measured, all poses together
		size_t Poking = 0;    // of them, those more than 2 mm through
	};

	Clipping GarmentClipping(const MeshData& mesh, const std::string& garment, const std::vector<uint32_t>& body, float axis)
	{
		// The inner sheet: vertices facing the axis. The edges (the hem, the sides, the collar) face neither way; a body
		// vertex nearest the sheet within 4 cm of them is leaving past the edge (a knee from under the hem), not through.
		std::vector<uint32_t> inner, edges;
		for (uint32_t v : VerticesOf(mesh, garment))
		{
			const Vertex& vertex = mesh.Vertices[v];
			const glm::vec2 radial = glm::normalize(glm::vec2(vertex.Position.x, vertex.Position.z - axis));
			const glm::vec3 normal = glm::normalize(vertex.Normal);
			const float facing = glm::dot(glm::vec2(normal.x, normal.z), radial);
			if (facing < -0.5f)
				inner.push_back(v);
			else if (facing < 0.5f)
				edges.push_back(v);
		}
		std::vector<bool> nearEdge(inner.size(), false);
		for (size_t i = 0; i < inner.size(); i++)
			for (uint32_t e : edges)
				if (glm::distance(mesh.Vertices[inner[i]].Position, mesh.Vertices[e].Position) < 0.04f)
				{
					nearEdge[i] = true;
					break;
				}
		Clipping clipping;
		if (inner.empty())
			return clipping;
		for (const AnimationClip& clip : mesh.Animations)
			for (float at : { 0.0f, 0.33f, 0.66f })
			{
				AnimatorComponent animator;
				animator.Clip = clip.Name;
				animator.RuntimeClip = clip.Name;
				animator.RuntimeTime = clip.Duration * at;
				std::vector<glm::mat4> skin;
				AnimationSystem::EvaluateSkinMatrices(mesh, &animator, skin);
				std::vector<Vertex> sheet;
				for (uint32_t v : inner)
					sheet.push_back(Animation::SkinVertexCPU(mesh.Vertices[v], mesh.SkinVertices[v], skin));
				for (uint32_t v : body)
				{
					const glm::vec3 point = Animation::SkinVertexCPU(mesh.Vertices[v], mesh.SkinVertices[v], skin).Position;
					size_t nearest = 0;
					float best = 1e9f;
					for (size_t i = 0; i < sheet.size(); i++)
					{
						const float d = glm::dot(point - sheet[i].Position, point - sheet[i].Position);
						if (d < best)
						{
							best = d;
							nearest = i;
						}
					}
					if (nearEdge[nearest])
						continue;
					const float inside = glm::dot(point - sheet[nearest].Position, glm::normalize(sheet[nearest].Normal));
					clipping.Samples++;
					clipping.Poking += inside < -0.002f;
					if (inside < clipping.Deepest)
					{
						clipping.Deepest = inside;
						clipping.Where = clip.Name;
					}
				}
			}
		return clipping;
	}

	// How far vertices lying on the body (a ponytail down the back) sink into it, in every clip at its start, a third
	// and two thirds through: each against the body's vertex nearest it (within 5 cm; farther they hang free), along
	// that vertex's normal, posed alike.
	Clipping SinkingInto(const MeshData& mesh, const std::vector<uint32_t>& vertices, const std::vector<uint32_t>& body)
	{
		Clipping clipping;
		for (const AnimationClip& clip : mesh.Animations)
			for (float at : { 0.0f, 0.33f, 0.66f })
			{
				AnimatorComponent animator;
				animator.Clip = clip.Name;
				animator.RuntimeClip = clip.Name;
				animator.RuntimeTime = clip.Duration * at;
				std::vector<glm::mat4> skin;
				AnimationSystem::EvaluateSkinMatrices(mesh, &animator, skin);
				std::vector<Vertex> under;
				for (uint32_t v : body)
					under.push_back(Animation::SkinVertexCPU(mesh.Vertices[v], mesh.SkinVertices[v], skin));
				for (uint32_t v : vertices)
				{
					const glm::vec3 point = Animation::SkinVertexCPU(mesh.Vertices[v], mesh.SkinVertices[v], skin).Position;
					size_t nearest = 0;
					float best = 1e9f;
					for (size_t i = 0; i < under.size(); i++)
					{
						const float d = glm::dot(point - under[i].Position, point - under[i].Position);
						if (d < best)
						{
							best = d;
							nearest = i;
						}
					}
					if (best > 0.05f * 0.05f)
						continue;
					const float outside = glm::dot(point - under[nearest].Position, glm::normalize(under[nearest].Normal));
					clipping.Samples++;
					clipping.Poking += outside < -0.002f;
					if (outside < clipping.Deepest)
					{
						clipping.Deepest = outside;
						clipping.Where = clip.Name;
					}
				}
			}
		return clipping;
	}

}

TEST_SUITE("World")
{
	TEST_CASE("Cloister: a knocked-out guard goes limp, falls, settles; carried he is stiff, put down limp again")
	{
		Level cloister("Scenes/Cloister.pscene");
		cloister.Run(1.0f); // walking his round
		Entity guard = cloister.Entity("GuardNorth");
		REQUIRE(guard.HasComponent<RagdollComponent>());
		CHECK(cloister.Lua("return ai.knock_out(scene.find('GuardNorth'))") == "true");
		CHECK(guard.GetComponent<RagdollComponent>().RuntimeActive);

		// The head, from the pose the ragdoll writes into the model's skeleton.
		auto headHeight = [&]() {
			Entity model = guard.GetChildren().front();
			for (Entity child : guard.GetChildren())
				if (child.GetName() == "Model")
					model = child;
			const AnimatorComponent& animator = model.GetComponent<AnimatorComponent>();
			REQUIRE(animator.RuntimePoseOverride);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(model.GetComponent<MeshComponent>().Mesh);
			std::vector<glm::mat4> globals;
			Animation::ComputeGlobalTransforms(mesh->Skeleton, *animator.RuntimePoseOverride, globals);
			const int32_t head = mesh->Skeleton.FindNode("Head");
			return (cloister.SceneInstance.GetWorldTransform(model) * globals[static_cast<size_t>(head)])[3].y;
		};
		cloister.Run(0.1f);
		const float standing = headHeight();
		CHECK(standing > 1.2f); // the head bone of a 1.8 m guard, still up
		bool settled = false;
		for (int step = 0; step < 15 * 10 && !settled; ++step)
		{
			cloister.Run(0.1f);
			settled = !guard.GetComponent<RagdollComponent>().RuntimeAwake;
		}
		CHECK(settled); // came to rest: physics put the bodies to sleep
		CHECK(headHeight() < 0.6f); // lying on the floor
		CHECK(std::abs(cloister.Position("GuardNorth").y) < 0.2f); // the origin followed the hips down to the floor

		// Lifted onto the thief's shoulders: the animation's carrying pose; put down: limp again.
		cloister.Lua("local p = scene.find('Player'); local g = scene.find('GuardNorth'); p:set_position(g:get_position() + vec3(0, 0.1, 0.8)); "
					 "p:script():pick_up(g)");
		CHECK_FALSE(guard.GetComponent<RagdollComponent>().RuntimeActive);
		cloister.Run(0.2f);
		cloister.Lua("scene.find('Player'):script():drop_body()");
		CHECK(guard.GetComponent<RagdollComponent>().RuntimeActive);
		cloister.Run(2.0f);
		CHECK(headHeight() < 0.7f);
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Physics lab: an arrow knocks the copper jug off the table, and the guards hear it land")
	{
		Level lab("Scenes/PhysicsLab.pscene");
		lab.Run(0.5f);
		const glm::vec3 jug = lab.Position("CopperJug");
		REQUIRE(jug.y > 2.9f); // standing on the table at the top of the ramp

		// A water arrow from the foot of the ramp, level with the jug.
		lab.Lua("local a = scene.instantiate('Prefabs/WaterArrow.pprefab', vec3(0.3, 3.1, -1)); a:look_at(vec3(0.3, 3.1, -6))");
		lab.Run(1.0f / 60.0f);
		lab.Lua("for _, e in ipairs(scene.entities_with('StimSource')) do if e:get_name() == 'WaterArrow' then physics.set_velocity(e, vec3(0, 0, -32)) end end");
		lab.Run(2.0f);
		CHECK(lab.Position("CopperJug").y < 2.5f); // fell off the table onto the platform
		// The lookout on the ramp hears the clang; the guard below hears it too, or the lookout's shout.
		const PerceptionComponent& lookout = lab.Entity("Lookout").GetComponent<PerceptionComponent>();
		CHECK(lookout.RuntimeStimulusCause.find("Metal") != std::string::npos);
		const PerceptionComponent& guard = lab.Entity("Guard").GetComponent<PerceptionComponent>();
		CHECK(guard.RuntimeState != AwarenessState::Unaware);
		CHECK((guard.RuntimeStimulusCause.find("Metal") != std::string::npos || guard.RuntimeStimulusCause == "Shout"));
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Physics lab: the lookout on the ramp, knocked out, slumps on the slope; bolts shove him down")
	{
		Level lab("Scenes/PhysicsLab.pscene");
		lab.Run(0.5f);
		const glm::vec3 standing = lab.Position("Lookout");
		REQUIRE(standing.y > 1.4f); // on the ramp, well above the floor
		REQUIRE(lab.Lua("return ai.knock_out(scene.find('Lookout'))") == "true");
		lab.Run(4.0f);
		const glm::vec3 slumped = lab.Position("Lookout");
		CHECK(slumped.y < standing.y);      // down on the slope
		CHECK(slumped.y > standing.y - 0.6f); // 18 degrees: he does not roll off by himself
		for (int bolt = 0; bolt < 3; ++bolt) // shot from up the ramp, into the body
		{
			lab.Lua("local g = scene.find('Lookout'):get_position(); local a = scene.instantiate('Prefabs/WaterArrow.pprefab', g + vec3(0, 1.2, -1.5)); "
					"a:look_at(g + vec3(0, 0.2, 0)); _G.lab_bolt = a");
			lab.Run(1.0f / 60.0f);
			lab.Lua("physics.set_velocity(_G.lab_bolt, (scene.find('Lookout'):get_position() + vec3(0, 0.2, 0) - _G.lab_bolt:get_position()):normalized() * 32)");
			lab.Run(1.0f);
		}
		const glm::vec3 shoved = lab.Position("Lookout");
		CHECK(shoved.z > slumped.z + 0.2f); // further down the ramp (it descends southwards)
		CHECK(shoved.y < slumped.y - 0.05f);
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Physics lab: the thief pushes the table down the ramp")
	{
		Level lab("Scenes/PhysicsLab.pscene");
		// Behind the table on the platform, facing south down the ramp.
		lab.Lua("local p = scene.find('Player'); p:set_position(vec3(0, 2.1, -7.2)); p:script().yaw = 180");
		lab.Run(0.3f);
		const glm::vec3 before = lab.Position("Table");
		Input::SetKeyState(Key::W, true);
		lab.Run(5.0f);
		Input::SetKeyState(Key::W, false);
		lab.Run(2.0f);
		const glm::vec3 after = lab.Position("Table");
		CHECK(after.z > before.z + 1.0f); // pushed south, over the edge
		CHECK(after.y < before.y - 0.5f); // and down the ramp
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: hugging a wall, the camera never sees through it at any angle")
	{
		Level cloister("Scenes/Cloister.pscene");
		// In the east wing (3 m wide), pressed against its north wall, then its south wall.
		for (const char* spot : { "vec3(18, 0.05, -1.15)", "vec3(18, 0.05, 1.15)" })
		{
			cloister.Lua(std::string("scene.find('Player'):set_position(") + spot + ")");
			cloister.Run(0.3f);
			const std::string result = cloister.Lua(R"(
				local p = scene.find('Player'); local s = p:script(); local camera = scene.find('Camera')
				local bad = {}
				for yaw = 0, 350, 10 do
					for _, pitch in ipairs({ -65, -10, 40 }) do
						s.yaw, s.pitch = yaw, pitch
						s:update_camera(10) -- a long step: the boom has eased back out
						local head = p:get_position() + vec3(0, s.visual_height + 0.15, 0)
						local pivot, eye = s.aim_origin, camera:get_position()
						local blocked = physics.raycast(head, pivot - head, (pivot - head):length(), p)
							or physics.raycast(pivot, eye - pivot, (eye - pivot):length(), p)
						local inside = false
						for _, e in ipairs(physics.overlap_sphere(eye, 0.1)) do -- solid bodies only (a torch's flame is a sensor)
							if e ~= p and not (e:has('RigidBody') and e:get('RigidBody').IsTrigger) then inside = true end
						end
						if blocked or inside then table.insert(bad, yaw .. '/' .. pitch) end
					end
				end
				return table.concat(bad, ' '))");
			CHECK_MESSAGE(result == "\"\"", spot, " ", result);
		}
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: Q and E lean the thief out past a corner; a wall stops his head; a movement key ends it")
	{
		Level cloister("Scenes/Cloister.pscene");
		// In the middle of the east wing (walls 1.5 m to either side), looking west down it: his right is north (-Z).
		cloister.Lua("local p = scene.find('Player'); p:set_position(vec3(18, 0.05, 0)); local s = p:script(); s.yaw, s.pitch = 90, -10");
		cloister.Run(0.3f);
		Entity player = cloister.Entity("Player");
		auto lean = [&]() { return player.GetComponent<FogOfWarComponent>().Lean; };
		CHECK(lean() == 0.0f);

		Input::SetKeyState(Key::E, true);
		cloister.Run(0.6f);
		CHECK(lean() == doctest::Approx(0.45f).epsilon(0.02));
		const glm::vec3 eye = player.GetComponent<FogOfWarComponent>().RuntimeEye;
		CHECK(eye.z == doctest::Approx(cloister.Position("Player").z - 0.45f).epsilon(0.02)); // the eye he sees with
		CHECK(cloister.Lua("return scene.find('Player'):script().leaning") == "true");
		// Guards see his head and shoulders out to the right, his feet where they stand.
		const std::vector<glm::vec3>& points = player.GetComponent<PerceptionTargetComponent>().SilhouettePoints;
		REQUIRE(points.size() == 7);
		CHECK(points.front().x == doctest::Approx(0.45f).epsilon(0.02));
		CHECK(std::abs(points.back().x) < 0.15f);
		// The model tilts the same way: its up leans towards his right.
		CHECK(cloister.Lua("local p = scene.find('Player'); for _, c in ipairs(p:children()) do if c:get_name() == 'Model' then "
						   "return c:up():dot(vec3(0, 0, -1)) > 0.15 end end") == "true");

		// A movement key ends the lean, and he walks.
		const glm::vec3 before = cloister.Position("Player");
		Input::SetKeyState(Key::W, true);
		cloister.Run(0.6f);
		Input::SetKeyState(Key::W, false);
		CHECK(std::abs(lean()) < 0.01f);
		CHECK(glm::distance(cloister.Position("Player"), before) > 0.5f);

		// Q leans the other way.
		Input::SetKeyState(Key::E, false);
		Input::SetKeyState(Key::Q, true);
		cloister.Run(0.6f);
		CHECK(lean() == doctest::Approx(-0.45f).epsilon(0.02));
		Input::SetKeyState(Key::Q, false);

		// Close to the north wall his head stops short of it, and the eye stays on this side.
		cloister.Lua("local p = scene.find('Player'); p:set_position(vec3(18, 0.05, -1.1)); p:script().yaw = 90");
		cloister.Run(0.6f);
		Input::SetKeyState(Key::E, true);
		cloister.Run(0.6f);
		CHECK(lean() > 0.0f);
		CHECK(lean() < 0.3f);
		CHECK(cloister.Lua("local p = scene.find('Player'); local eye = p:get('FogOfWar').Eye; local body = p:get_position() + vec3(0, 1.0, 0); "
						   "return physics.raycast(body, eye - body, (eye - body):length(), p) == nil") == "true");
		Input::SetKeyState(Key::E, false);
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("PhysicsLab: the haze its torches light gives a still thief away slowly, not at once")
	{
		// 10 m in front of the guard, standing still: hidden before the fog glow; with it, the haze behind him
		// outlines him after a few seconds (FogScattering 0.25, Tools/BuildDemoProject.py; at the default 0.5
		// within one or two).
		Level lab("Scenes/PhysicsLab.pscene");
		Entity player = lab.Entity("Player");
		lab.SceneInstance.OnRuntimeStop(); // restart without the player's controller and the scripts
		player.RemoveComponent<CharacterControllerComponent>();
		for (auto handle : std::vector<entt::entity>(lab.SceneInstance.GetRegistry().view<ScriptComponent>().begin(),
				 lab.SceneInstance.GetRegistry().view<ScriptComponent>().end()))
			lab.SceneInstance.GetRegistry().remove<ScriptComponent>(handle);
		player.GetComponent<PerceptionTargetComponent>().SilhouettePoints = PerceptionTargetComponent().SilhouettePoints;
		player.GetComponent<PerceptionTargetComponent>().ReflectanceFromModel = false; // calibrated on a mid-grey 0.25 figure
		player.Transform().Translation = { 9.0f, 0.05f, 2.0f };
		lab.SceneInstance.OnRuntimeStart();
		CHECK(lab.SceneInstance.GetPerceptionSystem()->IsFogGlowEnabled());
		PerceptionComponent& guard = lab.Entity("Guard").GetComponent<PerceptionComponent>();
		lab.Run(2.0f);
		const VisibilityResult seen = lab.SceneInstance.GetPerceptionSystem()->ComputeVisibility(lab.Entity("Guard"), player);
		CHECK(seen.VisiblePoints == seen.TotalPoints); // in plain view
		CHECK(seen.FogGlowBehind > 0.0f);              // the haze behind him glows
		CHECK(guard.RuntimeSuspicion < 0.3f);          // not at once
		lab.Run(8.0f);
		CHECK(guard.RuntimeSuspicion >= 0.3f);         // but in the end
	}

	TEST_CASE("PerceptionLab's fog spots: lit mist behind the thief gives him away, lit mist in front hides him")
	{
		// The playtest places of the fog glow (Tools/BuildDemoProject.py, FOG_SPOT_EAST / FOG_SPOT_WEST). The thief
		// stands still there; seconds until the guard's suspicion reaches 0.3 (-1: not within 10 s).
		auto timeAt = [](const glm::vec3& spot, bool glow, bool lampBetween) {
			Level lab("Scenes/PerceptionLab.pscene");
			Entity player = lab.Entity("Player");
			lab.SceneInstance.OnRuntimeStop(); // restart without the player's controller and scripts
			player.RemoveComponent<CharacterControllerComponent>();
			player.RemoveComponent<ScriptComponent>();
			lab.Entity("Guard").RemoveComponent<ScriptComponent>();
			player.GetComponent<PerceptionTargetComponent>().SilhouettePoints = PerceptionTargetComponent().SilhouettePoints;
			player.GetComponent<PerceptionTargetComponent>().ReflectanceFromModel = false; // calibrated on a mid-grey 0.25 figure
			lab.Entity("FogLampBetween").GetComponent<PointLightComponent>().Enabled = lampBetween;
			player.Transform().Translation = spot;
			lab.SceneInstance.OnRuntimeStart();
			lab.SceneInstance.GetPerceptionSystem()->SetFogGlow(glow);
			PerceptionComponent& guard = lab.Entity("Guard").GetComponent<PerceptionComponent>();
			const float dt = 1.0f / 60.0f;
			for (float t = 0.0f; t < 10.0f; t += dt)
			{
				lab.SceneInstance.OnUpdateRuntime(Timestep(dt));
				if (guard.RuntimeSuspicion >= 0.3f)
					return t + dt;
			}
			return -1.0f;
		};
		const glm::vec3 east(6.0f, 0.05f, -1.0f), west(-7.0f, 0.05f, 0.4f);

		const float eastBefore = timeAt(east, false, true), eastAfter = timeAt(east, true, true);
		const float westNoLamp = timeAt(west, true, false), westLamp = timeAt(west, true, true), westBefore = timeAt(west, false, true);
		MESSAGE("east: fog only dims " << eastBefore << " s, fog glows " << eastAfter << " s; west: no lamp " << westNoLamp
				<< " s, lamp in the mist " << westLamp << " s (fog only dims: " << westBefore << " s)");
		REQUIRE(eastAfter > 0.0f);
		CHECK((eastBefore < 0.0f || eastAfter < eastBefore * 0.5f));
		REQUIRE(westNoLamp > 0.0f);
		CHECK((westLamp < 0.0f || westLamp > westNoLamp * 2.0f));
		CHECK((westLamp < 0.0f || (westBefore > 0.0f && westLamp > westBefore * 2.0f)));
	}

	// Detection times before and after a change to perception: for every guard of the given levels the thief stands
	// still 6, 10 and 14 m in front of him (and on PerceptionLab's two fog spots); seconds until the guard's suspicion
	// reaches 0.3. mode(scene, after) switches the change off (after = false) or on, once the scene runs. Scripts are
	// removed so nobody moves; MoodLab gets a guard where the wide shot stands, in variant C.
	void DetectionReport(const std::vector<std::string>& scenes, const std::function<void(Scene&, bool)>& mode)
	{
		struct Spot
		{
			std::string Guard;
			glm::vec3 Position;
		};
		auto load = [](const std::string& scenePath, Scene& scene) {
			std::string error;
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(scene, Project::GetAssetDirectory() / scenePath, error), error);
			std::vector<entt::entity> scripted;
			for (auto handle : scene.GetRegistry().view<ScriptComponent>())
				scripted.push_back(handle);
			for (auto handle : scripted)
				scene.GetRegistry().remove<ScriptComponent>(handle);
		};
		struct Outcome
		{
			float Time = -1.0f;
			VisibilityResult Seen;
		};
		auto timeFor = [&](const std::string& scenePath, const Spot& spot, bool after) {
			Scene scene;
			scene.SetAudioDeviceEnabled(false);
			load(scenePath, scene);
			if (scenePath == "Scenes/MoodLab.pscene")
			{
				Entity guard = scene.CreateEntity("Guard");
				guard.Transform().Translation = { 0.0f, 0.05f, 7.3f };
				guard.AddComponent<PerceptionComponent>();
			}
			Entity player = scene.FindEntityByName("Thief") ? scene.FindEntityByName("Thief") : scene.FindEntityByName("Player");
			REQUIRE(player);
			if (!player.HasComponent<PerceptionTargetComponent>())
				player.AddComponent<PerceptionTargetComponent>();
			// Placed by hand and standing still: no physics character that would put him back.
			if (player.HasComponent<CharacterControllerComponent>())
				player.RemoveComponent<CharacterControllerComponent>();
			scene.OnRuntimeStart();
			// On the floor under the spot (a guard on a ledge would put him in the air).
			glm::vec3 position = spot.Position;
			auto notPlayer = [&](UUID id) { return id != player.GetUUID(); };
			if (std::optional<RaycastHit> floor = scene.GetPhysicsWorld()->Raycast(position + glm::vec3(0.0f, 0.5f, 0.0f), { 0.0f, -1.0f, 0.0f }, 10.0f, notPlayer))
				position = floor->Point + glm::vec3(0.0f, 0.05f, 0.0f);
			player.Transform().Translation = position;
			if (scenePath == "Scenes/MoodLab.pscene")
			{
				std::string output;
				REQUIRE(scene.GetScriptEngine()->Execute("return require('Scripts/MoodLab/Variants').apply('Mixed')", output));
			}
			mode(scene, after);
			Entity guard = scene.FindEntityByName(spot.Guard);
			REQUIRE(guard);
			Outcome outcome;
			const float dt = 1.0f / 60.0f;
			for (float t = 0.0f; t < 10.0f; t += dt)
			{
				player.Transform().Translation = position; // nothing pushes him away
				scene.OnUpdateRuntime(Timestep(dt));
				if (guard.GetComponent<PerceptionComponent>().RuntimeSuspicion >= 0.3f)
				{
					outcome.Time = t + dt;
					break;
				}
			}
			outcome.Seen = scene.GetPerceptionSystem()->ComputeVisibility(guard, player);
			scene.OnRuntimeStop();
			return outcome;
		};
		auto spotsFor = [&](const std::string& scenePath) {
			std::vector<Spot> spots;
			if (scenePath == "Scenes/PerceptionLab.pscene")
				return std::vector<Spot>{ { "Guard", { 6.0f, 0.05f, -1.0f } }, { "Guard", { -7.0f, 0.05f, 0.4f } } };
			if (scenePath == "Scenes/MoodLab.pscene")
			{
				for (const float d : { 6.0f, 10.0f, 14.0f })
					spots.push_back({ "Guard", { 0.0f, 0.05f, 7.3f - d } });
				return spots;
			}
			Scene scene;
			load(scenePath, scene);
			for (auto [handle, perception] : scene.GetRegistry().view<PerceptionComponent>().each())
			{
				Entity guard(handle, &scene);
				glm::vec3 forward = Math::Forward(guard.Transform().Rotation);
				forward.y = 0.0f;
				forward = glm::normalize(forward);
				for (const float d : { 6.0f, 10.0f, 14.0f })
					spots.push_back({ guard.GetName(), guard.Transform().Translation + forward * d });
				// And beside the lamps he looks at (4-20 m away, within 50 degrees of his gaze): 1.2 m to the side of
				// each, lit from the side as seen from the guard. At most three.
				int nearLamps = 0;
				for (auto [lampHandle, lamp] : scene.GetRegistry().view<PointLightComponent>().each())
				{
					if (!lamp.Enabled || nearLamps >= 3)
						continue;
					const glm::vec3 lampPosition = scene.GetWorldPosition(Entity(lampHandle, &scene));
					glm::vec3 toLamp = lampPosition - guard.Transform().Translation;
					toLamp.y = 0.0f;
					const float distance = glm::length(toLamp);
					if (distance < 4.0f || distance > 20.0f || glm::dot(toLamp / distance, forward) < std::cos(glm::radians(50.0f)))
						continue;
					const glm::vec3 side = glm::normalize(glm::cross(toLamp, glm::vec3(0.0f, 1.0f, 0.0f)));
					spots.push_back({ guard.GetName(), glm::vec3(lampPosition.x, guard.Transform().Translation.y, lampPosition.z) + side * 1.2f });
					nearLamps++;
				}
			}
			return spots;
		};

		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		Input::Reset();
		for (const std::string& scenePath : scenes)
		{
			for (const Spot& spot : spotsFor(scenePath))
			{
				const Outcome before = timeFor(scenePath, spot, false);
				const Outcome afterOutcome = timeFor(scenePath, spot, true);
				auto text = [](float t) { return t < 0.0f ? std::string("-") : std::format("{:.1f}", t); };
				const VisibilityResult& seen = afterOutcome.Seen;
				MESSAGE(std::format("{} | {} | ({:.1f}, {:.1f}) | {} | {} | B {:.2f} -> {:.2f}, points {}/{}, L thief {:.4f}, bg {:.4f}, "
									"T {:.2f}, glow front {:.4f}, behind {:.4f}, self {:.3f}",
					scenePath, spot.Guard, spot.Position.x, spot.Position.z, text(before.Time), text(afterOutcome.Time), before.Seen.Stimulus,
					seen.Stimulus, seen.VisiblePoints, seen.TotalPoints, seen.TargetLuminance, seen.BackgroundLuminance, seen.FogTransmittance,
					seen.FogGlowFront, seen.FogGlowBehind, seen.SelfContrast));
			}
		}
		Project::Unload();
	}

	TEST_CASE("Fog glow report: detection times in the foggy levels, before and after" * doctest::skip())
	{
		// PenumbraTests -tc="Fog glow report*" --no-skip (release): the fog only dimming contrast, then seen lit.
		DetectionReport({ "Scenes/Cloister.pscene", "Scenes/Stealth.pscene", "Scenes/PhysicsLab.pscene", "Scenes/MoodLab.pscene",
							"Scenes/PerceptionLab.pscene" },
			[](Scene& scene, bool after) { scene.GetPerceptionSystem()->SetFogGlow(after); });
	}

	TEST_CASE("Self-shading report: detection times in every level with guards, before and after" * doctest::skip())
	{
		// PenumbraTests -tc="Self-shading report*" --no-skip (release): SelfShading 0, then each guard's own value.
		DetectionReport({ "Scenes/AILab.pscene", "Scenes/Cloister.pscene", "Scenes/Stealth.pscene", "Scenes/PhysicsLab.pscene",
							"Scenes/MoodLab.pscene", "Scenes/PerceptionLab.pscene" },
			[](Scene& scene, bool after) {
				if (!after)
					for (auto [handle, perception] : scene.GetRegistry().view<PerceptionComponent>().each())
						perception.SelfShading = 0.0f;
			});
	}

	TEST_CASE("Stealth: the level's fog stays out of the hall and the cellar, creeping in at their doorways")
	{
		Level stealth("Scenes/Stealth.pscene");
		const FogMedium medium = FogMedium::FromScene(stealth.SceneInstance);
		CHECK(medium.Clears.size() == 2);
		CHECK(medium.DensityAt({ 10.0f, 1.5f, -12.0f }) == doctest::Approx(0.0f));    // the hall
		CHECK(medium.DensityAt({ -10.25f, 1.5f, -17.0f }) == doctest::Approx(0.0f));  // the cellar
		CHECK(medium.DensityAt({ 10.0f, 1.5f, -4.0f }) == doctest::Approx(medium.Density)); // the yard in front of the hall
		CHECK(medium.Density > 0.0f);
		// In the hall's doorway (the front wall's outer face is at z = -7.7): half a metre in, half the fog.
		CHECK(medium.DensityAt({ 10.0f, 1.0f, -8.2f }) == doctest::Approx(medium.Density * 0.5f));
	}

	TEST_CASE("MoodLab: the sample walls show every material of the first mission and the grimier batch; each generated texture loads and has its provenance")
	{
		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		Scene scene;
		REQUIRE_MESSAGE(SceneSerializer::Deserialize(scene, Project::GetAssetDirectory() / "Scenes/MoodLab.pscene", error), error);

		// Tools/BuildDemoProject.py SAMPLE_MATERIALS and SAMPLE_MATERIALS_2: (bay, texture stem).
		const std::vector<std::pair<std::string, std::string>> samples = {
			{ "Planks_Oak", "Textures/Planks/planks_1000" },
			{ "Planks_Tarred", "Textures/Planks/planks_1002" },
			{ "Plaster_Lime", "Textures/Plaster/plaster_1000" },
			{ "Plaster_HalfTimber", "Textures/Plaster/plaster_1001" },
			{ "Metal_Rust", "Textures/Metal/metal_1000" },
			{ "Roof_Thatch", "Textures/Roof/roof_tiles_3001" },
			{ "StoneFloor_Flags", "Textures/StoneFloor/stone_floor_1000" },
			{ "StoneFloor_Wet", "Textures/StoneFloor/stone_floor_2002" },
			{ "Ground_Earth", "Textures/Ground/ground_1000" },
			{ "Brick_Sooty", "Textures/Brick/brick_1001" },
			{ "DressedStone_Sandstone", "Textures/DressedStone/dressed_stone_1000" },
			{ "Rock_Wet", "Textures/Rock/rock_1002" },
			{ "Ossuary_Skulls", "Textures/Ossuary/ossuary_1001" },
			{ "WoodPanel_Oak", "Textures/WoodPanel/wood_panel_1000" },
			{ "WoodPanel_Walnut", "Textures/WoodPanel/wood_panel_1001" },
			{ "Wallpaper_Lilies", "Textures/Wallpaper/wallpaper_2002" },
			{ "PolishedWood_Ebony", "Textures/PolishedWood/polished_wood_1002" },
			{ "Grass_Grounds", "Textures/Grass/grass_1000" },
			{ "Grass_Trodden", "Textures/Grass/grass_1001" },
			{ "Rug_Medallion", "Textures/Rug/rug_2000" },
			{ "Rug_Floral", "Textures/Rug/rug_1001" },
			{ "Tiles_Terracotta", "Textures/CeramicTiles/ceramic_tiles_1000" },
			{ "Tiles_Painted", "Textures/CeramicTiles/ceramic_tiles_1002" },
			{ "GrimyPlaster_Mould", "Textures/GrimyPlaster/grimy_plaster_1001" },
			{ "GrimyPlaster_Soot", "Textures/GrimyPlaster/grimy_plaster_2000" },
			{ "GrimyPlaster_Peeling", "Textures/GrimyPlaster/grimy_plaster_2002" },
			{ "WattleDaub_Cracked", "Textures/WattleDaub/wattle_daub_1001" },
			{ "WattleDaub_Whitewashed", "Textures/WattleDaub/wattle_daub_1002" },
			{ "WeatheredPlanks_Grey", "Textures/WeatheredPlanks/weathered_planks_1000" },
			{ "WeatheredPlanks_Rotten", "Textures/WeatheredPlanks/weathered_planks_1001" },
			{ "WeatheredPlanks_Painted", "Textures/WeatheredPlanks/weathered_planks_1002" },
			{ "MossyStone_Joints", "Textures/MossyStone/mossy_stone_1002" },
			{ "Straw_Thatch", "Textures/Straw/straw_1002" },
			{ "Cloth_Sacking", "Textures/Cloth/cloth_2000" },
			{ "Mud_Ruts", "Textures/Mud/mud_1000" },
			{ "Mud_Trodden", "Textures/Mud/mud_1001" },
			{ "Mud_Cracked", "Textures/Mud/mud_2002" },
			{ "MuddyCobbles_Sunk", "Textures/MuddyCobbles/muddy_cobbles_1000" },
			{ "MuddyCobbles_Puddles", "Textures/MuddyCobbles/muddy_cobbles_1002" },
			{ "MuddyCobbles_Wet", "Textures/MuddyCobbles/muddy_cobbles_2001" },
			{ "Straw_Strewn", "Textures/Straw/straw_1000" },
			{ "Midden_Wet", "Textures/Midden/midden_1001" },
			{ "Midden_Ash", "Textures/Midden/midden_1002" },
			{ "Midden_Scraps", "Textures/Midden/midden_2000" },
			{ "Riverbank_Pebbles", "Textures/Riverbank/riverbank_1000" },
			{ "Riverbank_Stones", "Textures/Riverbank/riverbank_1002" },
			{ "WornTabletop_Board", "Textures/WornTabletop/worn_tabletop_1001" },
			{ "WornTabletop_Tavern", "Textures/WornTabletop/worn_tabletop_2000" },
			{ "WornTabletop_Wine", "Textures/WornTabletop/worn_tabletop_2002" },
		};
		for (const auto& [bay, stem] : samples)
		{
			CAPTURE(bay);
			Entity panel = scene.FindEntityByName("Sample_" + bay);
			Entity floor = scene.FindEntityByName("Sample_" + bay + "_Floor");
			REQUIRE(panel);
			REQUIRE(floor);
			const std::string panelAlbedo = panel.GetComponent<MaterialComponent>().AlbedoTexture;
			const std::string floorAlbedo = floor.GetComponent<MaterialComponent>().AlbedoTexture;
			CHECK(((panelAlbedo == stem + "_albedo.png") != (floorAlbedo == stem + "_albedo.png")));  // on the wall or the floor
		}

		// Every generated texture the scene uses (the cloister's and the samples') loads, and its provenance .json sits beside it.
		std::set<std::string> paths;
		for (auto handle : scene.GetRegistry().view<MaterialComponent>())
		{
			const auto& material = scene.GetRegistry().get<MaterialComponent>(handle);
			for (const std::string* path : { &material.AlbedoTexture, &material.NormalTexture, &material.MetallicRoughnessTexture })
				if (!path->empty())
					paths.insert(*path);
		}
		CHECK(paths.size() == 3 * (5 + samples.size()));  // stone x2, cobblestone, shingles, ceiling + the samples
		for (const std::string& path : paths)
		{
			CAPTURE(path);
			const std::filesystem::path file = Project::GetAssetDirectory() / path;
			const auto texture = TextureImporter::LoadFromFile(file, error);
			REQUIRE_MESSAGE(texture.has_value(), error);
			CHECK(texture->Width == 1024);
			const std::string name = file.filename().string();
			const std::filesystem::path provenance = file.parent_path() / (name.substr(0, name.rfind('_')) + ".json");
			CHECK(std::filesystem::exists(provenance));
		}
		Project::Unload();
	}

	TEST_CASE("PhysicsLab: a thief barely made out beside the patrol is reacted to sooner with the suspicion floor")
	{
		// The playtest place "Haze, beside the patrol" (Assets/Playtest/PhysicsLab/HazeSide.lua): the patrol passes him at
		// 4-9 m and makes him out just above the threshold. Seconds until the guard mutters (D 0.3), without the floor
		// and with the default.
		auto timeTo = [](float floor) {
			Level lab("Scenes/PhysicsLab.pscene");
			Entity player = lab.Entity("Player");
			lab.SceneInstance.OnRuntimeStop(); // restart with a still thief in sight; the guard keeps his patrol
			player.RemoveComponent<CharacterControllerComponent>();
			player.RemoveComponent<ScriptComponent>();
			player.GetComponent<PerceptionTargetComponent>().SilhouettePoints = PerceptionTargetComponent().SilhouettePoints;
			player.GetComponent<PerceptionTargetComponent>().ReflectanceFromModel = false; // calibrated on a mid-grey 0.25 figure
			player.Transform().Translation = { 13.0f, 0.05f, 0.0f };
			lab.Entity("Guard").GetComponent<PerceptionComponent>().SuspicionFloor = floor;
			lab.SceneInstance.OnRuntimeStart();
			PerceptionComponent& guard = lab.Entity("Guard").GetComponent<PerceptionComponent>();
			const float dt = 1.0f / 60.0f;
			for (float t = 0.0f; t < 15.0f; t += dt)
			{
				lab.SceneInstance.OnUpdateRuntime(Timestep(dt));
				if (guard.RuntimeSuspicion >= 0.3f)
					return t + dt;
			}
			return -1.0f;
		};
		const float without = timeTo(0.0f), with = timeTo(0.25f);
		MESSAGE("guard mutters after " << without << " s without the floor, " << with << " s with it");
		REQUIRE(without > 0.0f);
		CHECK(with > 0.0f);
		CHECK(with < without - 1.0f);
	}

	TEST_CASE("Suspicion tempo report: detection times in every level with guards, before and after" * doctest::skip())
	{
		// PenumbraTests -tc="Suspicion tempo report*" --no-skip (release): SuspicionFloor 0, then each guard's own value.
		DetectionReport({ "Scenes/AILab.pscene", "Scenes/Cloister.pscene", "Scenes/Stealth.pscene", "Scenes/PhysicsLab.pscene",
							"Scenes/MoodLab.pscene", "Scenes/PerceptionLab.pscene" },
			[](Scene& scene, bool after) {
				if (!after)
					for (auto [handle, perception] : scene.GetRegistry().view<PerceptionComponent>().each())
						perception.SuspicionFloor = 0.0f;
			});
	}

	TEST_CASE("Tavern: a hall lit by the hearth, candles and a few torches, the moon at its windows; the stout barmaid behind the bar, customers seated; the bar keeps the thief out")
	{
		Level tavern("Scenes/Tavern.pscene");
		tavern.Run(0.5f);
		Scene& scene = tavern.SceneInstance;
		// Every flame is lit and brings its light (on itself, on a child: a candle's at its flame's tip, the hearth's at the
		// firebox's mouth, or beside it: the two candles of a wall plate share one).
		int torches = 0, candles = 0, flames = 0;
		for (entt::entity handle : scene.GetRegistry().view<FlameComponent>())
		{
			Entity flame(handle, &scene);
			++flames;
			CAPTURE(flame.GetName());
			CHECK(flame.GetComponent<FlameComponent>().Enabled);
			const std::string parent = flame.GetParent() ? flame.GetParent().GetName() : flame.GetName();
			if (parent.starts_with("Tavern_Torch"))
				++torches;
			if (parent.find("Candle") != std::string::npos)
				++candles;
			bool lit = flame.HasComponent<PointLightComponent>();
			for (Entity child : flame.GetChildren())
				lit = lit || child.HasComponent<PointLightComponent>();
			if (!lit && flame.GetParent())
				for (Entity beside : flame.GetParent().GetChildren())
					lit = lit || beside.HasComponent<PointLightComponent>();
			CHECK(lit);
		}
		// The music: a playlist of every accepted track, starting on one of them.
		Entity music = tavern.Entity("Tavern_Music");
		REQUIRE(music.HasComponent<ScriptComponent>());
		CHECK(music.GetComponent<ScriptComponent>().Script == "Scripts/World/Playlist.lua");
		const std::string clips = std::get<std::string>(music.GetComponent<ScriptComponent>().Properties.at("clips"));
		CHECK(std::count(clips.begin(), clips.end(), ',') >= 3);
		const std::string& playing = music.GetComponent<AudioSourceComponent>().Clip;
		CHECK(playing.find("TavernMusic_") != std::string::npos);
		CHECK(clips.find(playing) != std::string::npos);
		CHECK(torches == 3);
		CHECK(candles >= 8);
		CHECK(flames == torches + candles + 1);
		// Against all the fire, the moon: a cold light through the south window, onto the boards under it.
		const Entity moon = tavern.Entity("Tavern_MoonSouth");
		REQUIRE(moon.HasComponent<SpotLightComponent>());
		CHECK(moon.GetComponent<SpotLightComponent>().Color.b > 2.0f * moon.GetComponent<SpotLightComponent>().Color.r);
		// One room bounds every lamp; its sky light is next to none (night, one small window).
		REQUIRE(tavern.Entity("Tavern_Room").HasComponent<RoomComponent>());
		CHECK(tavern.Entity("Tavern_Room").GetComponent<RoomComponent>().SkyLight < 0.1f);
		// The barmaid, stout, stands behind the bar (east of it), talking.
		const Entity barmaid = tavern.Entity("Barmaid");
		const glm::vec3 bar = tavern.Position("Tavern_Bar");
		CHECK(tavern.Position("Barmaid").x > bar.x + 0.5f);
		for (Entity child : barmaid.GetChildren())
			if (child.GetName() == "Model")
			{
				bool stout = false;
				for (const MeshShape& shape : child.GetComponent<MeshComponent>().Shapes)
					stout = stout || (shape.Name == "Body_Stout" && shape.Weight > 0.9f);
				CHECK(stout);
				CHECK(child.GetComponent<AnimatorComponent>().RuntimeClip == "Idle_Talking");
			}
		// The customers sit: six play Sitting_Idle, each at its own pace; their hips at a seat's height.
		int seated = 0;
		std::set<float> paces;
		for (entt::entity handle : scene.GetRegistry().view<AnimatorComponent>())
		{
			Entity model(handle, &scene);
			const AnimatorComponent& animator = model.GetComponent<AnimatorComponent>();
			if (animator.RuntimeClip != "Sitting_Idle")
				continue;
			++seated;
			paces.insert(animator.Speed);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(model.GetComponent<MeshComponent>().Mesh);
			REQUIRE(mesh);
			std::vector<glm::mat4> globals;
			Pose pose = Animation::RestPose(mesh->Skeleton);
			const AnimationClip* clip = mesh->FindAnimation("Sitting_Idle");
			REQUIRE(clip);
			Animation::SampleClip(*clip, 0.0f, pose);
			Animation::ComputeGlobalTransforms(mesh->Skeleton, pose, globals);
			const int32_t pelvis = mesh->Skeleton.FindNode("pelvis");
			REQUIRE(pelvis >= 0);
			const float hips = (scene.GetWorldTransform(model) * globals[static_cast<size_t>(pelvis)])[3].y;
			CAPTURE(model.GetParent().GetName());
			CHECK(hips > 0.45f);
			CHECK(hips < 0.85f);
		}
		CHECK(seated == 6);
		CHECK(paces.size() == 6);
		// The thief walks east at the bar's open ends and along it: the invisible wall on the counter's back edge stops
		// him every time, short of where the barmaid stands.
		for (const std::string spot : { "vec3(2.3, 0.05, 3.3)", "vec3(2.3, 0.05, -3.6)", "vec3(2.0, 0.05, 1.9)" })
		{
			CAPTURE(spot);
			tavern.Lua("local p = scene.find('Player'); p:set_position(" + spot + "); p:script().yaw = -90");
			tavern.Run(0.3f);
			Input::SetKeyState(Key::W, true);
			tavern.Run(3.0f);
			Input::SetKeyState(Key::W, false);
			CHECK(tavern.Position("Player").x < bar.x + 0.1f);
		}
		// The walls are models over plain boxes: the thief stops at the stones' faces, and before the hearth's fire.
		for (const auto& [spot, yaw, axis, limit] : { std::tuple{ "vec3(-4.8, 0.05, 1.7)", 90, 0, -6.0f }, std::tuple{ "vec3(-3.8, 0.05, -3.2)", 0, 2, -4.5f },
				 std::tuple{ "vec3(0.6, 0.05, 3.6)", 180, 2, 4.5f }, std::tuple{ "vec3(-0.85, 0.05, -2.9)", 0, 2, -3.82f } })
		{
			CAPTURE(spot);
			tavern.Lua("local p = scene.find('Player'); p:set_position(" + std::string(spot) + "); p:script().yaw = " + std::to_string(yaw));
			tavern.Run(0.3f);
			Input::SetKeyState(Key::W, true);
			tavern.Run(1.5f);
			Input::SetKeyState(Key::W, false);
			const float reached = std::abs(tavern.Position("Player")[axis]);
			CHECK(reached < std::abs(limit) - 0.2f);
			CHECK(reached > std::abs(limit) - 0.7f);
		}
		CHECK(scene.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("No lamp in the demo's scenes sits in or on a solid body (it would light nothing on that side, for the eye or the guards)")
	{
		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		int lamps = 0;
		for (const auto& file : std::filesystem::directory_iterator(Project::GetAssetDirectory() / "Scenes"))
		{
			if (file.path().extension() != ".pscene")
				continue;
			CAPTURE(file.path().filename().string());
			Scene scene;
			scene.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(scene, file.path(), error), error);
			scene.OnRuntimeStart();
			const PhysicsWorld& physics = *scene.GetPhysicsWorld();
			auto check = [&](entt::entity handle) {
				Entity light(handle, &scene);
				const glm::vec3 position = scene.GetWorldPosition(light);
				// 5 cm of clearance all round: a torch's flame 8 cm over its pole is fine, a lamp on a post's top is not.
				const std::optional<RaycastHit> hit = physics.SphereCast(position, { 0.0f, -1.0f, 0.0f }, 0.05f, 0.001f);
				CAPTURE(light.GetName());
				CAPTURE(position);
				CHECK_FALSE(hit.has_value());
				++lamps;
			};
			for (entt::entity handle : scene.GetRegistry().view<PointLightComponent>())
				check(handle);
			for (entt::entity handle : scene.GetRegistry().view<SpotLightComponent>())
				check(handle);
			scene.OnRuntimeStop();
		}
		CHECK(lamps > 100);
		Project::Unload();
	}

	TEST_CASE("Nothing set down in the demo's scenes floats: a jug, a tankard or a candle above the floor stands on something")
	{
		// The owner, 2026-12-17: a jug past a table's edge hung in the air. Every prop of a family that is set down on
		// something (not hung on a wall) and stands above the floor has a body under its middle within 1.5 cm.
		static const std::array<std::string_view, 9> setDown = { "pottery/", "tankard/", "bottle/", "tableware/", "candle/",
			"candlestick/", "cask/", "crate/", "barrel/" };
		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		int props = 0;
		for (const auto& file : std::filesystem::directory_iterator(Project::GetAssetDirectory() / "Scenes"))
		{
			// The stress district's clutter has no colliders by design (BuildDemoProject.py, stress_props): there is
			// nothing for a ray to meet; its placement stands on the furniture's bounds instead.
			if (file.path().extension() != ".pscene" || file.path().stem() == "Stress")
				continue;
			CAPTURE(file.path().filename().string());
			Scene scene;
			scene.SetAudioDeviceEnabled(false);
			REQUIRE_MESSAGE(SceneSerializer::Deserialize(scene, file.path(), error), error);
			scene.OnRuntimeStart();
			const PhysicsWorld& physics = *scene.GetPhysicsWorld();
			for (auto [handle, mesh] : scene.GetRegistry().view<MeshComponent>().each())
			{
				if (!mesh.Mesh.starts_with("Models/Props/"))
					continue;
				const std::string_view family = std::string_view(mesh.Mesh).substr(std::string_view("Models/Props/").size());
				if (std::none_of(setDown.begin(), setDown.end(), [&](std::string_view f) { return family.starts_with(f); }))
					continue;
				Entity prop(handle, &scene);
				const glm::vec3 base = scene.GetWorldPosition(prop);
				if (base.y < 0.02f)
					continue;
				std::unordered_set<uint64_t> own = { static_cast<uint64_t>(prop.GetUUID()) };
				for (Entity child : prop.GetChildren())
					own.insert(static_cast<uint64_t>(child.GetUUID()));
				const std::optional<RaycastHit> hit = physics.Raycast(base + glm::vec3(0.0f, 0.03f, 0.0f), { 0.0f, -1.0f, 0.0f }, 0.06f,
					[&](UUID id) { return !own.contains(static_cast<uint64_t>(id)); });
				CAPTURE(prop.GetName());
				CAPTURE(base);
				CHECK(hit.has_value());
				if (hit)
					CHECK(hit->Distance <= 0.045f);
				++props;
			}
			scene.OnRuntimeStop();
		}
		CHECK(props > 20);
		Project::Unload();
	}

	TEST_CASE("Cloister: the crossbow shoots only while aimed (right mouse), then reloads; the compass follows the camera")
	{
		Level cloister("Scenes/Cloister.pscene");
		cloister.Run(0.3f);
		auto bolts = [&]() {
			return cloister.Lua("local n = 0; for _, e in ipairs(scene.entities_with('StimSource')) do "
								"if e:get_name() == 'PlainArrow' then n = n + 1 end end; return n"); // bolt 1, the plain one
		};
		Input::SetMouseButtonState(Mouse::ButtonLeft, true);
		cloister.Run(1.0f / 60.0f);
		Input::SetMouseButtonState(Mouse::ButtonLeft, false);
		cloister.Run(0.1f);
		CHECK(bolts() == "0"); // a plain click does nothing yet

		Input::SetMouseButtonState(Mouse::ButtonRight, true);
		cloister.Run(0.1f);
		CHECK(cloister.Lua("return scene.find('Player'):script().aiming") == "true");
		Input::SetMouseButtonState(Mouse::ButtonLeft, true);
		cloister.Run(1.0f / 60.0f);
		Input::SetMouseButtonState(Mouse::ButtonLeft, false);
		Input::SetMouseButtonState(Mouse::ButtonRight, false);
		cloister.Run(1.0f / 60.0f);
		CHECK(bolts() == "1");

		// Then the crossbow reloads: no second shot until the bar is full (reload_time, 2.5 s).
		CHECK(cloister.Lua("return scene.find('Player'):script():reload_progress() < 0.05") == "true");
		cloister.Run(1.0f);
		CHECK(cloister.Lua("local p = scene.find('Player'):script(); local r = p:reload_progress(); return r > 0.3 and r < 0.5") == "true");
		CHECK(cloister.Lua("return scene.find('Player'):script():aim_action() == nil") == "true");
		cloister.Run(1.6f);
		CHECK(cloister.Lua("return scene.find('Player'):script():reload_progress()") == "1");
		CHECK(cloister.Lua("return scene.find('Player'):script():aim_action() ~= nil") == "true");

		// Bearings clockwise from north (-Z): the player starts facing west, down the wing.
		CHECK(cloister.Lua("local C = require('Scripts/Compass'); return math.floor(C.heading(scene.find('Player'):script().yaw) + 0.5)") ==
			  "270");
		CHECK(cloister.Lua("local C = require('Scripts/Compass'); return C.heading(0) == 0 and C.heading(-90) == 90 and C.heading(180) == 180") ==
			  "true");
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: a bolt shoves a limp body; guards see the body by its bones, less of it behind a crate")
	{
		Level cloister("Scenes/Cloister.pscene");
		cloister.Run(1.0f);
		REQUIRE(cloister.Lua("return ai.knock_out(scene.find('GuardNorth'))") == "true");
		Entity body = cloister.Entity("GuardNorth");
		for (int step = 0; step < 150 && body.GetComponent<RagdollComponent>().RuntimeAwake; ++step)
			cloister.Run(0.1f);
		REQUIRE_FALSE(body.GetComponent<RagdollComponent>().RuntimeAwake);

		// Seven silhouette points on the body's parts, all low: it lies on the floor.
		const PerceptionTargetComponent& target = body.GetComponent<PerceptionTargetComponent>();
		CHECK(target.Kind == TargetKind::Body);
		REQUIRE(target.SilhouettePoints.size() == 7);
		for (const glm::vec3& point : target.SilhouettePoints)
			CHECK(point.y < 0.6f);

		// Seen down the north corridor by the other guard, then with a waist-high crate in between.
		auto visible = [&]() {
			cloister.Lua("local g = scene.find('GuardSouth'); g:set_position(vec3(4, 0.05, -9.6)); g:set_rotation(vec3(0, -90, 0))");
			return cloister.SceneInstance.GetPerceptionSystem()->ComputeVisibility(cloister.Entity("GuardSouth"), body).VisiblePoints;
		};
		const uint32_t open = visible();
		CHECK(open >= 4);
		cloister.Lua("local c = scene.create('Crate'); c:set_position(vec3(7.5, 0.5, -9.6)); c:add('BoxCollider', { HalfExtents = vec3(0.3, 0.5, 1.5) })");
		cloister.Run(1.0f / 60.0f); // its body exists after a physics step
		CHECK(visible() < open);

		// A bolt into the body from the corridor shoves it along its flight (moved out of the corner
		// first, so there is no wall behind it).
		cloister.Lua("scene.find('GuardNorth'):set_position(vec3(2, 0.05, -9.6))");
		cloister.Run(1.5f);
		auto worldPoints = [&]() {
			std::vector<glm::vec3> points;
			const glm::mat4 world = cloister.SceneInstance.GetWorldTransform(body);
			for (const glm::vec3& point : body.GetComponent<PerceptionTargetComponent>().SilhouettePoints)
				points.push_back(glm::vec3(world * glm::vec4(point, 1.0f)));
			return points;
		};
		const std::vector<glm::vec3> limbsBefore = worldPoints();
		cloister.Lua("local g = scene.find('GuardNorth'):get_position(); local a = scene.instantiate('Prefabs/WaterArrow.pprefab', g + vec3(-1.5, 0.25, 0)); "
					 "a:look_at(g + vec3(0, 0.15, 0)); _G.test_bolt = a");
		cloister.Run(1.0f / 60.0f);
		cloister.Lua("physics.set_velocity(_G.test_bolt, (scene.find('GuardNorth'):get_position() + vec3(0, 0.15, 0) - _G.test_bolt:get_position()):normalized() * 32)");
		cloister.Run(1.0f);
		const std::vector<glm::vec3> limbsAfter = worldPoints();
		float moved = 0.0f, pushedAway = 0.0f;
		for (size_t i = 0; i < limbsBefore.size(); ++i)
		{
			if (glm::distance(limbsAfter[i], limbsBefore[i]) > moved)
			{
				moved = glm::distance(limbsAfter[i], limbsBefore[i]);
				pushedAway = limbsAfter[i].x - limbsBefore[i].x;
			}
		}
		// The struck limb swung (9-15 cm, depending on how the body came to lie: arm raised with a lantern or not).
		CHECK(moved > 0.05f);
		CHECK(pushedAway > 0.0f); // away from the shooter
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: the two guards walking the ring opposite ways meet and pass each other")
	{
		Level cloister("Scenes/Cloister.pscene");
		float together = 0.0f, longest = 0.0f, closest = 100.0f, travelledNorth = 0.0f, travelledSouth = 0.0f;
		glm::vec3 lastNorth = cloister.Position("GuardNorth"), lastSouth = cloister.Position("GuardSouth");
		for (int step = 0; step < 90 * 10; ++step) // 90 s: they meet several times
		{
			cloister.Run(0.1f);
			const glm::vec3 north = cloister.Position("GuardNorth"), south = cloister.Position("GuardSouth");
			const float distance = glm::length(glm::vec2(north.x - south.x, north.z - south.z));
			closest = std::min(closest, distance);
			together = distance < 1.0f ? together + 0.1f : 0.0f; // a stretch of standing chest to chest
			longest = std::max(longest, together);
			travelledNorth += glm::distance(north, lastNorth);
			travelledSouth += glm::distance(south, lastSouth);
			lastNorth = north;
			lastSouth = south;
		}
		CHECK(closest < 3.0f);    // they did meet
		CHECK(longest < 5.0f);    // a pause together at a shared corner, never a deadlock (they used to circle it for good)
		CHECK(travelledNorth > 60.0f);
		CHECK(travelledSouth > 60.0f);
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: the way from the east wing to the west leads around the ring or through the garden doors")
	{
		Level cloister("Scenes/Cloister.pscene");
		cloister.Run(0.5f);
		NavigationSystem& navigation = *cloister.SceneInstance.GetNavigationSystem();
		std::optional<NavPath> path = navigation.FindPath({ 24.5f, 0.0f, 0.0f }, { -24.5f, 0.0f, 0.0f });
		REQUIRE(path.has_value());
		CHECK(path->Complete);
		// Straight through the garden: in by the east doors, out by the west ones.
		CHECK(path->Length < 52.0f);
		std::optional<NavPath> intoGarden = navigation.FindPath({ 9.6f, 0.0f, 0.0f }, { 0.0f, 0.0f, 3.0f });
		REQUIRE(intoGarden.has_value());
		CHECK(intoGarden->Complete);
		CHECK(intoGarden->Length < 12.0f);

		// Eight door leaves, two on each side of the garden, all closed.
		CHECK(cloister.Lua("local n = 0; for _, e in ipairs(scene.entities_with('Script')) do local s = e:script(); "
						   "if s and s.is_door and not s:is_open() then n = n + 1 end end; return n") == "8");
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Cloister: the guards walk the ring past the garden doors without opening them; the west wing ends the mission")
	{
		Level cloister("Scenes/Cloister.pscene");
		bool opened = false;
		bool moved = false;
		const glm::vec3 start = cloister.Position("GuardNorth");
		for (int step = 0; step < 50; ++step) // 25 s: both guards pass at least one doorway
		{
			cloister.Run(0.5f);
			opened = opened || cloister.Lua("for _, e in ipairs(scene.entities_with('Script')) do local s = e:script(); "
											"if s and s.is_door and s:is_open() then return true end end return false") == "true";
			moved = moved || glm::distance(cloister.Position("GuardNorth"), start) > 8.0f;
		}
		CHECK(moved);
		CHECK_FALSE(opened);

		// The thief walks into the west wing's end: the mission is won.
		cloister.Lua("scene.find('Player'):set_position(vec3(-24.5, 0.1, 0))");
		cloister.Run(0.5f);
		CHECK(cloister.Lua("return require('Scripts/Mission/Mission').current.state") == "\"complete\"");
		CHECK(cloister.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("AudioLab: ambience to choose, a wall of doors each with its own sound, floors to land on, a panel that plays any clip")
	{
		Level lab("Scenes/AudioLab.pscene");
		lab.Run(0.5f);
		const std::string labScript = "local lab = scene.find('AudioLab'):script(); ";
		CHECK(lab.Lua("return audio.is_playing(scene.find('Ambience'))") == "true");
		CHECK(lab.Lua("return audio.is_playing(scene.find('Hearth'))") == "true");

		// Ambience: every loop of the catalog in turn, then silence; the hearth off and on.
		CHECK(lab.Lua(labScript + R"(
			local Catalog = require('Scripts/Lab/AudioCatalog')
			local all = #Catalog.loops > 0
			for _, group in ipairs(Catalog.loops) do
				for _, clip in ipairs(group.clips) do
					lab:set_ambience(clip)
					all = all and audio.is_playing(lab.ambience) and lab.ambience:get('AudioSource').Clip == clip
				end
			end
			lab:set_ambience(nil)
			lab:toggle_hearth()
			return all and not audio.is_playing(lab.ambience) and not audio.is_playing(lab.hearth))") == "true");
		lab.Lua(labScript + "lab:toggle_hearth(); lab:set_volume(0.8); lab:set_ambience(require('Scripts/Lab/AudioCatalog').loops[1].clips[1])");
		CHECK(lab.Lua("return math.abs(scene.find('Ambience'):get('AudioSource').Volume - 0.8) < 1e-4") == "true");

		// The wall of doors: each door creaks and falls shut with its own variant (the random one with the game's).
		const int doors = std::stoi(lab.Lua(labScript + "return #lab.lab_doors"));
		CHECK(doors >= 4);
		for (int index = 1; index <= doors; ++index)
		{
			CAPTURE(index);
			const std::string door = labScript + "local d = lab.lab_doors[" + std::to_string(index) + "]:script(); ";
			if (lab.Lua(door + "return d.locked") == "true")
				continue;
			lab.Lua(door + "lab:work_door(d.entity)");
			CHECK(lab.Lua(door + R"(
				local N = require('Scripts/AI/Noises')
				if d.open_clip ~= '' then return N.last_clip == d.open_clip end
				for _, c in ipairs(N.sounds.DoorOpen.clip) do if c == N.last_clip then return true end end
				return false)") == "true");
			lab.Run(1.0f);
			lab.Lua(door + "lab:work_door(d.entity)");
			lab.Run(1.5f);
			CHECK(lab.Lua(door + "return d:is_open()") == "false");
			CHECK(lab.Lua(door + R"(
				local N = require('Scripts/AI/Noises')
				if d.shut_clip ~= '' then return N.last_clip == d.shut_clip end
				for _, c in ipairs(N.sounds.DoorShut.clip) do if c == N.last_clip then return true end end
				return false)") == "true");
		}
		CHECK(lab.Lua("return scene.find('LabDoor_Locked'):script().locked") == "true");

		// The far doors' cycle: every 4 s a door sound, each door opened and shut before the next.
		lab.Lua(labScript + "lab.cycle = true; lab.timer = 0.01");
		lab.Run(0.1f);
		CHECK(lab.Lua("return scene.find('Door_3m'):script():is_open()") == "true");
		lab.Run(4.0f);
		CHECK(lab.Lua("return scene.find('Door_3m'):script():is_open()") == "false");
		lab.Run(4.0f);
		CHECK(lab.Lua("return scene.find('Door_10m'):script():is_open()") == "true");
		lab.Lua(labScript + "lab.cycle = false");

		// Each floor under the thief is the one its lamp names.
		for (const char* floor : { "Stone", "Wood", "Metal", "Gravel", "Carpet", "Grass", "Moss" })
		{
			CAPTURE(floor);
			const glm::vec3 lamp = lab.Position(std::string("Lamp_") + floor);
			lab.Lua("scene.find('Player'):set_position(vec3(0, 0.05, " + std::to_string(lamp.z) + "))");
			lab.Run(0.2f);
			CHECK(lab.Lua("return (require('Scripts/AI/Noises').surface_under(scene.find('Player')))") ==
				  std::string("\"") + floor + "\"");
		}

		// Dropping from the ledge onto the wooden floor lands with a wooden step.
		const glm::vec3 wood = lab.Position("Lamp_Wood");
		lab.Lua("require('Scripts/AI/Noises').last_clip = nil; scene.find('Player'):set_position(vec3(1.0, 1.5, " +
				std::to_string(wood.z) + "))");
		lab.Run(1.5f);
		CHECK(lab.Lua("local c = require('Scripts/AI/Noises').last_clip; return c ~= nil and c:find('Footstep_Wood') ~= nil") == "true");

		// The panel: the thief stands while it is open; a clip plays where it was asked to.
		lab.Lua(labScript + "lab:toggle_panel()");
		CHECK(lab.Lua("return game.get('ui_open')") == "true");
		lab.Lua(labScript + "lab.distance = 8; lab.side = 1; lab:play('Audio/Generated/Door_Shut_01.wav')");
		CHECK(lab.Lua(labScript + "return lab.played[#lab.played]") == "\"Audio/Generated/Door_Shut_01.wav\"");
		CHECK(lab.Lua(labScript + "return math.abs((lab.marker.position - (scene.find('Player'):get_position() + vec3(0, 1.6, 0))):length() - 8) < 0.01") ==
			  "true");
		lab.Lua(labScript + "lab:toggle_panel()");
		CHECK(lab.Lua("return game.get('ui_open')") == "false");

		// Every clip the lab lists and every clip the game's noises name decodes and plays.
		const std::string failed = lab.Lua(R"(
			local Noises = require('Scripts/AI/Noises')
			local Catalog = require('Scripts/Lab/AudioCatalog')
			local clips, failed = {}, {}
			local function add(clip)
				if type(clip) == 'table' then for _, c in ipairs(clip) do clips[c] = true end
				elseif clip then clips[clip] = true end
			end
			for _, clip in pairs(Noises.footstep_clips) do add(clip) end
			for _, sound in pairs(Noises.sounds) do add(sound.clip) end
			add(Noises.arrow.clip)
			for _, group in ipairs(Catalog.effects) do add(group.clips) end
			for _, group in ipairs(Catalog.loops) do add(group.clips) end
			add(Catalog.procedural)
			for clip in pairs(clips) do
				if not audio.play_at(clip, vec3(0, 0, 0), 0.0) then table.insert(failed, clip) end
			end
			return table.concat(failed, ','))");
		CHECK(failed == "\"\"");

		// Carpet, grass and moss share the generated soft step (the owner's verdict); only the volume differs.
		CHECK(lab.Lua("local N = require('Scripts/AI/Noises'); local c = N.footstep_clips; "
					  "return #c.Carpet == 7 and c.Grass == c.Carpet and c.Moss == c.Carpet "
					  "and c.Carpet[1]:match('^Audio/Generated/Footstep_Soft_') ~= nil") == "true");

		// A list of variants: each play picks one of them (the scene's seeded math.random), all of them in time.
		CHECK(lab.Lua("local N = require('Scripts/AI/Noises'); local seen = {}; "
					  "for i = 1, 60 do seen[N.clip({ 'a', 'b', 'c' })] = true end; "
					  "return N.clip('x') == 'x' and seen.a and seen.b and seen.c and N.clip({ 'y' }) == 'y'") == "true");
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("Every scene with the thief has a camera for him to carry (a scene without one keeps the default view still)")
	{
		const std::filesystem::path scenes = std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "Assets/Scenes";
		for (const auto& file : std::filesystem::directory_iterator(scenes))
		{
			if (file.path().extension() != ".pscene")
				continue;
			CAPTURE(file.path().filename().string());
			std::ifstream stream(file.path());
			const nlohmann::json data = nlohmann::json::parse(stream, nullptr, false);
			REQUIRE_FALSE(data.is_discarded());
			bool thief = false, camera = false;
			for (const nlohmann::json& entity : data["Entities"])
			{
				const nlohmann::json& components = entity["Components"];
				if (components.contains("Script") && components["Script"].value("Script", "") == "Scripts/Player.lua")
					thief = true;
				if (components.contains("Camera"))
					camera = true;
			}
			CHECK((!thief || camera));
		}
	}

	TEST_CASE("Generated sounds: every one in the demo has its provenance, accepted by the owner (Tools/AudioGen)")
	{
		const std::filesystem::path folder = std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "Assets/Audio/Generated";
		if (!std::filesystem::exists(folder))
			return;
		for (const auto& file : std::filesystem::directory_iterator(folder))
		{
			if (file.path().extension() != ".wav")
				continue;
			CAPTURE(file.path().string());
			std::filesystem::path provenance = file.path();
			provenance.replace_extension(".json");
			REQUIRE(std::filesystem::exists(provenance));
			std::ifstream stream(provenance);
			const nlohmann::json data = nlohmann::json::parse(stream, nullptr, false);
			REQUIRE_FALSE(data.is_discarded());
			CHECK(data.value("ai_generated", false));
			CHECK(data["owner"].value("decision", "").starts_with("accepted")); // "accepted", or "accepted as Footstep_Gravel"
			CHECK_FALSE(data.value("model", "").empty());
			CHECK_FALSE(data.value("license", "").empty());
			CHECK(data["checks"].value("passed", false));
		}
	}

	TEST_CASE("PropLab: every generated prop loads as its provenance says, its texture sheets shared, its collision in place")
	{
		std::string error;
		REQUIRE_MESSAGE(Project::Load(std::filesystem::path(PENUMBRA_DEMO_PROJECT_DIR) / "project.json", error), error);
		const std::filesystem::path props = Project::GetAssetDirectory() / "Models/Props";
		std::shared_ptr<const TextureData> woodSheet;
		size_t count = 0;
		for (const auto& file : std::filesystem::recursive_directory_iterator(props))
		{
			if (file.path().extension() != ".json")
				continue;
			CAPTURE(file.path().string());
			std::ifstream stream(file.path());
			const nlohmann::json provenance = nlohmann::json::parse(stream, nullptr, false);
			REQUIRE_FALSE(provenance.is_discarded());
			const std::string folder = "Models/Props/" + provenance["family"].get<std::string>() + "/";
			for (int lod = 0; lod < 3; lod++)
			{
				const std::string path = folder + provenance["files"]["lod" + std::to_string(lod)].get<std::string>();
				const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(path);
				REQUIRE_MESSAGE(mesh, path);
				CHECK(mesh->Indices.size() / 3 == provenance["triangles"][lod].get<size_t>());
				for (const auto& texture : mesh->Textures)
					CHECK(texture->IsValid());
				if (lod > 0)
					continue;
				// Metres, Y up, the pivot at the middle of the base: as the provenance measured it.
				const auto& bounds = provenance["bounds"];
				for (int axis = 0; axis < 3; axis++)
				{
					CHECK(Test::Near(mesh->Bounds.Min[axis], bounds["min"][axis].get<float>(), 0.001f));
					CHECK(Test::Near(mesh->Bounds.Max[axis], bounds["max"][axis].get<float>(), 0.001f));
				}
				if (provenance.value("pivot", "base") == "base") // held props are pivoted at the grip
					CHECK(Test::Near(mesh->Bounds.Min.y, 0.0f, 0.002f));
				for (size_t m = 0; m < mesh->Materials.size(); m++)
				{
					if (mesh->Materials[m].Name != "wood")
						continue;
					const auto& sheet = mesh->Textures[static_cast<size_t>(mesh->Materials[m].AlbedoTexture)];
					if (!woodSheet)
						woodSheet = sheet;
					CHECK(sheet == woodSheet); // one copy of the oak boards for every prop
				}
			}
			count++;
		}
		CHECK(count >= 14);
		CHECK(woodSheet == AssetManager::GetTexture("Textures/Planks/planks_1000_albedo.png"));

		// In the lab, a prop's collision boxes stand where its provenance put them: a crate stops a ray.
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		REQUIRE_MESSAGE(SceneSerializer::Deserialize(scene, Project::GetAssetDirectory() / "Scenes/PropLab.pscene", error), error);
		scene.OnRuntimeStart();
		Test::Simulate(scene, 0.1f);
		const glm::vec3 crate = scene.GetWorldPosition(scene.FindEntityByName("crate_large"));
		const auto hit = scene.GetPhysicsWorld()->Raycast(crate + glm::vec3(0.0f, 0.3f, -1.5f), { 0.0f, 0.0f, 1.0f }, 5.0f); // from behind the row
		REQUIRE(hit.has_value());
		CAPTURE(hit->Distance);
		CHECK(Test::Near(hit->Distance, 1.5f - 0.35f, 0.02f));
		// The court's round arch (props part 2): the thief walks through its opening, the wall over it stops a ray.
		const glm::vec3 arch = scene.GetWorldPosition(scene.FindEntityByName("Court_arch_round"));
		CHECK_FALSE(scene.GetPhysicsWorld()->Raycast(arch + glm::vec3(0.0f, 1.5f, -2.0f), { 0.0f, 0.0f, 1.0f }, 4.0f).has_value());
		const auto wall = scene.GetPhysicsWorld()->Raycast(arch + glm::vec3(0.0f, 3.5f, -2.0f), { 0.0f, 0.0f, 1.0f }, 4.0f);
		REQUIRE(wall.has_value());
		CHECK(Test::Near(wall->Distance, 2.0f - 0.15f, 0.02f));
		// The clutter corner (props part 3): a plate lies on the feast table's top (0.78 m), 2 cm of pewter on it.
		const glm::vec3 plate = scene.GetWorldPosition(scene.FindEntityByName("Clutter_tableware_plate_-9"));
		CHECK(Test::Near(plate.y, 0.78f, 0.001f));
		const auto onPlate = scene.GetPhysicsWorld()->Raycast(plate + glm::vec3(0.0f, 1.0f, 0.0f), { 0.0f, -1.0f, 0.0f }, 2.0f);
		REQUIRE(onPlate.has_value());
		CHECK(Test::Near(onPlate->Distance, 1.0f - 0.02f, 0.005f));
		// The bedchamber (props part 4): the grand bed stops a ray at its mattress's top (0.38 m rails + 0.22 m).
		const glm::vec3 bed = scene.GetWorldPosition(scene.FindEntityByName("Bedchamber_bed_grand"));
		const auto onBed = scene.GetPhysicsWorld()->Raycast(bed + glm::vec3(0.0f, 2.0f, 0.3f), { 0.0f, -1.0f, 0.0f }, 3.0f);
		REQUIRE(onBed.has_value());
		CHECK(Test::Near(onBed->Distance, 2.0f - 0.6f, 0.005f));
		// The tavern's corner (the tavern brief): the bar's top at 1.05 m stops a ray, the great cask stands taller than
		// the barmaid behind it, and the stove's and the still's embers glow (an emissive material).
		const glm::vec3 counter = scene.GetWorldPosition(scene.FindEntityByName("Tavern_bar"));
		const auto onBar = scene.GetPhysicsWorld()->Raycast(counter + glm::vec3(0.0f, 2.0f, 0.0f), { 0.0f, -1.0f, 0.0f }, 3.0f);
		REQUIRE(onBar.has_value());
		CHECK(Test::Near(onBar->Distance, 2.0f - 1.05f, 0.005f));
		const std::shared_ptr<const MeshData> cask = AssetManager::GetMesh("Models/Props/cask/cask_great.glb");
		REQUIRE(cask);
		CHECK(cask->Bounds.Max.y > 1.6f);
		for (const char* glowing : { "Models/Props/stove/stove_box.glb", "Models/Props/still/still_copper.glb" })
		{
			CAPTURE(glowing);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(glowing);
			REQUIRE(mesh);
			CHECK(std::any_of(mesh->Materials.begin(), mesh->Materials.end(),
				[](const MaterialData& m) { return m.Name == "ember" && m.Emissive.r > 0.5f; }));
		}
		// The pictures on the bedchamber's wall: each frame's canvas wears its picture, is the picture's shape, sits in
		// the middle of the frame's opening and stands in front of the wall's face (5.55 m), inside the frame's depth.
		for (const char* picture : { "mayor_portrait", "feast_still_life", "manor_vineyard" })
		{
			CAPTURE(picture);
			const Entity frame = scene.FindEntityByName(std::string("Bedchamber_picture_") + picture);
			REQUIRE(frame);
			Entity canvas;
			for (Entity child : frame.GetChildren())
				if (child.GetName() == "Canvas")
					canvas = child;
			REQUIRE(canvas);
			const std::string path = canvas.GetComponent<MaterialComponent>().AlbedoTexture;
			CHECK(path == std::string("Textures/Pictures/") + picture + ".png");
			const std::shared_ptr<const TextureData> texture = AssetManager::GetTexture(path);
			REQUIRE(texture);
			REQUIRE(texture->IsValid());
			const glm::vec3 size = canvas.GetComponent<TransformComponent>().Scale;
			CHECK(Test::Near(size.x / size.y, float(texture->Width) / float(texture->Height), 0.01f));
			const glm::vec3 framePosition = scene.GetWorldPosition(frame);
			const glm::vec3 canvasPosition = scene.GetWorldPosition(canvas);
			CHECK(Test::Near(canvasPosition.x, framePosition.x, 0.001f));
			CHECK(canvasPosition.z > 5.55f);
			CHECK(canvasPosition.z < framePosition.z + 0.03f);
		}
		scene.OnRuntimeStop();
		AssetManager::Clear();
		Project::Unload();
	}

	TEST_CASE("Every level's doors are PropGen's plank doors fitted to their doorways; a pair shows its fronts on one side")
	{
		for (const char* scenePath : { "Scenes/Stealth.pscene", "Scenes/Mission1.pscene", "Scenes/AudioLab.pscene", "Scenes/Cloister.pscene" })
		{
			CAPTURE(scenePath);
			Level level(scenePath);
			level.Run(0.1f);
			// Each door: its leaf is a door model, and a ray along the doorway's middle, a metre in front, meets it.
			// A pair's second leaf (turned half round) uses the mirrored model, so both fronts face the same way.
			const std::string report = level.Lua(R"(
				local doors, problems, fronts = 0, {}, {}
				for _, e in ipairs(scene.entities_with('Script')) do
					local d = e:script()
					if d and d.is_door then
						doors = doors + 1
						local name = e:get_name()
						local leaf = d.panel and d.panel:children()[1]
						local mesh = leaf and leaf:get('Mesh').Mesh or ''
						if not mesh:find('^Models/Props/door/door_') then table.insert(problems, name .. ': ' .. mesh) end
						local f = d:facing()
						local hit = physics.raycast(d:center() + vec3(0, 1.2, 0) + f * 1.0, f * -1, 2.0)
						if not hit or hit.entity:get_name() ~= 'Panel' or hit.entity:parent():get_name() ~= name then
							table.insert(problems, name .. ': the ray misses its leaf')
						elseif math.abs(hit.distance - 0.96) > 0.03 then
							table.insert(problems, name .. ': its front at ' .. hit.distance)
						end
						fronts[name] = mesh:find('inner_back') and f * -1 or f
					end
				end
				for name, front in pairs(fronts) do
					local pair = name:match('^(.*)Right$')
					if pair and fronts[pair .. 'Left'] and front:dot(fronts[pair .. 'Left']) < 0.99 then
						table.insert(problems, name .. ': its front faces away from its pair')
					end
				end
				return doors .. ' doors; ' .. table.concat(problems, ', ')
			)");
			MESSAGE(report);
			REQUIRE(report.find(" doors; ") != std::string::npos);
			CHECK(report.substr(report.find(" doors; ") + 8) == "\""); // nothing after the count but the closing quote
			CHECK(std::stoi(report.substr(1)) > 0);
		}
	}

	TEST_CASE("CharacterLab: every clip plays on every character; the parts characters hide exist; they stand 1.8 m tall")
	{
		Level lab("Scenes/CharacterLab.pscene");
		lab.Run(0.5f);
		const std::string labScript = "local lab = scene.find('CharacterLab'):script(); ";
		CHECK(lab.Lua(labScript + "return #lab.figures") == "6");
		// Scripts/AI/Clips.lua (written with the models by Tools/ImportCharacters.py) lists exactly the models' clips.
		CHECK(lab.Lua(labScript + R"(
			local Clips = require('Scripts/AI/Clips')
			local ok, count = true, 0
			for name in pairs(Clips) do count = count + 1 end
			for _, figure in ipairs(lab.figures) do
				ok = ok and #anim.clips(figure.model) == count
			end
			for name in pairs(Clips) do
				lab:play(name)
				for _, figure in ipairs(lab.figures) do ok = ok and anim.is_playing(figure.model, name) end
			end
			return ok and count >= 30)") == "true");
		// The moving clips know their ground speed; the walk is about a metre a second, the sprint over three.
		CHECK(lab.Lua("local C = require('Scripts/AI/Clips'); return C.Walk.ground_speed > 0.8 and C.Walk.ground_speed < 1.3 and "
					  "C.Sprint.ground_speed > 3.0 and C.Crouch_Walk.ground_speed > 0.4 and C.Idle.ground_speed == 0") == "true");
		// At the game's speeds: steps as people take them, strides near the clip's own, a foot on the ground going back as fast
		// as he goes forward (Scripts/Shared/Locomotion.lua).
		CHECK(lab.Lua(R"(
			local L, C = require('Scripts/Shared/Locomotion'), require('Scripts/AI/Clips')
			for _, g in ipairs({ { 'Walk', 1.6, 125, 135 }, { 'Walk', 1.84, 135, 145 }, { 'Walk_Formal', 1.4, 118, 126 }, { 'Walk', 1.2, 107, 116 },
				{ 'Crouch_Walk', 1.2, 105, 118 }, { 'Run', 3.0, 150, 160 }, { 'Run', 3.45, 153, 162 }, { 'Run', 2.2, 145, 155 },
				{ 'Jog', 5.0, 170, 180 }, { 'Jog', 5.75, 176, 188 }, { 'Sprint', 3.8, 155, 165 } }) do
				local clip, speed, least, most = table.unpack(g)
				local rate, stride = L.fit(clip, speed)
				local steps = rate * 120 / C[clip].duration
				assert(steps > least and steps < most, clip .. ' at ' .. speed .. ': ' .. steps .. ' steps a minute')
				assert(stride > 0.7 and stride < 1.2, clip .. ' at ' .. speed .. ': a stride of ' .. stride)
				assert(math.abs(rate * stride * C[clip].ground_speed - speed) < 1e-3, clip .. ' slides')
			end
			return true)") == "true");
		lab.Lua(labScript + "lab:set_light('moon'); lab:set_speed(0.5); lab:set_turn('back')");
		lab.Run(0.1f);
		CHECK_FALSE(lab.Entity("Fig_Cook_Lamp").GetComponent<PointLightComponent>().Enabled);
		CHECK(lab.Lua("return math.abs(scene.find('Fig_Cook'):get_rotation().y) < 0.5") == "true");

		for (const char* name : { "Fig_Thief", "Fig_Watchman", "Fig_Sergeant", "Fig_Cook", "Fig_Maid", "Fig_Woman" })
		{
			Entity model;
			for (Entity child : lab.Entity(name).GetChildren())
				if (child.GetName() == "Model")
					model = child;
			REQUIRE(model);
			const MeshComponent& mesh = model.GetComponent<MeshComponent>();
			const std::shared_ptr<const MeshData> data = AssetManager::GetMesh(mesh.Mesh);
			REQUIRE(data);
			std::set<std::string> nodes;
			for (const Submesh& submesh : data->Submeshes)
				nodes.insert(submesh.Node);
			for (const std::string& hidden : mesh.HiddenNodes)
				CHECK_MESSAGE(nodes.contains(hidden), name, " hides ", hidden, ", which the model does not have");
			CHECK(nodes.contains("Face"));
			const float height = data->Bounds.Max.y - data->Bounds.Min.y;
			CHECK_MESSAGE(height > 1.7f, name, " is ", height, " m tall");
			CHECK_MESSAGE(height < 2.0f, name, " is ", height, " m tall");
		}
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("CharacterLab: the cast (Scripts/AI/Cast.lua) stands in the second row and in the studio as in the levels; the Cast tab steps up to one")
	{
		Level lab("Scenes/CharacterLab.pscene");
		lab.Run(0.2f);
		const std::string labScript = "local lab = scene.find('CharacterLab'):script(); ";
		// Every cast member stands in the lab's second row, dressed; the lab found them all.
		CHECK(lab.Lua("local Cast = require('Scripts/AI/Cast'); local ok = #Cast >= 9; "
					  "for _, m in ipairs(Cast) do local e = scene.find(m.entity); local dressed = false; "
					  "if e then for _, c in ipairs(e:children()) do if c:get_name() == 'Model' then dressed = c:get('Mesh').Mesh == 'Models/Characters/' .. m.file end end end; "
					  "ok = ok and dressed and #m.role > 0 end; return ok") == "true");
		CHECK(lab.Lua(labScript + "return #lab.cast == #require('Scripts/AI/Cast')") == "true");

		// The second row is drawn only on the Cast tab: hidden until then, its lamps out (every frame's cost).
		const std::string castShown = "local function shown(e) if e:has('Mesh') and e:get('Mesh').Visible then return true end "
									  "if e:has('PointLight') and e:get('PointLight').Enabled then return true end "
									  "for _, c in ipairs(e:children()) do if shown(c) then return true end end return false end; ";
		CHECK(lab.Lua(castShown + "return shown(scene.find('Cast_maid')) or shown(scene.find('Cast_maid_Lamp'))") == "false");
		CHECK(lab.Lua(castShown + "return shown(scene.find('Fig_Maid'))") == "true");

		// The Cast tab: the thief steps up to the maid, 3 m in front of her and a step to the left.
		CHECK(lab.Lua(labScript + "return lab:show_cast('maid')") == "true");
		CHECK(lab.Lua(castShown + "return shown(scene.find('Cast_maid')) and shown(scene.find('Cast_maid_Lamp'))") == "true");
		CHECK(lab.Lua(labScript + "return lab:show_cast('nobody')") == "false");
		lab.Run(0.2f);
		CHECK(lab.Lua("local d = scene.find('Player'):get_position() - scene.find('Cast_maid'):get_position(); "
					  "return math.abs(d.x + 0.8) < 0.3 and d.z > 2.5 and d.z < 3.5") == "true");
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());

		// The maid in the cast wears what the maid in the mission wears; she stands in the mission.
		auto hiddenOf = [](Scene& scene, const char* name)
		{
			std::vector<std::string> hidden;
			Entity entity = scene.FindEntityByName(name);
			REQUIRE_MESSAGE(entity, name);
			for (Entity child : entity.GetChildren())
				if (child.GetName() == "Model")
					hidden = child.GetComponent<MeshComponent>().HiddenNodes;
			std::sort(hidden.begin(), hidden.end());
			return hidden;
		};
		Level mission("Scenes/Mission1.pscene");
		CHECK(hiddenOf(lab.SceneInstance, "Cast_maid") == hiddenOf(mission.SceneInstance, "Maid"));
		CHECK(lab.Lua("for _, m in ipairs(require('Scripts/AI/Cast')) do if m.id == 'maid' then "
					  "for _, place in ipairs(m.used_in) do if place == 'Scenes/Mission1.pscene: Maid' then return true end end end end; return false") == "true");

		// The studio the gallery's pictures are taken in (no player: only loaded) has every cast member, dressed as in
		// the lab.
		Scene studio;
		std::string error;
		studio.SetAudioDeviceEnabled(false);
		REQUIRE_MESSAGE(SceneSerializer::Deserialize(studio, Project::GetAssetDirectory() / "Scenes/CharacterStudio.pscene", error), error);
		CHECK(hiddenOf(studio, "Studio_maid") == hiddenOf(lab.SceneInstance, "Cast_maid"));
		CHECK(hiddenOf(studio, "Studio_thief") == hiddenOf(lab.SceneInstance, "Cast_thief"));
	}

	TEST_CASE("CharacterLab: every look of Scripts/AI/Wardrobe.lua names parts its file has; the Wardrobe tab dresses the figures")
	{
		Level lab("Scenes/CharacterLab.pscene");
		lab.Run(0.2f);
		// Every part the wardrobe lists is a node of its file.
		for (const char* file : { "Male.glb", "Female.glb" })
		{
			CAPTURE(file);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(std::string("Models/Characters/") + file);
			REQUIRE(mesh);
			std::string nodes = "{";
			for (const Submesh& submesh : mesh->Submeshes)
				nodes += "['" + submesh.Node + "'] = true, ";
			nodes += "}";
			CHECK(lab.Lua("local nodes = " + nodes + "; local W = require('Scripts/AI/Wardrobe')['" + file + "']; local ok, looks = #W.parts > 0, 0; "
						  "for _, part in ipairs(W.parts) do ok = ok and nodes[part] == true end; "
						  "for _, shown in pairs(W.looks) do looks = looks + 1; for _, part in ipairs(shown) do ok = ok and nodes[part] == true end end; "
						  "return ok and looks >= 4") == "true");
		}
		auto hidden = [&](const char* figure) {
			return lab.Lua("for _, c in ipairs(scene.find('" + std::string(figure) + "'):children()) do if c:get_name() == 'Model' then "
						   "local h = {}; for _, n in ipairs(c:get('Mesh').HiddenNodes) do h[n] = true end; "
						   "return (h.Ranger_Head_Hood and 'hood off' or 'hood on') .. ',' .. ((h.Peasant_Body and h.Dress_Bodice) and 'no dress' or 'dress') end end");
		};
		const std::string labScript = "local lab = scene.find('CharacterLab'):script(); ";
		CHECK(hidden("Fig_Maid") == R"("hood off,dress")");
		lab.Lua(labScript + "lab:set_look('townswoman, hooded')");
		CHECK(hidden("Fig_Maid") == R"("hood on,dress")");
		CHECK(hidden("Fig_Cook") == R"("hood off,dress")"); // a women's look leaves the men as cast
		lab.Lua(labScript + "lab:set_look('huntress, hooded')");
		CHECK(hidden("Fig_Maid") == R"("hood on,no dress")");
		lab.Lua(labScript + "lab:set_look('cast')");
		CHECK(hidden("Fig_Maid") == R"("hood off,dress")");
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());

		// The tavern has a townsman just in from the night, his hood up.
		Level mission("Scenes/Mission1.pscene");
		Entity patron;
		for (Entity child : mission.Entity("Patron1").GetChildren())
			if (child.GetName() == "Model")
				patron = child;
		REQUIRE(patron);
		const std::vector<std::string>& patronHidden = patron.GetComponent<MeshComponent>().HiddenNodes;
		CHECK(std::find(patronHidden.begin(), patronHidden.end(), "Ranger_Head_Hood") == patronHidden.end());
		CHECK(std::find(patronHidden.begin(), patronHidden.end(), "Peasant_Body") == patronHidden.end());
	}

	TEST_CASE("Characters: the thief wears a black cloak skinned to the spine and the thighs, and a hood of its own colour")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Thief.glb");
		REQUIRE(mesh);
		REQUIRE(mesh->IsSkinned());
		auto submeshOf = [&](const std::string& node) -> const Submesh*
		{
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == node)
					return &submesh;
			return nullptr;
		};
		auto verticesOf = [&](const Submesh& submesh)
		{
			std::set<uint32_t> vertices(mesh->Indices.begin() + submesh.IndexOffset, mesh->Indices.begin() + submesh.IndexOffset + submesh.IndexCount);
			return vertices;
		};
		const Submesh* cloak = submeshOf("Cloak");
		const Submesh* body = submeshOf("Ranger_Body");
		const Submesh* hood = submeshOf("Ranger_Head_Hood");
		REQUIRE(cloak);
		REQUIRE(body);
		REQUIRE(hood);

		// From the neck to below the knees, behind the body, and moved only by the spine, the clavicles, the pelvis and
		// the thighs (the hem swings with the stride; nothing follows the arms or the calves).
		const std::set<std::string> carriers = { "spine_01", "spine_02", "spine_03", "clavicle_l", "clavicle_r", "pelvis", "thigh_l", "thigh_r" };
		std::set<std::string> used;
		float top = -10.0f, hem = 10.0f, cloakDepth = 0.0f;
		const std::set<uint32_t> cloakVertices = verticesOf(*cloak);
		for (uint32_t v : cloakVertices)
		{
			const glm::vec3& position = mesh->Vertices[v].Position;
			top = std::max(top, position.y);
			hem = std::min(hem, position.y);
			cloakDepth += position.z;
			const SkinVertex& skin = mesh->SkinVertices[v];
			for (int i = 0; i < 4; i++)
				if (skin.Weights[i] > 0.0f)
					used.insert(mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[i]].Node].Name);
		}
		cloakDepth /= static_cast<float>(cloakVertices.size());
		CHECK(top > 1.45f);
		CHECK(top < 1.65f);
		CHECK(hem > 0.3f);
		CHECK(hem < 0.5f);
		for (const std::string& bone : used)
		{
			CAPTURE(bone);
			CHECK(carriers.count(bone) == 1);
		}
		CHECK(used.count("thigh_l") == 1);
		CHECK(used.count("spine_03") == 1);
		float bodyDepth = 0.0f;
		const std::set<uint32_t> bodyVertices = verticesOf(*body);
		for (uint32_t v : bodyVertices)
			bodyDepth += mesh->Vertices[v].Position.z;
		bodyDepth /= static_cast<float>(bodyVertices.size());
		CHECK(cloakDepth < bodyDepth - 0.03f); // the figure faces +Z: the cloak hangs at the back

		// Its own material, near black; the hood has its own copy of the outfit's material (black, the clothes umber).
		CHECK(cloak->MaterialIndex != body->MaterialIndex);
		CHECK(hood->MaterialIndex != body->MaterialIndex);
		CHECK(mesh->Materials[cloak->MaterialIndex].Name == "M_Cloak");
	}

	TEST_CASE("Characters: cloaks move with the body in every clip, the legs through them only rarely (E4)")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the files are
		// Each file's cloak and the body under it in the look that wears it: the thief's outfit, the townsfolk's tunic.
		const std::vector<std::pair<std::string, std::vector<std::string>>> files = {
			{ "Models/Characters/Thief.glb", { "Ranger_Body", "Ranger_Legs", "Ranger_Body_Belt_1", "Ranger_Body_Belt_2" } },
			{ "Models/Characters/Male.glb", { "Peasant_Body", "Peasant_Legs" } },
			{ "Models/Characters/Female.glb", { "Peasant_Body", "Peasant_Legs" } },
		};
		for (const auto& [file, under] : files)
		{
			CAPTURE(file);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(file);
			REQUIRE(mesh);
			REQUIRE(mesh->IsSkinned());
			const std::vector<uint32_t> cloak = VerticesOf(*mesh, "Cloak");
			REQUIRE(!cloak.empty());
			float axis = 0.0f, top = -10.0f, hem = 10.0f;
			int count = 0;
			for (uint32_t v : VerticesOf(*mesh, under[0]))
				if (mesh->Vertices[v].Position.y > 1.0f && mesh->Vertices[v].Position.y < 1.4f)
				{
					axis += mesh->Vertices[v].Position.z;
					count++;
				}
			REQUIRE(count > 0);
			axis /= static_cast<float>(count);
			for (uint32_t v : cloak)
			{
				top = std::max(top, mesh->Vertices[v].Position.y);
				hem = std::min(hem, mesh->Vertices[v].Position.y);
			}
			CHECK(hem < 0.5f); // below the knees
			// The body it covers: within 70 degrees of the back (the figure faces +Z), from the shoulders to the hem.
			std::vector<uint32_t> body;
			for (const std::string& part : under)
				for (uint32_t v : VerticesOf(*mesh, part))
				{
					const glm::vec3 p = mesh->Vertices[v].Position;
					if (std::abs(glm::degrees(std::atan2(p.x, axis - p.z))) < 70.0f && p.y > hem + 0.05f && p.y < top - 0.15f)
						body.push_back(v);
				}
			REQUIRE(body.size() > 300);
			// Without cloth it cannot give way: where a knee or a calf swings back hard (a throw, a climb, a sprint) it
			// passes through the cloth for a moment; fewer than one sample in four hundred.
			const Clipping clipping = GarmentClipping(*mesh, "Cloak", body, axis);
			CAPTURE(clipping.Deepest);
			CAPTURE(clipping.Where);
			CHECK(clipping.Samples > body.size() * mesh->Animations.size() * 2);
			CHECK(clipping.Poking * 400 < clipping.Samples);
		}
	}

	TEST_CASE("Characters: the ponytails, the braid down the back and the tonsure; the tails lie on the back in every clip (E5)")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the files are
		const std::set<std::string> carriers = { "Head", "neck_01", "spine_01", "spine_02", "spine_03", "clavicle_l", "clavicle_r", "pelvis" };
		for (const auto& [file, part] : std::vector<std::pair<std::string, std::string>>{
				 { "Models/Characters/Female.glb", "Hair_Ponytail" },
				 { "Models/Characters/Female.glb", "Hair_Braid_Back" },
				 { "Models/Characters/Male.glb", "Hair_Ponytail" } })
		{
			CAPTURE(file);
			CAPTURE(part);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(file);
			REQUIRE(mesh);
			std::vector<uint32_t> tail = VerticesOf(*mesh, part);
			REQUIRE(tail.size() > 100);
			// Down the back (the figure faces +Z), moved only by the head, the neck and the spine (and the clavicles
			// under them): nothing follows the arms.
			float top = -10.0f, end = 10.0f, depth = 0.0f, body = 0.0f;
			for (uint32_t v : tail)
			{
				top = std::max(top, mesh->Vertices[v].Position.y);
				end = std::min(end, mesh->Vertices[v].Position.y);
				depth += mesh->Vertices[v].Position.z / static_cast<float>(tail.size());
				const SkinVertex& skin = mesh->SkinVertices[v];
				for (int k = 0; k < 4; k++)
					if (skin.Weights[k] > 0.01f)
					{
						const std::string& bone = mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[k]].Node].Name;
						CAPTURE(bone);
						CHECK(carriers.count(bone) == 1);
					}
			}
			const std::vector<uint32_t> tunic = VerticesOf(*mesh, "Peasant_Body");
			for (uint32_t v : tunic)
				body += mesh->Vertices[v].Position.z / static_cast<float>(tunic.size());
			CHECK(depth < body - 0.05f);
			CHECK(top - end > 0.25f);
			// Lying on the back of the tunic and of the ranger's jerkin in every clip: below the band where it is tied
			// (there it grows out of the hair), it sinks into them in fewer than one sample in forty, never by 2.5 cm.
			std::erase_if(tail, [&](uint32_t v) { return mesh->Vertices[v].Position.y > top - 0.08f; });
			for (const char* under : { "Peasant_Body", "Ranger_Body" })
			{
				CAPTURE(under);
				const Clipping sinking = SinkingInto(*mesh, tail, VerticesOf(*mesh, under));
				CAPTURE(sinking.Deepest);
				CAPTURE(sinking.Where);
				CHECK(sinking.Samples > 1000);
				CHECK(sinking.Poking * 40 < sinking.Samples);
				CHECK(sinking.Deepest > -0.025f);
			}
			// The hair dyed with the hair it grows from in every colouring; its band its own leather.
			bool dyed = false, band = false;
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == part)
				{
					const MaterialData& own = mesh->Materials[submesh.MaterialIndex];
					if (own.Name == "M_Hair_Band")
						band = true;
					else
					{
						CHECK(own.Name.starts_with("MI_Hair"));
						dyed = mesh->MaterialOf(submesh, 0) != submesh.MaterialIndex;
					}
				}
			CHECK(dyed);
			CHECK(band);
		}

		// The tonsure: the short crop with its crown shaved, a round patch, the rest of it kept.
		const std::shared_ptr<const MeshData> male = AssetManager::GetMesh("Models/Characters/Male.glb");
		REQUIRE(male);
		const std::vector<uint32_t> crop = VerticesOf(*male, "Hair_Buzzed");
		const std::vector<uint32_t> tonsure = VerticesOf(*male, "Hair_Tonsure");
		REQUIRE(!crop.empty());
		REQUIRE(tonsure.size() * 10 > crop.size() * 6);
		float top = -10.0f;
		for (uint32_t v : crop)
			top = std::max(top, male->Vertices[v].Position.y);
		auto kept = [&](uint32_t v)
		{
			for (uint32_t w : tonsure)
				if (glm::distance(male->Vertices[w].Position, male->Vertices[v].Position) < 1e-4f)
					return true;
			return false;
		};
		// What is shaved: a patch on top of the head, at least 6 cm across; the ring round it, lower down, all kept.
		float left = 1.0f, right = -1.0f, lowest = 10.0f;
		int sides = 0, sidesKept = 0;
		for (uint32_t v : crop)
		{
			const glm::vec3 p = male->Vertices[v].Position;
			if (!kept(v))
			{
				left = std::min(left, p.x);
				right = std::max(right, p.x);
				lowest = std::min(lowest, p.y);
			}
			else if (p.y < top - 0.07f)
				sidesKept++;
			if (p.y < top - 0.07f)
				sides++;
		}
		REQUIRE(sides > 0);
		CHECK(right - left > 0.06f);
		CHECK(lowest > top - 0.06f);
		CHECK(sidesKept == sides);
	}

	TEST_CASE("Characters: the maid wears the green dress over the cream one, a belt, a braid and bare hands; townswomen keep the tunic and gloves")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Female.glb");
		REQUIRE(mesh);
		REQUIRE(mesh->IsSkinned());
		auto submeshesOf = [&](const std::string& node)
		{
			std::vector<const Submesh*> found;
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == node)
					found.push_back(&submesh);
			return found;
		};
		auto verticesOf = [&](const std::string& node)
		{
			std::set<uint32_t> vertices;
			for (const Submesh* submesh : submeshesOf(node))
				vertices.insert(mesh->Indices.begin() + submesh->IndexOffset, mesh->Indices.begin() + submesh->IndexOffset + submesh->IndexCount);
			return vertices;
		};
		auto bonesOf = [&](const std::string& node, float atLeast)
		{
			std::set<std::string> bones;
			for (uint32_t v : verticesOf(node))
			{
				const SkinVertex& skin = mesh->SkinVertices[v];
				for (int i = 0; i < 4; i++)
					if (skin.Weights[i] > atLeast)
						bones.insert(mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[i]].Node].Name);
			}
			return bones;
		};
		struct Extent
		{
			float Low = 10.0f, High = -10.0f, Back = 10.0f, Front = -10.0f, Side = 0.0f;
		};
		auto extentOf = [&](const std::string& node)
		{
			Extent extent;
			for (uint32_t v : verticesOf(node))
			{
				const glm::vec3& p = mesh->Vertices[v].Position;
				extent.Low = std::min(extent.Low, p.y);
				extent.High = std::max(extent.High, p.y);
				extent.Back = std::min(extent.Back, p.z);
				extent.Front = std::max(extent.Front, p.z);
				extent.Side = std::max(extent.Side, std::abs(p.x));
			}
			return extent;
		};
		auto materialsOf = [&](const std::string& node)
		{
			std::set<std::string> names;
			for (const Submesh* submesh : submeshesOf(node))
				names.insert(mesh->Materials[submesh->MaterialIndex].Name);
			return names;
		};
		for (const char* part : { "Dress_Bodice", "Dress_Sleeves", "Dress_Skin", "Dress_Overskirt", "Dress_Underskirt", "Dress_Belt", "Hair_Braid", "Hands",
				 "Peasant_Gloves", "Peasant_Shafts", "Peasant_Arms", "Face" })
		{
			CAPTURE(part);
			REQUIRE(!submeshesOf(part).empty());
		}

		// The skirts: the cream one to the ankles, the green one over it to mid-calf, both round the front and the back,
		// moved by the pelvis and the thighs only.
		const Extent under = extentOf("Dress_Underskirt"), over = extentOf("Dress_Overskirt");
		CHECK(under.Low > 0.0f); // in the rest pose: the idle's 7 cm less what the thighs carry
		CHECK(under.Low < 0.12f);
		CHECK(over.Low > 0.25f);
		CHECK(over.Low < 0.45f);
		CHECK(over.High > 0.95f);
		CHECK(under.Front > 0.12f);      // the figure faces +Z: round the front and the back alike
		CHECK(under.Back < -0.12f);
		for (const char* part : { "Dress_Underskirt", "Dress_Overskirt" })
			for (const std::string& bone : bonesOf(part, 0.0f))
			{
				CAPTURE(part);
				CAPTURE(bone);
				CHECK((bone == "pelvis" || bone == "thigh_l" || bone == "thigh_r"));
			}
		CHECK(materialsOf("Dress_Overskirt") == std::set<std::string>{ "M_Dress_Green" });
		CHECK(materialsOf("Dress_Underskirt") == std::set<std::string>{ "M_Dress_Cream" });

		// The fitted parts follow the body's skeleton: the bodice (green, its V neck banded) with short sleeves to above
		// the elbows, the long cream sleeves to the wrists; the skin in the V neck is the face's.
		CHECK(materialsOf("Dress_Bodice") == std::set<std::string>{ "M_Dress_Green", "M_Dress_Trim" });
		CHECK(materialsOf("Dress_Sleeves") == std::set<std::string>{ "M_Dress_Cream" });
		CHECK(materialsOf("Dress_Skin") == materialsOf("Face"));
		const Extent bodice = extentOf("Dress_Bodice"), sleeves = extentOf("Dress_Sleeves");
		CHECK(bodice.Side > 0.25f); // the short sleeves (the rest pose holds the arms out along X)
		CHECK(bodice.Side < 0.32f);
		CHECK(sleeves.Side > 0.6f); // to the wrists
		CHECK(bonesOf("Dress_Bodice", 0.5f).count("spine_03") == 1);
		CHECK(bonesOf("Dress_Bodice", 0.5f).count("lowerarm_l") == 0);
		CHECK(bonesOf("Dress_Sleeves", 0.5f).count("lowerarm_l") == 1);

		// The belt at the waist, its ends hanging to the knees; the braid from the head down onto the chest.
		const Extent belt = extentOf("Dress_Belt"), braid = extentOf("Hair_Braid");
		CHECK(belt.High > 1.0f);
		CHECK(belt.High < 1.15f);
		CHECK(belt.Low < 0.65f);
		CHECK(braid.High > 1.6f);
		CHECK(braid.Low < 1.3f);
		CHECK(bonesOf("Hair_Braid", 0.5f).count("Head") == 1);
		CHECK(bonesOf("Hair_Braid", 0.5f).count("spine_03") == 1);

		// Bare hands: the body's, out at the ends of the arms; the sleeves of the peasant's tunic hold no hand.
		CHECK(extentOf("Hands").Side > 0.7f);
		CHECK(materialsOf("Hands") == materialsOf("Face"));
		CHECK(bonesOf("Hands", 0.5f).count("index_01_r") == 1);
		CHECK(bonesOf("Peasant_Arms", 0.5f).count("hand_l") == 0);
		CHECK(bonesOf("Peasant_Gloves", 0.5f).count("hand_l") == 1);

		// In the mission the maid wears the dress, shoes, stockings under it and the braid; the woman at the tavern the tunic, gloves and
		// boots, no dress.
		Level mission("Scenes/Mission1.pscene");
		auto hiddenOf = [&](const char* name)
		{
			std::set<std::string> hidden;
			for (Entity child : mission.Entity(name).GetChildren())
				if (child.GetName() == "Model")
					for (const std::string& node : child.GetComponent<MeshComponent>().HiddenNodes)
						hidden.insert(node);
			return hidden;
		};
		const std::set<std::string> maid = hiddenOf("Maid");
		for (const char* worn : { "Dress_Bodice", "Dress_Sleeves", "Dress_Skin", "Dress_Overskirt", "Dress_Underskirt", "Dress_Belt", "Hair_Braid", "Hands", "Peasant_Feet", "Peasant_Legs" })
			CHECK_MESSAGE(maid.count(worn) == 0, "the maid wears ", worn);
		for (const char* off : { "Peasant_Body", "Peasant_Arms", "Peasant_Gloves", "Peasant_Shafts" })
			CHECK_MESSAGE(maid.count(off) == 1, "the maid does not wear ", off);
		const std::set<std::string> townswoman = hiddenOf("Patron2");
		for (const char* worn : { "Peasant_Body", "Peasant_Arms", "Peasant_Gloves", "Peasant_Legs", "Peasant_Shafts" })
			CHECK_MESSAGE(townswoman.count(worn) == 0, "the townswoman wears ", worn);
		for (const char* off : { "Dress_Bodice", "Dress_Overskirt", "Hands", "Hair_Braid" })
			CHECK_MESSAGE(townswoman.count(off) == 1, "the townswoman does not wear ", off);
	}

	TEST_CASE("Characters: the woman in white wears a loose blouse, a long black skirt under a sash and long wavy hair")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Female.glb");
		REQUIRE(mesh);
		REQUIRE(mesh->IsSkinned());
		auto submeshesOf = [&](const std::string& node)
		{
			std::vector<const Submesh*> found;
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == node)
					found.push_back(&submesh);
			return found;
		};
		auto verticesOf = [&](const std::string& node)
		{
			std::set<uint32_t> vertices;
			for (const Submesh* submesh : submeshesOf(node))
				vertices.insert(mesh->Indices.begin() + submesh->IndexOffset, mesh->Indices.begin() + submesh->IndexOffset + submesh->IndexCount);
			return vertices;
		};
		auto bonesOf = [&](const std::string& node, float atLeast)
		{
			std::set<std::string> bones;
			for (uint32_t v : verticesOf(node))
			{
				const SkinVertex& skin = mesh->SkinVertices[v];
				for (int i = 0; i < 4; i++)
					if (skin.Weights[i] > atLeast)
						bones.insert(mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[i]].Node].Name);
			}
			return bones;
		};
		struct Extent
		{
			float Low = 10.0f, High = -10.0f, Back = 10.0f, Front = -10.0f, Side = 0.0f;
		};
		auto extentOf = [&](const std::string& node)
		{
			Extent extent;
			for (uint32_t v : verticesOf(node))
			{
				const glm::vec3& p = mesh->Vertices[v].Position;
				extent.Low = std::min(extent.Low, p.y);
				extent.High = std::max(extent.High, p.y);
				extent.Back = std::min(extent.Back, p.z);
				extent.Front = std::max(extent.Front, p.z);
				extent.Side = std::max(extent.Side, std::abs(p.x));
			}
			return extent;
		};
		auto materialsOf = [&](const std::string& node)
		{
			std::set<std::string> names;
			for (const Submesh* submesh : submeshesOf(node))
				names.insert(mesh->Materials[submesh->MaterialIndex].Name);
			return names;
		};
		for (const char* part : { "Blouse_Body", "Blouse_Sleeves", "Blouse_Skirt", "Blouse_Sash", "Hair_Loose", "Hair_Loose_Back" })
		{
			CAPTURE(part);
			REQUIRE(!submeshesOf(part).empty());
		}

		// The blouse: the body's surface from the hips to a round neck and the full sleeves to the wrists, white.
		CHECK(materialsOf("Blouse_Body") == std::set<std::string>{ "M_Blouse_White" });
		CHECK(materialsOf("Blouse_Sleeves") == std::set<std::string>{ "M_Blouse_White" });
		const Extent top = extentOf("Blouse_Body"), sleeves = extentOf("Blouse_Sleeves");
		CHECK(top.High < 1.5f);  // a round neck, the neck bare
		CHECK(top.Low < 0.95f);  // tucked into the skirt
		CHECK(top.Side < 0.16f); // the sleeves are their own part
		CHECK(sleeves.Side > 0.6f);
		CHECK(bonesOf("Blouse_Sleeves", 0.5f).count("lowerarm_l") == 1);

		// The skirt to the ankles round the front and back, the sash over its top; both moved by the pelvis and thighs.
		const Extent skirt = extentOf("Blouse_Skirt"), sash = extentOf("Blouse_Sash");
		CHECK(skirt.Low < 0.12f);
		CHECK(skirt.High > 1.0f);
		CHECK(skirt.Front > 0.12f);
		CHECK(skirt.Back < -0.12f);
		CHECK(sash.High > skirt.High);
		CHECK(sash.Low > 0.9f);
		for (const char* part : { "Blouse_Skirt", "Blouse_Sash" })
			for (const std::string& bone : bonesOf(part, 0.0f))
			{
				CAPTURE(part);
				CAPTURE(bone);
				CHECK((bone == "pelvis" || bone == "thigh_l" || bone == "thigh_r"));
			}
		CHECK(materialsOf("Blouse_Skirt") == std::set<std::string>{ "M_Blouse_Skirt" });
		CHECK(materialsOf("Blouse_Sash") == std::set<std::string>{ "M_Blouse_Sash" });

		// The hair: the pack's long hair in her own colour, and the waves from under it down the back (behind her: -Z).
		CHECK(materialsOf("Hair_Loose") == std::set<std::string>{ "M_Hair_Loose" });
		CHECK(materialsOf("Hair_Loose_Back") == std::set<std::string>{ "M_Hair_Loose" });
		const Extent back = extentOf("Hair_Loose_Back");
		CHECK(back.Low < 1.2f);
		CHECK(back.High > 1.6f);
		CHECK(back.Back < -0.12f);
		CHECK(bonesOf("Hair_Loose_Back", 0.5f).count("Head") == 1);
		CHECK(bonesOf("Hair_Loose_Back", 0.5f).count("spine_03") == 1);

		// In the character lab she wears the blouse, the skirt, the long hair, bare hands, stockings and shoes.
		std::set<std::string> hidden;
		for (Entity child : lab.Entity("Fig_Woman").GetChildren())
			if (child.GetName() == "Model")
				for (const std::string& node : child.GetComponent<MeshComponent>().HiddenNodes)
					hidden.insert(node);
		for (const char* worn : { "Blouse_Body", "Blouse_Sleeves", "Blouse_Skirt", "Blouse_Sash", "Hair_Loose", "Hair_Loose_Back", "Hands", "Peasant_Feet", "Peasant_Legs", "Dress_Skin" })
			CHECK_MESSAGE(hidden.count(worn) == 0, "she wears ", worn);
		for (const char* off : { "Peasant_Body", "Peasant_Gloves", "Dress_Bodice", "Dress_Overskirt", "Hair_Long", "Hair_Braid" })
			CHECK_MESSAGE(hidden.count(off) == 1, "she does not wear ", off);
	}

	TEST_CASE("Characters: the felt hat, the cap and the watch's kettle helmet sit on the head bone above the eyes, the hair trimmed under them")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the files are
		const std::vector<std::pair<std::string, std::vector<std::string>>> files = {
			{ "Male.glb", { "Hat_Felt", "Hat_Cap", "Helmet_Kettle" } }, { "Female.glb", { "Hat_Felt", "Hat_Cap" } } };
		const std::map<std::string, std::vector<std::string>> trimmed = {
			{ "Male.glb", { "Hair_Under_SimpleParted", "Hair_Under_Buzzed" } }, { "Female.glb", { "Hair_Under_Long", "Hair_Under_BuzzedFemale" } } };
		for (const auto& [file, hats] : files)
		{
			CAPTURE(file);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/" + file);
			REQUIRE(mesh);
			REQUIRE(mesh->IsSkinned());
			auto verticesOf = [&](const std::string& node)
			{
				std::set<uint32_t> vertices;
				for (const Submesh& submesh : mesh->Submeshes)
					if (submesh.Node == node)
						vertices.insert(mesh->Indices.begin() + submesh.IndexOffset, mesh->Indices.begin() + submesh.IndexOffset + submesh.IndexCount);
				return vertices;
			};
			auto heights = [&](const std::string& node)
			{
				float low = 10.0f, high = -10.0f;
				for (uint32_t v : verticesOf(node))
				{
					low = std::min(low, mesh->Vertices[v].Position.y);
					high = std::max(high, mesh->Vertices[v].Position.y);
				}
				return std::pair{ low, high };
			};
			const auto [eyesLow, eyesHigh] = heights("Eyes");
			REQUIRE(eyesHigh > eyesLow);
			const auto [faceLow, faceHigh] = heights("Face");
			float lowestHat = 10.0f;
			for (const std::string& hat : hats)
			{
				CAPTURE(hat);
				REQUIRE(!verticesOf(hat).empty());
				// Rigid on the head: every vertex follows the head bone and nothing else.
				std::set<std::string> bones;
				for (uint32_t v : verticesOf(hat))
				{
					const SkinVertex& skin = mesh->SkinVertices[v];
					for (int i = 0; i < 4; i++)
						if (skin.Weights[i] > 0.0f)
							bones.insert(mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[i]].Node].Name);
				}
				CHECK(bones == std::set<std::string>{ "Head" });
				// Above the eyes (the brims' edges too), over the top of the head, at most 13 cm above it.
				const auto [low, high] = heights(hat);
				CHECK(low > eyesHigh); // the helmet's brim, sloping down, ends 6 cm in front just above them: it shades the eyes
				CHECK(high > faceHigh + 0.02f);
				CHECK(high < faceHigh + 0.13f);
				lowestHat = std::min(lowestHat, low);
			}
			// The hair under them ends a little above every hat's rim, inside it, and goes on below (it shows under the brim).
			for (const std::string& hair : trimmed.at(file))
			{
				CAPTURE(hair);
				const auto [low, high] = heights(hair);
				CHECK(high > lowestHat + 0.02f);
				CHECK(high < eyesHigh + 0.085f);
				CHECK(low < eyesLow);
			}
		}

		// Who wears them: the watch's helmet over the watchman's trimmed hair, the cook's cap, the felt hat on a townsman.
		const std::string looks = "local W = require('Scripts/AI/Wardrobe')['Male.glb'].looks; "
								  "local function wears(look, part) for _, p in ipairs(W[look]) do if p == part then return true end end return false end; ";
		CHECK(lab.Lua(looks + "return wears('watchman', 'Helmet_Kettle') and wears('watchman', 'Hair_Under_SimpleParted') and not wears('watchman', 'Hair_SimpleParted')") == "true");
		CHECK(lab.Lua(looks + "return wears('cook', 'Hat_Cap') and wears('cook', 'Hair_Under_Buzzed') and not wears('cook', 'Hair_Buzzed')") == "true");
		CHECK(lab.Lua(looks + "return wears('townsman, felt hat', 'Hat_Felt') and wears('watchman, bare-headed', 'Hair_SimpleParted')") == "true");
	}

	TEST_CASE("Characters: the watch's gambeson and breastplate stay outside the livery in every clip (E3)")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Male.glb");
		REQUIRE(mesh);
		REQUIRE(mesh->IsSkinned());
		auto verticesOf = [&](const std::string& node)
		{
			std::set<uint32_t> vertices;
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == node)
					vertices.insert(mesh->Indices.begin() + submesh.IndexOffset, mesh->Indices.begin() + submesh.IndexOffset + submesh.IndexCount);
			return std::vector<uint32_t>(vertices.begin(), vertices.end());
		};
		const std::vector<uint32_t> body = verticesOf("Ranger_Body");
		std::vector<uint32_t> livery = body;
		const std::vector<uint32_t> sleeves = verticesOf("Ranger_Arms");
		REQUIRE(!livery.empty());
		livery.insert(livery.end(), sleeves.begin(), sleeves.end());
		auto pose = [&](const std::string& clip, float time) {
			AnimatorComponent animator;
			animator.Clip = clip;
			animator.RuntimeClip = clip;
			animator.RuntimeTime = time;
			std::vector<glm::mat4> skin;
			AnimationSystem::EvaluateSkinMatrices(*mesh, &animator, skin);
			return skin;
		};
		auto posed = [&](uint32_t v, const std::vector<glm::mat4>& skin) { return Animation::SkinVertexCPU(mesh->Vertices[v], mesh->SkinVertices[v], skin); };
		REQUIRE(mesh->Animations.size() >= 30);
		std::vector<std::pair<std::string, float>> poses; // every clip at its start, a third and two thirds through
		for (const AnimationClip& clip : mesh->Animations)
			for (float at : { 0.0f, 0.33f, 0.66f })
				poses.emplace_back(clip.Name, clip.Duration * at);

		// The gambeson is the livery pushed out (it takes the tunic's place): each of its vertices (every third) stays
		// outside the livery's vertex it was pushed out of (skinned as it is, nearest it, under it along its normal) in
		// every clip: it moves as the body does.
		const std::vector<uint32_t> gambeson = verticesOf("Armour_Gambeson");
		REQUIRE(!gambeson.empty());
		std::vector<std::pair<uint32_t, uint32_t>> pairs;
		for (size_t i = 0; i < gambeson.size(); i += 3)
		{
			const uint32_t a = gambeson[i];
			const SkinVertex& skin = mesh->SkinVertices[a];
			uint32_t nearest = UINT32_MAX;
			float best = 1e9f;
			for (uint32_t b : livery)
			{
				const SkinVertex& other = mesh->SkinVertices[b];
				bool same = true;
				for (int k = 0; k < 4; k++)
					same = same && other.Joints[k] == skin.Joints[k] && std::abs(other.Weights[k] - skin.Weights[k]) < 1e-3f;
				const glm::vec3 offset = mesh->Vertices[a].Position - mesh->Vertices[b].Position;
				const float d = glm::length(offset);
				if (same && d < best && glm::dot(offset, glm::normalize(mesh->Vertices[b].Normal)) > 0.7f * d)
				{
					best = d;
					nearest = b;
				}
			}
			if (nearest != UINT32_MAX && best < 0.03f)
				pairs.emplace_back(a, nearest);
		}
		CHECK(pairs.size() * 3 > gambeson.size() * 9 / 10);
		float outside = 1.0f;
		for (const auto& [clip, time] : poses)
		{
			const std::vector<glm::mat4> skin = pose(clip, time);
			for (const auto& [a, b] : pairs)
			{
				const Vertex under = posed(b, skin);
				outside = std::min(outside, glm::dot(posed(a, skin).Position - under.Position, glm::normalize(under.Normal)));
			}
		}
		CHECK(outside > -0.001f);

		// The breastplate twists with the spine: the torso under it (the tunic's vertices on the spine and the pelvis alone,
		// below the arms) stays inside its inner sheet (2 mm of slack) in every clip.
		const std::vector<uint32_t> plate = verticesOf("Armour_Breastplate");
		REQUIRE(!plate.empty());
		float low = 10.0f, front = -10.0f, back = 10.0f;
		for (uint32_t v : plate)
		{
			low = std::min(low, mesh->Vertices[v].Position.y);
			front = std::max(front, mesh->Vertices[v].Position.z);
			back = std::min(back, mesh->Vertices[v].Position.z);
		}
		const float axis = (front + back) / 2.0f; // the torso's vertical axis at x = 0, z = axis (the model faces +Z)
		std::vector<uint32_t> inner, torso;
		for (uint32_t v : plate)
		{
			const Vertex& vertex = mesh->Vertices[v];
			if (vertex.Normal.x * vertex.Position.x + vertex.Normal.z * (vertex.Position.z - axis) < 0.0f)
				inner.push_back(v);
		}
		for (uint32_t v : body)
		{
			const float y = mesh->Vertices[v].Position.y;
			const SkinVertex& skin = mesh->SkinVertices[v];
			float spine = 0.0f;
			for (int k = 0; k < 4; k++)
			{
				const std::string& bone = mesh->Skeleton.Nodes[mesh->Joints[skin.Joints[k]].Node].Name;
				if (bone.starts_with("spine") || bone == "pelvis")
					spine += skin.Weights[k];
			}
			if (spine > 0.95f && y > low + 0.03f && y < 1.29f)
				torso.push_back(v);
		}
		REQUIRE(inner.size() > 100);
		REQUIRE(torso.size() > 100);
		float deepest = 1.0f;
		std::string where;
		size_t samples = 0, poking = 0;
		for (const auto& [clip, time] : poses)
		{
			const std::vector<glm::mat4> skin = pose(clip, time);
			std::vector<Vertex> sheet;
			for (uint32_t v : inner)
				sheet.push_back(posed(v, skin));
			for (uint32_t v : torso)
			{
				const glm::vec3 point = posed(v, skin).Position;
				const Vertex* nearest = &sheet[0];
				float best = 1e9f;
				for (const Vertex& s : sheet)
				{
					const float d = glm::dot(point - s.Position, point - s.Position);
					if (d < best)
					{
						best = d;
						nearest = &s;
					}
				}
				const float inside = glm::dot(point - nearest->Position, glm::normalize(nearest->Normal));
				samples++;
				poking += inside < -0.002f;
				if (inside < deepest)
				{
					deepest = inside;
					where = clip;
				}
			}
		}
		// Bent double in the sword's cut (and a throw's wind-up) the chest folds into itself: a handful of its vertices
		// (fewer than one sample in a thousand) reach under the plate's inner sheet for a moment, never by more than 2 cm.
		CAPTURE(where);
		CHECK(poking * 1000 < samples);
		CHECK(deepest > -0.02f);
		// The watchmen wear the gambeson in place of the tunic; the sergeant the breastplate over it.
		const std::string looks = "local W = require('Scripts/AI/Wardrobe')['Male.glb'].looks; "
								  "local function wears(look, part) for _, p in ipairs(W[look]) do if p == part then return true end end return false end; ";
		CHECK(lab.Lua(looks + "return wears('watchman', 'Armour_Gambeson') and not wears('watchman', 'Ranger_Body') and not wears('watchman', 'Armour_Breastplate')") == "true");
		CHECK(lab.Lua(looks + "return wears('sergeant', 'Armour_Breastplate') and wears('sergeant', 'Ranger_Body') and not wears('sergeant', 'Armour_Gambeson')") == "true");
		CHECK(lab.Lua(looks + "return wears('watchman, no gambeson', 'Ranger_Body') and not wears('watchman, no gambeson', 'Armour_Gambeson')") == "true");
	}

	TEST_CASE("Characters: the forest witch's hood closes over her head and leaves her face open, her skirts reach the ground, her staff's lantern glows")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Witch.glb");
		REQUIRE(mesh);
		REQUIRE(mesh->IsSkinned());
		auto verticesOf = [&](const std::string& node)
		{
			std::set<uint32_t> vertices;
			for (const Submesh& submesh : mesh->Submeshes)
				if (submesh.Node == node)
					vertices.insert(mesh->Indices.begin() + submesh.IndexOffset, mesh->Indices.begin() + submesh.IndexOffset + submesh.IndexCount);
			return vertices;
		};
		auto bounds = [&](const std::string& node)
		{
			glm::vec3 low(10.0f), high(-10.0f);
			for (uint32_t v : verticesOf(node))
			{
				low = glm::min(low, mesh->Vertices[v].Position);
				high = glm::max(high, mesh->Vertices[v].Position);
			}
			return std::pair{ low, high };
		};
		for (const char* part : { "Witch_Dress", "Witch_Sleeves", "Witch_Cuffs", "Witch_Skirt", "Witch_Overskirt", "Witch_Cord", "Witch_Shawl",
				 "Witch_Hood", "Witch_Scarf", "Hair_Long", "Hands" })
			CHECK_MESSAGE(!verticesOf(part).empty(), part);
		const auto [eyesLow, eyesHigh] = bounds("Eyes");
		const auto [faceLow, faceHigh] = bounds("Face");
		const auto [hairLow, hairHigh] = bounds("Hair_Long");
		// The hood: over the crown and the hair, down onto the shoulders as a short cape.
		const auto [hoodLow, hoodHigh] = bounds("Witch_Hood");
		CHECK(hoodHigh.y > std::max(faceHigh.y, hairHigh.y));
		CHECK(hoodHigh.y < std::max(faceHigh.y, hairHigh.y) + 0.09f); // deep, loose over the hair
		CHECK(hoodLow.y < eyesLow.y - 0.2f);
		// Open in front: nothing of it before the face from the brows to the mouth (the model faces +Z).
		int veiling = 0;
		for (uint32_t v : verticesOf("Witch_Hood"))
		{
			const glm::vec3& p = mesh->Vertices[v].Position;
			veiling += std::abs(p.x) < 0.035f && p.y > eyesLow.y - 0.07f && p.y < eyesHigh.y + 0.02f && p.z > eyesLow.z - 0.02f;
		}
		CHECK(veiling == 0);
		// The skirt to the ground, the ragged overskirt over it to below the knees, the scarf round the neck under the eyes.
		CHECK(bounds("Witch_Skirt").first.y < 0.08f);
		const auto [overLow, overHigh] = bounds("Witch_Overskirt");
		CHECK(overLow.y > 0.25f);
		CHECK(overLow.y < 0.45f);
		const auto [scarfLow, scarfHigh] = bounds("Witch_Scarf");
		CHECK(scarfLow.y > 1.15f);
		CHECK(scarfHigh.y < eyesLow.y - 0.05f);

		// In the cast (the lab's second row): her own face, her staff in the right hand, its lantern lit above her head.
		CHECK(lab.Lua("local f = require('Scripts/AI/Faces').crone; return f ~= nil and f.Cheeks_Hollow > 0 and f.Nose_Big > 0") == "true");
		CHECK(lab.Lua(R"(
			for _, c in ipairs(require('Scripts/AI/Cast')) do
				if c.id == 'witch' then return c.file .. ' ' .. c.face .. ' ' .. table.concat(c.kit, ',') end
			end
			return 'missing')") == "\"Witch.glb crone staff (right hand)\"");
		Entity staff, light;
		lab.SceneInstance.GetRegistry().view<MeshComponent>().each([&](entt::entity handle, const MeshComponent& component)
			{
				Entity entity(handle, &lab.SceneInstance);
				const Entity model = entity.GetParent();
				if (component.Mesh == "Models/Props/staff/staff_witch.glb" && model && model.GetParent() && model.GetParent().GetName() == "Cast_witch")
					staff = entity;
			});
		REQUIRE(staff);
		for (Entity child : staff.GetChildren())
			if (child.HasComponent<PointLightComponent>())
				light = child;
		REQUIRE(light);
		CHECK(light.GetComponent<PointLightComponent>().Intensity > 0.0f);
		CHECK(staff.GetComponent<BoneAttachmentComponent>().Bone == "middle_01_r");
		CHECK_FALSE(staff.GetComponent<BoneAttachmentComponent>().FollowRotation); // upright, whatever the hand does
	}

	TEST_CASE("Characters: guards weigh the thief's clothes as drawn (his model's mean albedo), in every level he plays")
	{
		Level lab("Scenes/CharacterLab.pscene"); // the demo project, where the file is
		const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh("Models/Characters/Thief.glb");
		REQUIRE(mesh);
		const float dressed = mesh->MeanAlbedo({}, -1).value_or(-1.0f);
		const float cloakOff = mesh->MeanAlbedo({ "Cloak" }, -1).value_or(-1.0f);
		MESSAGE("the thief's mean albedo: " << dressed << " in his cloak, " << cloakOff << " without it (was a fixed 0.25)");
		CHECK(dressed > 0.025f); // black wool's real albedo (about 0.03), not darker than coal
		CHECK(dressed < 0.06f);  // far darker than the old mid-grey 0.25
		CHECK(cloakOff > 0.0f);
		CHECK(cloakOff != dressed); // what he wears counts

		for (const char* path : { "Scenes/Stealth.pscene", "Scenes/Mission1.pscene", "Scenes/Cloister.pscene", "Scenes/CharacterLab.pscene" })
		{
			CAPTURE(path);
			Level level(path);
			Entity player = level.Entity("Player");
			REQUIRE(player);
			const auto& target = player.GetComponent<PerceptionTargetComponent>();
			CHECK(target.ReflectanceFromModel);
			CHECK(Test::Near(level.SceneInstance.GetPerceptionSystem()->VisionReflectance(player), dressed, 1e-4f));
			CHECK(target.Reflectance == 0.25f); // the light gem's reference stays
		}
	}

	TEST_CASE("Characters: every file carries the face shapes, which move the head and nothing below the neck; every cast face exists")
	{
		Level lab("Scenes/CharacterLab.pscene");
		const std::vector<std::string> faceShapes = { "Jaw_Wide", "Chin_Strong", "Nose_Big", "Brow_Heavy", "Cheeks_Full", "Cheeks_Hollow",
			"Head_Wide", "Head_Narrow", "Face_Long" };
		// Every file also carries the body's shape (Body_Stout: the barmaid), the import adds it to all four.
		const std::set<std::string> stoutFiles = { "Models/Characters/Male.glb", "Models/Characters/Female.glb",
			"Models/Characters/Thief.glb", "Models/Characters/Witch.glb" };
		for (const char* file : { "Models/Characters/Male.glb", "Models/Characters/Thief.glb", "Models/Characters/Female.glb",
				 "Models/Characters/Witch.glb" })
		{
			CAPTURE(file);
			const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(file);
			REQUIRE(mesh);
			REQUIRE(mesh->Morphs.size() == faceShapes.size() + (stoutFiles.contains(file) ? 1 : 0));
			if (stoutFiles.contains(file))
			{
				// The body swells by centimetres, the belly most; the head does not move (the face's shapes do that).
				const int index = mesh->FindMorph("Body_Stout");
				REQUIRE(index >= 0);
				const MorphTarget& stout = mesh->Morphs[static_cast<size_t>(index)];
				float largest = 0.0f, head = 0.0f;
				for (size_t i = 0; i < stout.Vertices.size(); i++)
				{
					const float moved = glm::length(stout.PositionOffsets[i]);
					largest = std::max(largest, moved);
					if (mesh->Vertices[stout.Vertices[i]].Position.y > 1.65f) // above the collars (the neck swells a little)
						head = std::max(head, moved);
				}
				CHECK(largest > 0.06f);
				CHECK(largest < 0.3f);
				CHECK(head < 0.01f);
			}
			for (const std::string& name : faceShapes)
			{
				CAPTURE(name);
				const int index = mesh->FindMorph(name);
				REQUIRE(index >= 0);
				const MorphTarget& shape = mesh->Morphs[static_cast<size_t>(index)];
				float largest = 0.0f, lowest = 10.0f;
				for (size_t i = 0; i < shape.Vertices.size(); i++)
				{
					const float moved = glm::length(shape.PositionOffsets[i]);
					largest = std::max(largest, moved);
					// The shapes carry their normals too: a vertex whose normal alone changes does not move.
					if (moved > 1e-4f)
						lowest = std::min(lowest, mesh->Vertices[shape.Vertices[i]].Position.y);
				}
				CHECK(largest > 0.004f);  // visible: millimetres, not microns
				CHECK(largest < 0.03f);   // a face, not a new head
				CHECK(lowest > 1.45f);    // the neck at most (the head is 1.54-1.81 m; the woman's collar 1.49 m)
			}
		}
		// The faces Scripts/AI/Faces.lua lists use only these shapes.
		CHECK(lab.Lua(R"(
			local known = {}
			for _, name in ipairs({ 'Jaw_Wide', 'Chin_Strong', 'Nose_Big', 'Brow_Heavy', 'Cheeks_Full', 'Cheeks_Hollow', 'Head_Wide', 'Head_Narrow', 'Face_Long', 'Body_Stout' }) do known[name] = true end
			local ok, count = true, 0
			for _, face in pairs(require('Scripts/AI/Faces')) do
				count = count + 1
				for shape in pairs(face) do ok = ok and known[shape] == true end
			end
			return ok and count >= 5)") == "true");
		// Every character in the levels shows shapes its file has, and the guards do not all look alike; the mission has
		// women (the maid, a woman at the tavern).
		for (const char* path : { "Scenes/Stealth.pscene", "Scenes/Mission1.pscene" })
		{
			Level level(path);
			std::set<std::string> faces;
			int women = 0;
			auto view = level.SceneInstance.GetAllEntitiesWith<MeshComponent>();
			for (entt::entity handle : view)
			{
				const MeshComponent& component = view.get<MeshComponent>(handle);
				if (!component.Mesh.starts_with("Models/Characters/"))
					continue;
				const std::shared_ptr<const MeshData> mesh = AssetManager::GetMesh(component.Mesh);
				REQUIRE(mesh);
				women += component.Mesh == "Models/Characters/Female.glb";
				std::string face;
				for (const MeshShape& shape : component.Shapes)
				{
					CHECK_MESSAGE(mesh->FindMorph(shape.Name) >= 0, path, ": ", shape.Name);
					face += shape.Name + std::to_string(shape.Weight);
				}
				faces.insert(face);
			}
			CHECK_MESSAGE(faces.size() >= 3, path, " has ", faces.size(), " different faces");
			if (std::string_view(path) == "Scenes/Mission1.pscene")
				CHECK(women == 2);
		}
	}

	TEST_CASE("CharacterLab: Male.glb's and Female.glb's colourings recolour the clothes and the hair, never the face; the panel sets them")
	{
		Level lab("Scenes/CharacterLab.pscene");
		lab.Run(0.2f);
		for (const char* file : { "Models/Characters/Male.glb", "Models/Characters/Female.glb" })
		{
			CAPTURE(file);
			const std::shared_ptr<const MeshData> male = AssetManager::GetMesh(file);
			REQUIRE(male);
			REQUIRE(male->Variants == std::vector<std::string>{ "Red", "Green", "Grey" });
			for (int variant = 0; variant < static_cast<int>(male->Variants.size()); variant++)
			{
				CAPTURE(male->Variants[static_cast<size_t>(variant)]);
				for (const Submesh& submesh : male->Submeshes)
				{
					CAPTURE(submesh.Node);
					const MaterialData& own = male->Materials[submesh.MaterialIndex];
					const MaterialData& shown = male->Materials[male->MaterialOf(submesh, variant)];
					const bool skin = own.Name.starts_with("MI_Regular_") || own.Name.starts_with("MI_Superhero") || own.Name == "MI_Eyes";
					const bool ownColour = own.Name.starts_with("M_Dress") || own.Name.starts_with("M_Blouse") || own.Name == "M_Hair_Braid" || own.Name == "M_Hair_Loose" || own.Name.starts_with("M_Hat") || own.Name.starts_with("M_Helmet") || own.Name.starts_with("M_Armour") || own.Name == "M_Cloak" || own.Name == "M_Hair_Band"; // the maid's dress and braid, the hats, the armour, the cloak and the hair's bands keep theirs
					CHECK((skin || ownColour || own.Name.starts_with("MI_Ranger") || own.Name.starts_with("MI_Peasant") || own.Name.starts_with("MI_Hair")));
					if (ownColour)
						CHECK(&shown == &own);
					const bool dyed = own.Name.starts_with("MI_Ranger") || own.Name.starts_with("MI_Peasant") || own.Name.starts_with("MI_Hair");
					if (skin)
						CHECK(&shown == &own);
					if (dyed)
					{
						// Another colour image, the same normal and roughness maps.
						CHECK(shown.AlbedoTexture != own.AlbedoTexture);
						CHECK(shown.NormalTexture == own.NormalTexture);
						CHECK(shown.MetallicRoughnessTexture == own.MetallicRoughnessTexture);
						REQUIRE(shown.AlbedoTexture >= 0);
						const TextureData& image = *male->Textures[static_cast<size_t>(shown.AlbedoTexture)];
						const TextureData& ownImage = *male->Textures[static_cast<size_t>(own.AlbedoTexture)];
						CHECK(image.Width == ownImage.Width);
						CHECK(image.Pixels != ownImage.Pixels);
					}
				}
			}
		}

		const std::string labScript = "local lab = scene.find('CharacterLab'):script(); ";
		lab.Lua(labScript + "lab:set_variant('Grey')");
		auto variantOf = [&](const char* figure) {
			return lab.Lua("for _, c in ipairs(scene.find('" + std::string(figure) + "'):children()) do if c:get_name() == 'Model' then "
						   "return c:get('Mesh').Variant end end");
		};
		CHECK(variantOf("Fig_Watchman") == R"("Grey")");
		CHECK(variantOf("Fig_Cook") == R"("Grey")");
		CHECK(variantOf("Fig_Maid") == R"("Grey")");
		CHECK(variantOf("Fig_Thief") == R"("")");
		lab.Lua(labScript + "lab:set_variant('mixed')");
		CHECK(variantOf("Fig_Watchman") == R"("Red")");
		CHECK(variantOf("Fig_Sergeant") == R"("Green")");
		CHECK(variantOf("Fig_Cook") == R"("Grey")");
		CHECK(variantOf("Fig_Maid") == R"("Red")");
		lab.Lua(labScript + "lab:set_variant('')");
		CHECK(variantOf("Fig_Sergeant") == R"("")");
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}

	TEST_CASE("SightLab: the wall behind the thief decides; a pale lit wall gives him away, a dark one hides him")
	{
		// The scenarios with a clear margin (the playtest routes in Playtest/SightLab cover all of them, docs/SightLab.md):
		// the panel's action puts the thief on a corridor's mark facing its guard; the guard's highest suspicion over
		// 6 s says whether he made him out.
		Level lab("Scenes/SightLab.pscene");
		lab.Lua("scene.find('Player'):script().silhouette_key = nil"); // his own silhouette back (Level clears it)
		const std::string labScript = "local lab = scene.find('SightLab'):script(); ";
		REQUIRE(lab.Lua("return #scene.find('SightLab'):script().corridors") == "12");
		auto suspicion = [&](const std::string& bay, bool crouched) {
			lab.Lua(labScript + "lab:stance(" + (crouched ? "true" : "false") + "); lab:go('" + bay + "')");
			const PerceptionComponent& guard = lab.Entity(bay + "_Guard").GetComponent<PerceptionComponent>();
			float highest = 0.0f;
			const float dt = 1.0f / 60.0f;
			for (float t = 0.0f; t < 6.0f; t += dt)
			{
				lab.SceneInstance.OnUpdateRuntime(Timestep(dt));
				highest = std::max(highest, guard.RuntimeSuspicion);
			}
			CHECK(lab.Lua(labScript + "return lab.current and lab.current.name") == "\"" + bay + "\"");
			MESSAGE(bay << (crouched ? " crouched" : " standing") << ": suspicion up to " << highest);
			return highest;
		};
		// Unlit, any wall hides him.
		CHECK(suspicion("Bay_PlasterDark", false) < 0.05f);
		CHECK(suspicion("Bay_WoodDark", false) < 0.05f);
		// A lit pale wall shows his outline, standing or crouched; a lit dark wall does not (crouched).
		CHECK(suspicion("Bay_PlasterWallLit", false) >= 0.9f);
		CHECK(suspicion("Bay_PlasterWallLit", true) >= 0.9f);
		CHECK(suspicion("Bay_WoodWallLit", true) < 0.3f); // a flicker while he crouches down, never made out
		// Lit himself, standing, before a dark wall: seen.
		CHECK(suspicion("Bay_PlasterThiefLit", false) >= 0.9f);
		CHECK(suspicion("Bay_PlasterBothLit", false) >= 0.9f);
		// A lit doorway or lit mist behind him: seen at once.
		CHECK(suspicion("Bay_Doorway", true) >= 0.9f);
		CHECK(suspicion("Bay_Mist", true) >= 0.9f);
		lab.Lua(labScript + "lab:hall()");
		lab.SceneInstance.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		CHECK(lab.Lua(labScript + "return lab.current == nil") == "true");
		CHECK(lab.SceneInstance.GetScriptEngine()->GetErrors().empty());
	}
}
