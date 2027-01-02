#include "TestHelpers.h"

#include "Penumbra/AI/PerceptionModel.h"
#include "Penumbra/AI/PerceptionSystem.h"
#include "Penumbra/Audio/AudioScene.h"

using namespace Penumbra;

TEST_SUITE("Audio")
{
	TEST_CASE("Sources play, loop, stop and finish without an output device")
	{
		Test::TemporaryProject project;
		Test::WriteToneWav(project.GetAssetDirectory() / "Audio" / "Beep.wav", 0.25f);

		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity oneShot = scene.CreateEntity("OneShot");
		auto& source = oneShot.AddComponent<AudioSourceComponent>();
		source.Clip = "Audio/Beep.wav";
		source.PlayOnStart = true;
		Entity looping = scene.CreateEntity("Loop");
		auto& loopSource = looping.AddComponent<AudioSourceComponent>();
		loopSource.Clip = "Audio/Beep.wav";
		loopSource.Loop = true;
		scene.CreateEntity("Listener").AddComponent<AudioListenerComponent>();

		scene.OnRuntimeStart();
		AudioScene& audio = *scene.GetAudioScene();
		REQUIRE(audio.IsInitialized());
		CHECK(audio.IsPlaying(oneShot));
		CHECK_FALSE(audio.IsPlaying(looping));

		REQUIRE(audio.Play(looping));
		CHECK(audio.GetActiveVoiceCount() == 2);

		Test::Simulate(scene, 0.6f);
		CHECK_FALSE(audio.IsPlaying(oneShot)); // 0.25 s clip has finished
		CHECK(audio.IsPlaying(looping));       // loop keeps going

		audio.StopSource(looping);
		CHECK_FALSE(audio.IsPlaying(looping));
		CHECK(audio.GetActiveVoiceCount() == 0);

		CHECK(audio.PlayOneShot("Audio/Beep.wav", { 1.0f, 0.0f, 0.0f }));
		CHECK_FALSE(audio.PlayOneShot("Audio/Missing.wav", glm::vec3(0.0f)));
		scene.OnRuntimeStop();
	}

	TEST_CASE("A source follows its Volume, fades over time and stops after a fade")
	{
		Test::TemporaryProject project;
		Test::WriteToneWav(project.GetAssetDirectory() / "Audio" / "Loop.wav", 0.5f);
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity bed = scene.CreateEntity("Bed");
		auto& source = bed.AddComponent<AudioSourceComponent>();
		source.Clip = "Audio/Loop.wav";
		source.Loop = true;
		source.Spatial = false;
		source.Volume = 0.8f;
		source.Group = AudioGroup::Ambience;
		scene.OnRuntimeStart();
		AudioScene& audio = *scene.GetAudioScene();
		auto volume = [&] { return audio.GetVoices().empty() ? -1.0f : audio.GetVoices().front().Gain; };

		REQUIRE(audio.Fade(bed, 0.4f, 1.0f)); // silent so far: it starts from nothing
		CHECK(volume() == 0.0f);
		CHECK(audio.GetVoices().front().Group == AudioGroup::Ambience);
		Test::Simulate(scene, 0.5f);
		CHECK(volume() == doctest::Approx(0.2f).epsilon(0.1));
		Test::Simulate(scene, 0.6f);
		CHECK(volume() == doctest::Approx(0.4f));
		CHECK(source.Volume == doctest::Approx(0.4f));

		source.Volume = 0.1f; // a script or the editor turns it down
		Test::Simulate(scene, 0.05f);
		CHECK(volume() == doctest::Approx(0.1f));

		audio.StopSource(bed, 0.5f);
		Test::Simulate(scene, 0.25f);
		CHECK(audio.IsPlaying(bed));
		CHECK(volume() < 0.07f);
		Test::Simulate(scene, 0.4f);
		CHECK_FALSE(audio.IsPlaying(bed));

		CHECK_FALSE(audio.Fade(scene.CreateEntity("Mute"), 1.0f, 1.0f));
		scene.OnRuntimeStop();
	}

	TEST_CASE("The player hears a sound duller through a wall and a door, and none of it out of its range")
	{
		Test::TemporaryProject project;
		Test::WriteToneWav(project.GetAssetDirectory() / "Audio" / "Loop.wav", 0.5f);
		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		scene.CreateEntity("Ears").AddComponent<AudioListenerComponent>();
		Entity fire = scene.CreateEntity("Fire");
		fire.Transform().Translation = { 0.0f, 0.0f, -6.0f };
		auto& source = fire.AddComponent<AudioSourceComponent>();
		source.Clip = "Audio/Loop.wav";
		source.Loop = true;
		source.PlayOnStart = true;
		source.MaxDistance = 20.0f;
		scene.OnRuntimeStart();
		AudioScene& audio = *scene.GetAudioScene();
		auto voice = [&] { REQUIRE(audio.GetVoices().size() == 1); return audio.GetVoices().front(); };
		Test::Simulate(scene, 0.5f);
		CHECK(voice().Loss == 0.0f);
		CHECK(voice().Gain == doctest::Approx(1.0f));

		Entity wall = Test::CreateBox(scene, "Wall", { 0.0f, 0.0f, -3.0f }, { 4.0f, 4.0f, 0.1f });
		Test::Simulate(scene, 0.1f);
		CHECK(voice().Gain > 0.3f); // not at a stroke
		Test::Simulate(scene, 1.5f);
		CHECK(voice().Loss == doctest::Approx(PerceptionModel::WallLoss).epsilon(0.01));
		CHECK(voice().Gain == doctest::Approx(0.25f).epsilon(0.02));

		wall.AddComponent<SurfaceComponent>().SoundLoss = 2.0f; // a door of thin boards
		Test::Simulate(scene, 1.5f);
		CHECK(voice().Loss == doctest::Approx(2.0f).epsilon(0.01));

		scene.DestroyEntity(wall);
		fire.Transform().Translation = { 0.0f, 0.0f, -17.5f }; // in the last quarter of its reach
		Test::Simulate(scene, 1.5f);
		CHECK(voice().Gain == doctest::Approx(0.5f).epsilon(0.02));
		fire.Transform().Translation = { 0.0f, 0.0f, -21.0f };
		Test::Simulate(scene, 0.1f);
		CHECK(voice().Gain == 0.0f);
		scene.OnRuntimeStop();
	}

	TEST_CASE("Sounds with a noise loudness are heard by NPCs")
	{
		Test::TemporaryProject project;
		Test::WriteToneWav(project.GetAssetDirectory() / "Audio" / "Crash.wav", 0.2f);

		Scene scene;
		scene.SetAudioDeviceEnabled(false);
		Entity guard = scene.CreateEntity("Guard");
		guard.AddComponent<PerceptionComponent>();
		scene.OnRuntimeStart();

		CHECK(scene.GetAudioScene()->PlayOneShot("Audio/Crash.wav", { 3.0f, 1.6f, 0.0f }, 1.0f, 8.0f));
		scene.OnUpdateRuntime(Timestep(1.0f / 60.0f));
		const auto& perception = guard.GetComponent<PerceptionComponent>();
		CHECK(perception.RuntimeReactionStrength > 5.0f);
		CHECK(perception.RuntimeStimulusKind == StimulusKind::Heard);
		CHECK(perception.RuntimeHasStimulus);
		CHECK(Test::Near(perception.RuntimeLastStimulusPosition, { 3.0f, 1.6f, 0.0f }));
		scene.OnRuntimeStop();
	}
}
