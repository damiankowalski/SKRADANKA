#pragma once

#include "Penumbra/Animation/AnimationData.h"

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <optional>

// Changes a walking or running figure's pose after its clips: how far the legs reach, where the feet stand and how the
// trunk leans. Pure pose math like Animation.h; AnimationSystem keeps the state. Models face +Z, up is +Y.

namespace Penumbra::Animation {

	// The nodes of a two-legged figure the stride works on, by the usual names: Unreal's (pelvis, spine_01, thigh_l, calf_l,
	// foot_l, ball_l) or Blender's (hips, spine, upperleg.l, lowerleg.l, foot.l, toes.l). Index 0 is the left leg.
	struct StrideRig
	{
		struct Leg
		{
			int32_t Thigh = -1, Calf = -1, Foot = -1, Ball = -1;
		};

		int32_t Pelvis = -1, Spine = -1, Chest = -1, Neck = -1;
		std::array<Leg, 2> Legs;

		// Nullopt when a node is missing: such a figure keeps its clips as they are.
		static std::optional<StrideRig> Find(const Skeleton& skeleton);
	};

	struct StrideAdjustment
	{
		float Scale = 1.0f;                       // the feet's way forward and back about the hips' resting place
		float LeanForward = 0.0f;                 // degrees, the trunk (negative: back)
		float LeanSide = 0.0f;                    // degrees, the trunk to its right (negative: left)
		std::array<glm::vec3, 2> FootOffsets{ glm::vec3(0.0f), glm::vec3(0.0f) }; // model space, on top of the scaled stride

		bool IsNeutral() const;
	};

	// Moves the feet and leans the trunk; the legs follow by two-bone IK, each knee bending the way it did and each foot
	// keeping its angle, and the hips come down where a leg would not reach. Neutral adjustments leave the pose alone.
	void ApplyStride(const Skeleton& skeleton, const StrideRig& rig, const StrideAdjustment& adjustment, Pose& pose);

	// Two poses blended joint by joint let the feet slide and sink. This puts them right, t (0-1) of the way from one to the other:
	// each foot stands where it stood, then steps over to where it will stand, the one with the longer way first.
	void PlantBlend(const Skeleton& skeleton, const StrideRig& rig, const Pose& from, const Pose& to, float t, Pose& pose);

	// Whether a foot (0 left, 1 right) is on the ground: each is for `contact` of the cycle, the left one from phase 0, the
	// right one from 0.5 (how Tools/ImportCharacters.py lays out every gait).
	bool IsFootDown(float phase, float contact, int foot);

}
