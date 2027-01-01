#pragma once

#include "Penumbra/Animation/AnimationData.h"
#include "Penumbra/Core/Base.h"
#include "Penumbra/Core/UUID.h"
#include "Penumbra/Math/Math.h"

#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <variant>
#include <vector>

namespace Penumbra {

	// ------------------------------------------------------------------------
	// Identity and hierarchy
	// ------------------------------------------------------------------------

	struct IDComponent
	{
		UUID ID;
	};

	struct TagComponent
	{
		std::string Tag;
	};

	// Parent/children links by UUID (stable across serialization and play-mode copies).
	struct RelationshipComponent
	{
		UUID Parent = UUID::Invalid;
		std::vector<UUID> Children;
	};

	// Local transform relative to the parent entity (or world if there is none).
	struct TransformComponent
	{
		glm::vec3 Translation{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale{ 1.0f };

		glm::mat4 GetTransform() const { return Math::ComposeTransform(Translation, Rotation, Scale); }
		void SetTransform(const glm::mat4& transform) { Math::DecomposeTransform(transform, Translation, Rotation, Scale); }
		glm::vec3 GetEulerDegrees() const { return Math::EulerDegreesFromQuat(Rotation); }
		void SetEulerDegrees(const glm::vec3& degrees) { Rotation = Math::QuatFromEulerDegrees(degrees); }
	};

	// ------------------------------------------------------------------------
	// Rendering
	// ------------------------------------------------------------------------

	struct CameraComponent
	{
		float VerticalFOV = 60.0f; // degrees
		float NearClip = 0.05f;
		float FarClip = 500.0f;
		bool Primary = true;
	};

	// How much of one of a mesh's shapes (glTF morph targets) an entity shows: 0 none, 1 all of it.
	struct MeshShape
	{
		std::string Name;
		float Weight = 0.0f;
	};

	// References a mesh asset: a glTF file relative to the project's asset directory,
	// or a built-in primitive ("builtin:cube", "builtin:sphere", "builtin:plane",
	// "builtin:capsule", "builtin:cylinder").
	struct MeshComponent
	{
		std::string Mesh = "builtin:cube";
		bool CastShadows = true;
		bool Visible = true;
		// Source-file node names whose geometry is not drawn (e.g. unused weapons of a character).
		std::vector<std::string> HiddenNodes;
		// The file's material variant to draw with (glTF KHR_materials_variants, e.g. a livery's colours); empty or a name
		// the file does not have: its default materials.
		std::string Variant;
		// Shapes of the file (glTF morph targets, e.g. a face's jaw or nose) blended in by weight; names the file does not
		// have are ignored. Skinned meshes (characters) only.
		std::vector<MeshShape> Shapes;
		// How much this copy differs from the other copies of its mesh (0 none .. 1 full): a little lighter or darker,
		// warmer or cooler, by where it stands (Scene/VariationUtils.h), so a row of crates does not look stamped out.
		// Seen by the guards as drawn. For props that stay put: a copy that moves changes its shade.
		float Variation = 0.0f;
		// How far the dark takes it: 0 drawn as lit, 1 exactly black whatever light is on it. For a game that decides who can be
		// made out where (docs/Multiplayer.md): a character then fades as a whole, without blotches. The picture only.
		float Blackness = 0.0f;
	};

	// Plays the skeletal animation clips of the entity's mesh (a glTF with skins/animations).
	// Changing Clip (from the editor, Lua or the automation API) crossfades to the new clip.
	struct AnimatorComponent
	{
		std::string Clip;           // clip to play; empty = rest pose
		float Speed = 1.0f;         // playback rate multiplier
		bool Loop = true;
		bool Playing = true;        // false freezes the current frame
		float BlendDuration = 0.2f; // seconds of crossfade when Clip changes
		// A second clip over part of the body: the bone LayerBone and everything below it take LayerClip's pose
		// (looping, at LayerSpeed; 0 holds its first frame) with LayerWeight, the rest plays Clip. An arm holds a
		// lantern up while the legs walk; the thief aims with his upper body while he sneaks. Weight changes fade
		// over BlendDuration.
		std::string LayerClip;
		std::string LayerBone;
		float LayerWeight = 1.0f;
		float LayerSpeed = 1.0f;
		// A walk or a run fitted to the speed the character really goes at (Scripts/Shared/Locomotion.lua): how long the
		// strides are against the clip's, the part of the cycle each foot is down (the left from the clip's start, the right
		// from its middle; above 0 a foot that is down stays where it stands in the world), and how the trunk leans. For
		// two-legged rigs (Animation/Stride.h). They ease in; anim.play of another clip puts them back.
		float Stride = 1.0f;
		float StrideContact = 0.0f;
		float LeanForward = 0.0f; // degrees
		float LeanSide = 0.0f;    // degrees, to his right

		// Runtime only
		std::string RuntimeClip;          // clip currently playing (lags Clip by one update)
		float RuntimeTime = 0.0f;         // seconds into RuntimeClip
		std::string RuntimePreviousClip;  // clip being faded out
		float RuntimePreviousTime = 0.0f;
		float RuntimeBlend = 1.0f;        // 0..1 weight of RuntimeClip during a crossfade
		float RuntimeFadeDuration = 0.0f; // duration of the current crossfade
		float RuntimeRequestedFade = -1.0f; // one-shot crossfade override for the next clip change (anim.play)
		float RuntimeRequestedPhase = -1.0f; // one-shot start of the next clip, 0-1 of its length (anim.play)
		bool RuntimeRequestedInStep = false; // one-shot: the next clip goes on from the same part of its cycle
		bool RuntimeRequestedPlanted = false; // one-shot: the feet do not slide through the next crossfade
		bool RuntimeFadePlanted = false;  // they do not in this one
		bool RuntimeInStep = false;       // the crossfade's two clips keep the same part of their cycles
		bool RuntimeFinished = false;     // a non-looping clip reached its end
		std::string RuntimeLayerClip;     // layer clip playing (lags LayerClip by one update)
		float RuntimeLayerTime = 0.0f;
		float RuntimeLayerWeight = 0.0f;  // eases towards LayerWeight (0 without a LayerClip)
		float RuntimeStride = 1.0f;       // eases towards Stride
		float RuntimeLeanForward = 0.0f, RuntimeLeanSide = 0.0f;
		// Not fields: the feet. Offset (model space) is what keeps a planted foot at Place (world).
		struct PlantedFoot
		{
			bool Down = false;            // in the part of the cycle on the ground
			bool Held = false;            // and standing at Place (let go when it would have to stretch too far)
			glm::vec3 Place{ 0.0f };
			glm::vec3 Offset{ 0.0f };
		};
		std::array<PlantedFoot, 2> RuntimeFeet; // left, right
		// Not a field: the pose a crossfade was in when another one began, faded out in place of RuntimePreviousClip.
		std::shared_ptr<const Pose> RuntimePreviousPose;
		// Not a field (not saved, not in the registry): a pose that replaces the animation while set,
		// indexed like the skeleton. A ragdoll writes its bodies' pose here (RagdollSystem).
		std::shared_ptr<const Pose> RuntimePoseOverride;
	};

	// Hangs the entity on a bone (any node) of its parent's skeleton: a crossbow in the hand, a lantern, a sword at the
	// belt. The entity's Transform is then relative to that bone (its position and rotation; the bone's scale is left
	// out) and follows the parent's animation and ragdoll everywhere (Scene::GetWorldTransform). The parent needs a
	// Mesh with that node; without one the entity sits on the parent itself. Not for physics bodies: anim.detach
	// first, then give the prop a body (dropping it).
	struct BoneAttachmentComponent
	{
		std::string Bone; // node name in the parent's mesh, e.g. "hand_r"
		// False: only the bone's position is followed, the entity keeps the parent's rotation (a lantern hangs plumb
		// whichever way the hand turns).
		bool FollowRotation = true;
	};

	// Overrides every material of the mesh. Without it the mesh's own (glTF) materials are used.
	struct MaterialComponent
	{
		glm::vec4 BaseColor{ 1.0f };
		float Metallic = 0.0f;
		float Roughness = 0.6f;
		glm::vec3 EmissiveColor{ 1.0f };
		float EmissiveIntensity = 0.0f;
		// Toggled by extinguish/ignite reactions without losing the authored intensity.
		bool EmissiveEnabled = true;
		std::string AlbedoTexture;
		std::string NormalTexture;
		std::string MetallicRoughnessTexture;
		std::string EmissiveTexture;
		// How often the textures repeat across the surface's UVs (2 = twice), and where they start (in
		// repeats). The built-in cube maps each face 0..1, so a 4 x 3 m wall face wants UVScale 4, 3 for a
		// texture that covers a metre.
		glm::vec2 UVScale{ 1.0f };
		glm::vec2 UVOffset{ 0.0f };
		// Alpha blending for translucent surfaces (smoke, glass).
		bool Translucent = false;
		// Above 0, alpha tested: where the albedo texture's alpha (times BaseColor's) is below it the surface is cut out,
		// on screen and in its shadow (leaves, grates, cobwebs). 0: opaque.
		float AlphaCutoff = 0.0f;
		bool DoubleSided = false; // drawn from both sides: a leaf card, a grate, a cobweb
		// Parallax occlusion mapping: how deep the relief of the MetallicRoughnessTexture's red channel (the height,
		// AssetGen's materials) goes, in texture repeats (0.03 of a 1.6 m stone tile is about 5 cm). The stones stand out
		// of their mortar as the view turns. The picture only: the surface's shape, its shadow and the guards' view do
		// not change. 0: flat.
		float Parallax = 0.0f;
	};

	struct DirectionalLightComponent
	{
		glm::vec3 Color{ 1.0f };
		float Intensity = 1.0f;
		bool Enabled = true;
		bool CastShadows = true;
		// World-space light size used for percentage-closer soft shadows.
		float ShadowSoftness = 1.0f;
	};

	struct PointLightComponent
	{
		glm::vec3 Color{ 1.0f, 0.75f, 0.45f };
		float Intensity = 10.0f;
		float Range = 8.0f;
		bool Enabled = true;
		bool CastShadows = false;
		// Without CastShadows: a shadow map from the High quality level up, when one is left (every torch's shadow where
		// the graphics card affords it). Guards see the same at every level.
		bool HighShadows = false;
		// Animated flicker amplitude (0 = steady), handy for torches.
		float Flicker = 0.0f;
		// Metres (0.1..2): nearer than this the light stops growing (LightUtils.h, DistanceAttenuation). 1 is a broad,
		// even glow; a candle's 0.35 lights what stands beside it far brighter than the wall. The guards see the same.
		float SourceRadius = 1.0f;
	};

	struct SpotLightComponent
	{
		glm::vec3 Color{ 1.0f };
		float Intensity = 20.0f;
		float Range = 15.0f;
		float InnerAngle = 20.0f; // degrees, half-angle
		float OuterAngle = 30.0f; // degrees, half-angle
		bool Enabled = true;
		bool CastShadows = true;
	};

	// Scene-wide environment and post-processing. One per scene (the first one found wins).
	struct EnvironmentComponent
	{
		std::string EnvironmentMap; // equirectangular .hdr in the asset directory
		float EnvironmentIntensity = 1.0f;
		float SkyboxIntensity = 1.0f;
		glm::vec3 AmbientColor{ 0.02f, 0.02f, 0.03f }; // used when no environment map is set
		float Exposure = 1.0f;
		float FogDensity = 0.0f; // extinction per metre (beta); also the perception atmosphere coefficient
		glm::vec3 FogColor{ 0.05f, 0.05f, 0.06f }; // the fog's own glow where no lamp lights it
		// Height fog (Scene/FogUtils.h): FogDensity below FogHeight, thinning above it by FogHeightFalloff per metre
		// (0 = the same density at every height).
		float FogHeight = 0.0f;
		float FogHeightFalloff = 0.0f;
		// Volumetric light: how much light the fog scatters towards the eye (0 = none, 1 = all it stops) and how
		// much of it goes forward (0 = every direction, 0.9 = a glare when looking into a lamp).
		bool VolumetricFog = true;
		float FogScattering = 0.5f;
		float FogAnisotropy = 0.3f;
		// Ambient occlusion in two scales: SSAORadius (metres) for corners and the gap under a table, SSAOFineRadius for
		// contacts (a jug on a table, a beam on a wall; 0 = one scale). SSAODirect: how much it also dims the lamps'
		// light (0 = only the sky's and the room's bounce light, as SSAO is usually; the lamps' direct light in a
		// crease would otherwise be as bright as on an open wall). Screen-space only: perception does not see it.
		bool SSAOEnabled = true;
		float SSAORadius = 0.5f;
		float SSAOIntensity = 1.0f;
		float SSAOFineRadius = 0.12f;
		float SSAODirect = 0.5f;
		// Contact shadows: a short march through the depth buffer from each lit pixel towards each lamp, so a tankard, a
		// foot or a crate casts a small sharp shadow under any lamp, not only the few with shadow maps (0 = off;
		// metres the march reaches, up to ContactShadowDistance from the camera, where they fade). Screen-space only:
		// perception does not see them.
		float ContactShadowLength = 0.25f;
		float ContactShadowDistance = 12.0f;
		float BloomIntensity = 0.04f;
		// Colour grading, after the tone curve (shaders/Post.hlsl, PSTonemap): the darks tinted by ShadowTint and the
		// lights by HighlightTint (1,1,1 = none), Saturation and Contrast (1 = as rendered; contrast pivots on mid grey),
		// Vignette (0..1, how much the corners darken) and Grain (0..1, film grain, a new pattern each frame). The
		// picture only: the guards' perception works on the light before it.
		glm::vec3 ShadowTint{ 1.0f };
		glm::vec3 HighlightTint{ 1.0f };
		float Saturation = 1.0f;
		float Contrast = 1.0f;
		float Vignette = 0.0f;
		float Grain = 0.0f;
		// True black (0 = off): what the scene's light leaves below this luminance (after Exposure) is drawn as exactly
		// 0, fading in up to twice as much, whatever bloom, grading, grain and dithering would add. A screen turned
		// brighter then shows nothing there: for players against each other (docs/Multiplayer.md).
		float BlackFloor = 0.0f;
		// The ground after rain (Scene/WetnessUtils.h): Wetness 0 dry .. 1 soaked darkens every static surface and
		// makes it glisten; puddles stand on upward faces where their relief (the height map, the metallic/roughness
		// texture's red channel) lies below PuddleLevel (0 none .. 1 everywhere), mirror-smooth and flat.
		float Wetness = 0.0f;
		float PuddleLevel = 0.3f;
		// Background noise level (0-10: wind, rain, machinery) that masks quieter sounds for NPCs.
		float AmbientNoise = 0.0f;
	};

	// ------------------------------------------------------------------------
	// Physics
	// ------------------------------------------------------------------------

	enum class RigidBodyType : uint8_t
	{
		Static = 0,
		Dynamic,
		Kinematic
	};

	struct RigidBodyComponent
	{
		RigidBodyType Type = RigidBodyType::Static;
		float Mass = 1.0f;
		float LinearDamping = 0.05f;
		float AngularDamping = 0.05f;
		float Friction = 0.6f;
		float Restitution = 0.0f;
		float GravityFactor = 1.0f;
		bool IsTrigger = false;
		// Continuous collision detection for fast projectiles (arrows).
		bool ContinuousCollision = false;
		// Ignored by perception line-of-sight tests (glass, smoke...).
		bool TransparentToSight = false;
		// How much of a sight line it stops (docs/Perception.md, "Foliage"): 1 a wall; below 1 leaves, a hedge, a
		// grate: a guard sees a point through it at (1 - SightDensity), and a lamp lights through it as much. Even
		// as a trigger (a bush the thief walks into), it counts; sound and the player's fog of war pass it.
		float SightDensity = 1.0f;

		// The share of a sight line or a light ray this body stops: 0 for TransparentToSight and for triggers
		// without a SightDensity below 1, SightDensity (clamped to 0-1) otherwise.
		float SightStop() const
		{
			if (TransparentToSight)
				return 0.0f;
			const float density = SightDensity < 0.0f ? 0.0f : SightDensity;
			if (density < 1.0f)
				return density;
			return IsTrigger ? 0.0f : 1.0f;
		}
		// Leaves or a grate: it thins the sight lines through it without ending them.
		bool IsFoliage() const { return !TransparentToSight && SightDensity < 1.0f; }

		// Runtime only
		uint32_t RuntimeBodyID = 0xFFFFFFFF;
	};

	struct BoxColliderComponent
	{
		glm::vec3 HalfExtents{ 0.5f };
		glm::vec3 Offset{ 0.0f };
	};

	struct SphereColliderComponent
	{
		float Radius = 0.5f;
		glm::vec3 Offset{ 0.0f };
	};

	struct CapsuleColliderComponent
	{
		float Radius = 0.3f;
		float HalfHeight = 0.6f; // half height of the cylindrical part
		glm::vec3 Offset{ 0.0f };
	};

	// Collision from the entity's MeshComponent: its file's collision proxies (`_col` nodes, convex: any body) when it
	// has them, else its drawn triangles (static and kinematic bodies only).
	struct MeshColliderComponent
	{
		bool UseMeshComponent = true;
	};

	struct CharacterControllerComponent
	{
		float Radius = 0.3f;
		float Height = 1.8f; // can change at runtime (crouching); the capsule only grows if there is room
		float MaxSlopeDegrees = 50.0f;
		float StepHeight = 0.35f;
		float GravityFactor = 1.0f;

		// Runtime only
		glm::vec3 RuntimeDesiredVelocity{ 0.0f };
		glm::vec3 RuntimeVelocity{ 0.0f };
		bool RuntimeGrounded = false;
		bool RuntimeJumpRequested = false;
		float RuntimeJumpSpeed = 0.0f;
		// Moved only by PhysicsWorld::SimulateCharacter (a networked player): the physics step leaves it alone.
		bool RuntimeSimulated = false;
	};

	// ------------------------------------------------------------------------
	// Scripting
	// ------------------------------------------------------------------------

	using ScriptValue = std::variant<bool, double, std::string, glm::vec3>;

	struct ScriptComponent
	{
		std::string Script; // .lua path relative to the asset directory
		// Per-instance overrides of the script's Properties table.
		std::unordered_map<std::string, ScriptValue> Properties;
	};

	// ------------------------------------------------------------------------
	// Audio
	// ------------------------------------------------------------------------

	struct AudioSourceComponent
	{
		std::string Clip; // .wav / .mp3 / .flac path relative to the asset directory
		float Volume = 1.0f;
		float Pitch = 1.0f;
		bool Loop = false;
		bool PlayOnStart = false;
		bool Spatial = true;
		float MinDistance = 1.0f;
		float MaxDistance = 30.0f;
		// Loudness (0-10, see docs/Perception.md) NPCs hear while it plays. 0 = inaudible to AI.
		float NoiseLoudness = 0.0f;
	};

	struct AudioListenerComponent
	{
		bool Active = true;
	};

	// ------------------------------------------------------------------------
	// AI perception (see docs/GAME ENGINE SKRADANKA.md, "ShadowProto")
	// ------------------------------------------------------------------------

	// What an NPC is doing about the strongest stimulus it is still reacting to. The state
	// follows the remaining reaction strength (0-10) and steps down as the reaction fades.
	enum class AwarenessState : uint8_t
	{
		Unaware = 0,   // patrolling
		Suspicious,    // something faint: stop, turn and look
		Investigating, // walk over and have a look
		Searching,     // search the area around the stimulus
		Alarmed        // the intruder is (or was just) seen: chase, raise the alarm
	};

	enum class StimulusKind : uint8_t
	{
		None = 0,
		Heard,
		Seen,
		Reported // injected by a script (another guard's shout, a scripted event...)
	};

	struct PerceptionComponent
	{
		// Vision
		float EyeHeight = 1.65f;
		float ViewDistance = 25.0f;
		float FieldOfView = 130.0f;     // full cone angle, degrees (focus cone plus the peripheral bands)
		float FocusFieldOfView = 90.0f; // central cone of full contrast; beyond it, out to FieldOfView, the eye only half sees
		float PeripheralContrast = 0.5f; // contrast multiplier for silhouette points in the peripheral bands
		float PeripheralFactor = 0.2f;  // P(theta) at the edge of the cone
		float ContrastMin = 0.1f;       // C_min
		float DarkSensitivity = 0.004f; // k_dark: how much darkness of the observed area raises the threshold
		float GlareSensitivity = 0.5f;  // threshold increase per decade the eye is adapted above the observed area
		float LuminanceFloor = 0.005f;  // eps in the contrast formula: noise floor of the eye
		// Weight of the target's own shading (its lit side against its shadowed side) next to its contrast with the
		// background: a figure lit from the side stands out even against an equally bright wall. 0 turns it off.
		float SelfShading = 0.5f;
		float AdaptBrightTime = 0.5f;   // tau_bright, seconds
		float AdaptDarkTime = 6.0f;     // tau_dark, seconds
		float MotionFactor = 0.3f;      // m_motion
		float ReferenceAngularSize = 0.05f; // radians - target size at which S reaches 1
		float SuspicionRise = 0.6f;     // r_rise
		// Added to B - 1 while B >= 1: a thief just at the threshold still raises suspicion at
		// SuspicionRise * SuspicionFloor per second (0.15/s: mutters after 2 s, alarm after 6 s).
		float SuspicionFloor = 0.25f;
		float SuspicionDecay = 0.08f;   // r_decay
		float SuspiciousThreshold = 0.3f; // suspicion D from which a sighting is a stimulus of strength 10 * D
		// Hearing: a noise of loudness L (0-10) carries 1.4 * 2^(L/2) metres, losing 2 levels per
		// doubling of distance; HearingSensitivity scales the distances (2 = hears twice as far).
		float HearingSensitivity = 1.0f;
		// Reactions: a stimulus of strength s (0-10) keeps the NPC busy ReactionDuration * (s/10)^2
		// seconds. The remaining strength picks the state: >= AlarmLevel Alarmed, >= SearchLevel
		// Searching, >= InvestigateLevel Investigating, > 0 Suspicious.
		float ReactionDuration = 90.0f;
		float InvestigateLevel = 4.0f;
		float SearchLevel = 7.0f;
		float AlarmLevel = 9.0f;
		// After a search the NPC stays more alert (hears further, notices faster) for this long.
		float AlertMemoryTime = 120.0f;
		// Levels added to what he is reacting to when a distraction (thunder, dogs...) offers an
		// innocent explanation: a diligent guard is harder to talk out of a search.
		float Diligence = 0.0f;
		// Strength of the reaction to finding a body (unconscious or dead NPC) in plain sight.
		float BodyAlarm = 8.0f;
		// Strength of the reaction to an arrow seen flying by (searched for where it came from).
		float ProjectileAlarm = 8.0f;
		// Touch beats shadow. An intruder within TouchRange of his capsule (bumping into him or
		// bumped into) is a stimulus of strength TouchAlarm whatever the light. One closer than
		// CloseRange in his view is made out even in the dark, though not at once: the sight is
		// at least CloseRangeStimulus (scaled by how much of the figure is in view, and how far
		// to the side).
		float TouchRange = 0.15f;
		float TouchAlarm = 10.0f;
		float CloseRange = 1.2f;
		float CloseRangeStimulus = 2.0f;

		// Runtime only
		float RuntimeAdaptation = 0.05f; // L_a
		float RuntimeSuspicion = 0.0f;   // D
		float RuntimeStimulus = 0.0f;    // last B
		float RuntimeVisibleFraction = 0.0f;
		float RuntimeContrast = 0.0f;
		AwarenessState RuntimeState = AwarenessState::Unaware;
		float RuntimeReactionStrength = 0.0f; // remaining strength (0-10) of the current reaction
		float RuntimeReactionTime = 0.0f;     // seconds left
		StimulusKind RuntimeStimulusKind = StimulusKind::None;
		std::string RuntimeStimulusCause;     // noise name ("Footstep", "Impact"...), "Seen" or a script's label
		float RuntimeAlertness = 0.0f;        // 0-1 memory of recent searches
		glm::vec3 RuntimeLastStimulusPosition{ 0.0f };
		bool RuntimeHasStimulus = false;
		UUID RuntimeLastTarget = UUID::Invalid;
	};

	// What a floor or an object is made of, for the noises made on it and with it. Footsteps
	// (scripted, see Scripts/AI/Noises.lua) and impacts add NoiseModifier of the surface they
	// land on; dynamic objects with an ImpactLoudness make noise when they hit something.
	struct SurfaceComponent
	{
		std::string Material = "Stone"; // reported with the noise: "Footstep.Metal", "Impact.Wood"...
		float NoiseModifier = 0.0f;     // loudness levels added on this surface (carpet -2, moss -3, metal grate +2.5)
		float ImpactLoudness = 0.0f;    // loudness (0-10) of this object hitting a neutral floor at 4 m/s; 0 = silent
		std::string ImpactSound;        // optional clip played on impacts
		// Levels a sound loses passing through this object: a door (2-3) muffles less than a wall.
		// Negative: it blocks sound like any wall (PerceptionModel::WallLoss).
		float SoundLoss = -1.0f;

		// Runtime only
		float RuntimeLastImpactTime = -1.0f;
	};

	enum class TargetKind : uint8_t
	{
		Intruder = 0, // the player: raises suspicion
		Body,         // an unconscious or dead NPC: noticed once, then searched for whoever did it
		Projectile    // an arrow in flight: judged every frame, noticed once, then traced back to where it came from
	};

	// Whether a character is up. Unconscious or dead NPCs neither see nor hear, lie where they fell
	// and become bodies other NPCs can notice (ai.knock_out, the Knockout stim action).
	enum class VitalState : uint8_t
	{
		Awake = 0,
		Unconscious,
		Dead
	};

	struct VitalityComponent
	{
		VitalState State = VitalState::Awake;
		float Health = 100.0f; // the Damage stim action and ai.damage take it away; at 0 the NPC is Dead
	};

	struct RagdollRig; // RagdollSystem's per-body state

	// A character whose body goes limp: knocked out or killed, its skinned model (the first child
	// with an Animator) is handed to jointed physics bodies built from the skeleton (Animation/RagdollSystem).
	struct RagdollComponent
	{
		bool Enabled = true;      // a knockout or death starts the ragdoll
		float Mass = 70.0f;       // kg, the whole body
		float RadiusScale = 1.0f; // limb thickness relative to the built-in humanoid
		float Friction = 0.6f;    // of the body against floors (cloth and leather on stone): below tan(slope) it slides

		// Runtime only
		bool RuntimeActive = false; // physics drives the pose
		bool RuntimeAwake = false;  // still moving; false once the body has come to rest
		std::shared_ptr<RagdollRig> RuntimeRig; // not a field
	};

	// Something NPCs can see: the player, or a body. Silhouette points are local offsets sampled
	// as the "control points" of the silhouette (head, shoulders, sides, centre...).
	struct PerceptionTargetComponent
	{
		TargetKind Kind = TargetKind::Intruder;
		std::vector<glm::vec3> SilhouettePoints = {
			{ 0.0f, 1.70f, 0.0f },  // head
			{ -0.22f, 1.45f, 0.0f }, // left shoulder
			{ 0.22f, 1.45f, 0.0f },  // right shoulder
			{ 0.0f, 1.15f, 0.0f },  // chest
			{ -0.2f, 0.9f, 0.0f },  // left hip
			{ 0.2f, 0.9f, 0.0f },   // right hip
			{ 0.0f, 0.45f, 0.0f },  // knees
		};
		float Reflectance = 0.35f; // diffuse albedo of clothing
		// Take the clothing's albedo from the model the target wears instead (its own Mesh or Material, else its first
		// descendant's): the mean colour of the parts it shows, as drawn (AlbedoCache), so a darker outfit, a cloak
		// taken off or another colouring changes how well guards make it out. Reflectance stays the fallback (no
		// model) and the light gem's reference (the gem tells how lit the thief is, whatever he wears).
		bool ReflectanceFromModel = false;
		float Radius = 0.3f;       // used for angular size
		float Emissive = 0.0f;     // own luminance (a burning arrow glows in the dark)

		// Runtime only
		glm::vec3 RuntimeVelocity{ 0.0f };
		glm::vec3 RuntimePreviousPosition{ 0.0f };
		bool RuntimeHasPreviousPosition = false;
		float RuntimeLightLevel = 0.0f;   // luminance of the body from the light it stands in (independent of observers)
		float RuntimeLightGem = 0.0f;     // LightLevel mapped to 0..1 for the HUD "light gem"
		float RuntimeExposure = 0.0f;     // max stimulus B over all observers (>= 1: being noticed)
		float RuntimeReflectance = 0.35f; // the albedo vision uses: Reflectance, or the model's (ReflectanceFromModel)
		glm::vec3 RuntimeOrigin{ 0.0f };  // where it was first seen by the engine (an arrow: where it was shot from)
	};

	// Fog of war: on the player, it limits the picture to what the character's own eyes see. A cone
	// in front of him (centred on where the primary camera looks, measured in the ground plane) and
	// a small circle of awareness around him are seen, where nothing stands between them and his
	// eye; everything else is drawn darkened and drained of colour, and characters there (NPCs,
	// bodies) are not drawn at all (their noises are still heard). AI/FogOfWarSystem.
	struct FogOfWarComponent
	{
		bool Enabled = true;
		float EyeHeight = 1.65f;       // metres above the entity origin; a CharacterController lower than this (crouching) lowers it
		// Metres the eye leans sideways from where the view faces (+ right, - left): peeking round a corner. Set by
		// the player's script, which keeps it out of walls (the fog itself does not test the lean against them).
		float Lean = 0.0f;
		float ViewAngle = 120.0f;      // full cone angle in the ground plane, degrees
		float EdgeSoftness = 15.0f;    // degrees over which the cone's edge fades out
		float ViewDistance = 40.0f;    // metres; nothing further is seen
		float AwarenessRadius = 1.8f;  // metres around the character seen in every direction (still not through walls)
		// The cone is the camera's frame: its apex at the primary camera, as wide as the picture (the edge fades out
		// just outside it), so the whole frame counts as looked at and only walls hide anything in it. Off: a cone
		// ViewAngle wide around the eye.
		bool ConeFromCamera = true;
		// Metres above a surface also tested against the eye (never above the eye): the floor behind a crate lower than
		// the eye counts as seen, as the space above it is. 0: only the surface itself. Characters are not lifted.
		float SeeOverHeight = 1.0f;
		float EyeSpeed = 12.0f;        // per second: how fast the eye follows a crouching capsule (the player's camera eases alike)
		float Brightness = 0.22f;      // brightness left in what is not seen (0 black)
		float Saturation = 0.1f;       // colour left in what is not seen (0 grey)
		bool HideActors = true;        // characters (NPCs, bodies) out of sight are not drawn
		float MemoryTime = 0.25f;      // seconds a character stays drawn after it leaves the view

		// Runtime only
		bool RuntimeActive = false;    // the eye and facing below are valid this frame
		glm::vec3 RuntimeEye{ 0.0f };
		glm::vec3 RuntimeForward{ 0.0f, 0.0f, -1.0f }; // horizontal, normalised
		float RuntimeEyeHeight = -1.0f; // the eased eye height (below 0: not placed yet)
		uint32_t RuntimeHiddenActors = 0;
	};

	// Procedural animated fire (torches, campfires) rendered as layered billboards in the HDR
	// pass. Pair it with a flickering PointLight; extinguishing (DisableLights) turns both off.
	struct FlameComponent
	{
		float Height = 0.5f;     // metres, from the entity origin upwards
		float Radius = 0.15f;    // half width at the base, metres
		float Intensity = 6.0f;  // HDR brightness of the core
		float Speed = 1.0f;      // animation speed multiplier
		glm::vec3 Color{ 1.0f, 0.45f, 0.12f }; // body colour; the core blends towards white-yellow
		bool Enabled = true;
	};

	enum class FogVolumeMode : uint8_t
	{
		Add = 0, // extra fog: Density is added to the environment's
		Clear    // an interior: the environment's fog is gone inside (other volumes' fog stays)
	};

	enum class FogVolumeShape : uint8_t
	{
		Box = 0, // HalfExtents are the box's half sizes; the fog thins over EdgeFade metres inside its sides
		Sphere   // HalfExtents are the radii of an ellipsoid; the fog thins smoothly over EdgeFade metres inside it
	};

	// Local fog: a box or sphere of extra fog (mist over a garden, a cellar's haze, a gas bolt's cloud) added to the
	// environment's, or (Clear) a room that keeps the level's fog out. It takes effect over EdgeFade metres from its sides
	// (in a doorway the fog creeps in that far). Rotates with the entity; HalfExtents are metres (scale ignored). Lit like
	// the rest of the fog and seen through the same way by guards (Scene/FogUtils.h).
	struct FogVolumeComponent
	{
		FogVolumeMode Mode = FogVolumeMode::Add;
		FogVolumeShape Shape = FogVolumeShape::Box;
		glm::vec3 HalfExtents{ 5.0f, 1.0f, 5.0f };
		float Density = 0.1f; // extinction per metre added inside (Add)
		float EdgeFade = 1.0f;
		glm::vec3 Color{ 1.0f }; // tints the light this fog sends to the eye (Add; white: as the environment's fog)
		float Glow = 0.0f;       // light of its own (luminance, in Color): seen in the dark (Add)
		float Lifetime = 0.0f;  // seconds, 0 = permanent; else it fades in, thins over its last third and is destroyed
		bool Enabled = true;

		// Runtime only
		float RuntimeAge = 0.0f;
	};

	// A room: a box (around the entity, turning with it; HalfExtents in metres, scale ignored) that bounds the lamps
	// standing in it. A point or spot light inside a room lights only inside it (and RoomMargin beyond its sides), for
	// the picture and the guards alike (Scene/RoomUtils.h): no light through the walls, even from a lamp that got no
	// shadow map. A lamp in several rooms belongs to the smallest. Lamps outside every room light as before.
	struct RoomComponent
	{
		glm::vec3 HalfExtents{ 4.0f, 1.5f, 4.0f };
		// The share of the sky's ambient light (EnvironmentComponent's AmbientColor or sky map) reaching inside: 0 a
		// windowless cellar, 1 an open yard. A point in several rooms takes the smallest one's.
		float SkyLight = 0.3f;
		// Dirt and soot in the room's creases (Scene/RoomUtils.h, GrimeAt): surfaces darken where two of its sides meet
		// (the foot of a wall, a corner, under the ceiling), by Grime (0 none, 1 black) fading out over GrimeReach
		// metres. The guards see the darker backdrop too.
		float Grime = 0.0f;
		float GrimeReach = 0.6f;
		// Bounce light (RoomUtils.h, GatherRooms): the average reflectance of the room's walls, floor and ceiling (0 no
		// bounce, 0.2 dark wood and stone, 0.5 whitewash). Its lamps' light comes back off them as a soft, even fill,
		// darker in its creases (SSAO); the guards see it too.
		float Bounce = 0.0f;
		// The room's doorways are open: its lamps shine out through them (every one needs CastShadows, or it lights through
		// the walls), and its bounce light is traced together with that of the other open rooms, so a lit room spills into
		// the next one and a lamp put out takes that along. Off: the room keeps its light to itself.
		bool Open = false;
		bool Enabled = true;
	};

	// A decal (Scene/DecalUtils.h): soot over a torch, a stain on the floor, a damp streak down a wall. Everything
	// drawn inside its box (HalfExtents in metres around the entity, rotates with it) takes on Color by up to Strength,
	// fading in from the box's sides over Softness (a share of each half extent) and broken up by a world-space noise
	// (Breakup 0 even, 1 patchy; NoiseScale the blotches' size in metres). Wetness (0..1) makes the surface smoother.
	// Characters walking through are left alone. The guards see the colour too (not the wetness).
	struct DecalComponent
	{
		glm::vec3 HalfExtents{ 0.5f, 0.5f, 0.1f };
		glm::vec3 Color{ 0.02f, 0.018f, 0.015f }; // soot
		float Strength = 0.7f;
		float Softness = 0.6f;
		float Breakup = 0.5f;
		float NoiseScale = 0.15f;
		float Wetness = 0.0f;
		// 0..1: water standing in the relief's hollows (the joints between flagstones) of upward faces, as
		// EnvironmentComponent::PuddleLevel but only here, whatever Strength (the picture only).
		float Puddles = 0.0f;
		bool Enabled = true;
	};

	// Smoke / fog volume that flattens contrast along sight lines passing through it.
	struct SmokeVolumeComponent
	{
		float Radius = 2.5f;
		float Density = 0.8f; // extinction per meter (beta)
		float Lifetime = 0.0f; // seconds, 0 = permanent

		// Runtime only
		float RuntimeAge = 0.0f;
	};

	// ------------------------------------------------------------------------
	// Stim / response ("Act/React") - elemental interactions between objects
	// ------------------------------------------------------------------------

	enum class StimDelivery : uint8_t
	{
		Contact = 0, // delivered to whatever the body touches (projectiles)
		Radius,      // delivered once, to everything within Radius (explosions)
		Continuous   // delivered every simulation tick within Radius (a torch flame)
	};

	struct StimSourceComponent
	{
		std::string Stim = "Fire"; // free-form stim name: Fire, Water, Kinetic, Gas, ...
		float Intensity = 1.0f;
		StimDelivery Delivery = StimDelivery::Contact;
		float Radius = 1.0f;
		bool Enabled = true;
		bool DestroyOnContact = false;
		bool RequireLineOfSight = false;
	};

	enum class StimActionType : uint8_t
	{
		DisableLights = 0, // extinguish: lights + emission + continuous stims on the entity and its children
		EnableLights,      // ignite
		Destroy,
		SpawnPrefab,       // Asset = prefab path, spawned at the entity's position
		EmitStim,          // Asset = stim name, Value = intensity, Radius = radius
		RadialImpulse,     // Value = impulse strength, Radius = radius
		PlaySound,         // Asset = clip path
		EmitNoise,         // Value = loudness (0-10) heard by NPCs, Asset = optional cause name
		ScriptEvent,       // calls on_stim_event(self, Asset) on the entity's script
		Knockout,          // knocks the NPC out (Asset "Dead" kills it): see ai.knock_out
		Damage,            // Value = health taken from the NPC (at 0 it dies)
		Alarm              // the NPC was hit: a stimulus of strength Value (default 9.5) where the stim came from, Asset = cause
	};

	struct StimAction
	{
		StimActionType Type = StimActionType::Destroy;
		std::string Asset;
		float Value = 0.0f;
		float Radius = 0.0f;
	};

	struct StimResponseRule
	{
		std::string Stim = "Fire";
		float Threshold = 0.5f; // minimum received intensity that triggers the rule
		bool Once = true;       // disable the rule after it fired
		std::vector<StimAction> Actions;

		// Runtime only
		bool RuntimeFired = false;
	};

	struct StimResponseComponent
	{
		std::vector<StimResponseRule> Rules;
	};

	// ------------------------------------------------------------------------
	// Navigation
	// ------------------------------------------------------------------------

	// Navmesh build settings for the scene (put it on one entity, e.g. the level root). The
	// navmesh is baked from every static, solid collider when the game starts and rebuilt when
	// one of them is destroyed. Scenes without this component bake with the defaults on first use.
	struct NavMeshComponent
	{
		float CellSize = 0.15f;      // horizontal voxel size, metres
		float CellHeight = 0.1f;     // vertical voxel size, metres
		float AgentRadius = 0.35f;   // walls are kept this far from paths
		float AgentHeight = 1.8f;    // minimum clearance
		float AgentMaxClimb = 0.4f;  // highest step an agent walks up
		float AgentMaxSlope = 45.0f; // degrees

		// Runtime only
		uint32_t RuntimePolygons = 0;
		float RuntimeBuildMilliseconds = 0.0f;
	};

	enum class NavStatus : uint8_t
	{
		Idle = 0, // not moving under navigation control
		Moving,   // following a path
		Arrived,  // reached the destination (or the closest reachable point)
		Failed,   // no path: the agent or the destination is off the navmesh
		Stuck     // blocked for a while; the script decides what to do
	};

	// The picture's own look in one place (Scene/LookUtils.h): while the camera is inside the box, these stand in for the
	// Environment's, coming in over EdgeFade metres from its sides. The picture only: guards and lamps know nothing of it.
	struct LookVolumeComponent
	{
		glm::vec3 HalfExtents{ 4.0f, 1.5f, 4.0f };
		float EdgeFade = 1.0f;
		float Contrast = 1.0f;
		float Saturation = 1.0f;
		float Vignette = 0.0f;
		float BloomIntensity = 0.04f;
		float SSAOIntensity = 1.0f;
		float SSAODirect = 0.5f;
		bool Enabled = true;
	};

	// Lets the navigation system walk a character (CharacterController) along navmesh paths:
	// nav.move_to(entity, position) from Lua. Added automatically by nav.move_to when missing.
	struct NavAgentComponent
	{
		float Speed = 1.4f;             // metres per second
		float TurnSpeed = 540.0f;       // degrees per second when turning to face the path
		float StoppingDistance = 0.3f;  // arrival tolerance, metres
		bool FaceMovement = true;       // rotate the entity towards the direction of travel

		// Runtime only
		NavStatus RuntimeStatus = NavStatus::Idle;
		glm::vec3 RuntimeDestination{ 0.0f };
		float RuntimeRemainingDistance = 0.0f;
		bool RuntimePartialPath = false; // the destination is unreachable; walking to the closest point
	};

	// ------------------------------------------------------------------------
	// Prefab bookkeeping
	// ------------------------------------------------------------------------

	struct PrefabComponent
	{
		std::string Prefab; // prefab path this entity was instantiated from
	};

	template<typename... Component>
	struct ComponentGroup
	{
	};

	// Components copied when duplicating entities / entering play mode.
	using AllComponents = ComponentGroup<TransformComponent, RelationshipComponent, CameraComponent, MeshComponent, AnimatorComponent, MaterialComponent,
		DirectionalLightComponent, PointLightComponent, SpotLightComponent, EnvironmentComponent, RigidBodyComponent, BoxColliderComponent,
		SphereColliderComponent, CapsuleColliderComponent, MeshColliderComponent, CharacterControllerComponent, ScriptComponent,
		AudioSourceComponent, AudioListenerComponent, PerceptionComponent, PerceptionTargetComponent, VitalityComponent, SmokeVolumeComponent, FlameComponent,
		StimSourceComponent, StimResponseComponent, NavMeshComponent, NavAgentComponent, SurfaceComponent, PrefabComponent, RagdollComponent,
		FogOfWarComponent, FogVolumeComponent, RoomComponent, BoneAttachmentComponent, DecalComponent, LookVolumeComponent>;

}
