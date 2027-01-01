#include "pnpch.h"
#include "Penumbra/Animation/Stride.h"

#include "Penumbra/Animation/Animation.h"

#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/quaternion.hpp>

namespace Penumbra::Animation {

	namespace {

		constexpr float s_Reach = 0.985f;   // of the leg's length: a planted leg stretches no further than this or its clip
		constexpr float s_MaxDrop = 0.10f;  // metres the hips come down at most for it
		constexpr float s_StepLift = 0.25f; // of its way: how high a foot is lifted that steps over
		constexpr float s_MaxLift = 0.05f;  // metres at most
		constexpr float s_Straight = 0.999f; // of the leg's length: never quite straight, so the knee keeps its side

		glm::quat RotationOf(const glm::mat4& matrix)
		{
			return glm::normalize(glm::quat_cast(glm::mat3(glm::normalize(glm::vec3(matrix[0])), glm::normalize(glm::vec3(matrix[1])), glm::normalize(glm::vec3(matrix[2])))));
		}

		glm::quat ParentRotation(const Skeleton& skeleton, const std::vector<glm::mat4>& globals, int32_t node)
		{
			const int32_t parent = skeleton.Nodes[static_cast<size_t>(node)].Parent;
			return parent >= 0 ? RotationOf(globals[static_cast<size_t>(parent)]) : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
		}

		// Turns a node about its own origin by a rotation given in model space.
		void TurnNode(const Skeleton& skeleton, const std::vector<glm::mat4>& globals, int32_t node, const glm::quat& turn, Pose& pose)
		{
			const glm::quat parent = ParentRotation(skeleton, globals, node);
			NodeTransform& local = pose[static_cast<size_t>(node)];
			local.Rotation = glm::normalize(glm::inverse(parent) * turn * parent * local.Rotation);
		}

	}

	std::optional<StrideRig> StrideRig::Find(const Skeleton& skeleton)
	{
		static constexpr const char* s_Names[2][12] = {
			{ "pelvis", "spine_01", "spine_02", "neck_01", "thigh_l", "calf_l", "foot_l", "ball_l", "thigh_r", "calf_r", "foot_r", "ball_r" },
			{ "hips", "spine", "chest", "head", "upperleg.l", "lowerleg.l", "foot.l", "toes.l", "upperleg.r", "lowerleg.r", "foot.r", "toes.r" },
		};
		for (const auto& names : s_Names)
		{
			std::array<int32_t, 12> nodes{};
			bool complete = true;
			for (size_t i = 0; i < nodes.size() && complete; i++)
			{
				nodes[i] = skeleton.FindNode(names[i]);
				complete = nodes[i] >= 0;
			}
			if (!complete)
				continue;
			StrideRig rig;
			rig.Pelvis = nodes[0];
			rig.Spine = nodes[1];
			rig.Chest = nodes[2];
			rig.Neck = nodes[3];
			for (size_t leg = 0; leg < 2; leg++)
				rig.Legs[leg] = { nodes[4 + leg * 4], nodes[5 + leg * 4], nodes[6 + leg * 4], nodes[7 + leg * 4] };
			return rig;
		}
		return std::nullopt;
	}

	bool StrideAdjustment::IsNeutral() const
	{
		return std::abs(Scale - 1.0f) < 1e-4f && std::abs(LeanForward) < 1e-3f && std::abs(LeanSide) < 1e-3f &&
			glm::length(FootOffsets[0]) < 1e-5f && glm::length(FootOffsets[1]) < 1e-5f;
	}

	void ApplyStride(const Skeleton& skeleton, const StrideRig& rig, const StrideAdjustment& adjustment, Pose& pose)
	{
		if (adjustment.IsNeutral() || pose.size() != skeleton.Nodes.size())
			return;

		std::vector<glm::mat4> globals;
		ComputeGlobalTransforms(skeleton, pose, globals);
		const auto place = [&](int32_t node) { return glm::vec3(globals[static_cast<size_t>(node)][3]); };

		// Where the hips rest: the strides are longer or shorter about it.
		float centre = 0.0f;
		{
			std::vector<glm::mat4> rest;
			ComputeGlobalTransforms(skeleton, RestPose(skeleton), rest);
			centre = rest[static_cast<size_t>(rig.Pelvis)][3].z;
		}

		struct Goal
		{
			glm::vec3 Hip, Knee, Ankle, Target;
			glm::quat Thigh, Calf, Foot;
			float Upper, Lower;
		};
		std::array<Goal, 2> goals;
		for (size_t i = 0; i < 2; i++)
		{
			const StrideRig::Leg& leg = rig.Legs[i];
			Goal& goal = goals[i];
			goal.Hip = place(leg.Thigh);
			goal.Knee = place(leg.Calf);
			goal.Ankle = place(leg.Foot);
			goal.Thigh = RotationOf(globals[static_cast<size_t>(leg.Thigh)]);
			goal.Calf = RotationOf(globals[static_cast<size_t>(leg.Calf)]);
			goal.Foot = RotationOf(globals[static_cast<size_t>(leg.Foot)]);
			goal.Upper = glm::distance(goal.Hip, goal.Knee);
			goal.Lower = glm::distance(goal.Knee, goal.Ankle);
			if (goal.Upper < 1e-4f || goal.Lower < 1e-4f)
				return; // no leg to bend
			goal.Target = goal.Ankle + adjustment.FootOffsets[i];
			goal.Target.z += (place(leg.Ball).z - centre) * (adjustment.Scale - 1.0f);
		}

		// The trunk leans from the hips up, more at the waist; the head stays half way to where it looked.
		if (std::abs(adjustment.LeanForward) > 1e-3f || std::abs(adjustment.LeanSide) > 1e-3f)
		{
			const auto lean = [&](float part) {
				// The model faces +Z: forward turns up (+Y) towards +Z, its right is -X.
				return glm::angleAxis(glm::radians(adjustment.LeanForward * part), glm::vec3(1.0f, 0.0f, 0.0f)) *
					glm::angleAxis(glm::radians(adjustment.LeanSide * part), glm::vec3(0.0f, 0.0f, 1.0f));
			};
			for (const auto& [node, part] : { std::pair(rig.Pelvis, 0.3f), std::pair(rig.Spine, 0.4f), std::pair(rig.Chest, 0.3f), std::pair(rig.Neck, -0.5f) })
			{
				TurnNode(skeleton, globals, node, lean(part), pose);
				ComputeGlobalTransforms(skeleton, pose, globals);
			}
		}

		// The hips come down where a foot would be out of reach.
		float drop = 0.0f;
		for (size_t i = 0; i < 2; i++)
		{
			const Goal& goal = goals[i];
			const float reach = std::max((goal.Upper + goal.Lower) * s_Reach, glm::distance(goal.Hip, goal.Ankle));
			const glm::vec3 away = place(rig.Legs[i].Thigh) - goal.Target;
			const float across = away.x * away.x + away.z * away.z;
			drop = std::max(drop, across < reach * reach ? away.y - std::sqrt(reach * reach - across) : s_MaxDrop);
		}
		drop = std::min(drop, s_MaxDrop);
		if (drop > 0.0f)
		{
			const int32_t parent = skeleton.Nodes[static_cast<size_t>(rig.Pelvis)].Parent;
			const glm::mat3 frame = parent >= 0 ? glm::mat3(globals[static_cast<size_t>(parent)]) : glm::mat3(1.0f);
			pose[static_cast<size_t>(rig.Pelvis)].Translation += glm::inverse(frame) * glm::vec3(0.0f, -drop, 0.0f);
			ComputeGlobalTransforms(skeleton, pose, globals);
		}

		for (size_t i = 0; i < 2; i++)
		{
			const StrideRig::Leg& leg = rig.Legs[i];
			const Goal& goal = goals[i];
			const glm::vec3 hip = place(leg.Thigh);
			glm::vec3 along = goal.Target - hip;
			const float distance = std::clamp(glm::length(along), std::abs(goal.Upper - goal.Lower) + 1e-3f, (goal.Upper + goal.Lower) * s_Straight);
			along = glm::dot(along, along) > 1e-8f ? glm::normalize(along) : glm::vec3(0.0f, -1.0f, 0.0f);

			// The knee stays on its side: the bend it had, carried over to the leg's new line.
			const glm::vec3 line = glm::normalize(goal.Ankle - goal.Hip);
			glm::vec3 bend = goal.Knee - goal.Hip;
			bend = glm::rotation(line, along) * (bend - line * glm::dot(bend, line));
			bend -= along * glm::dot(bend, along);
			if (glm::dot(bend, bend) < 1e-8f) // a straight leg: forward
				bend = glm::vec3(0.0f, 0.0f, 1.0f) - along * along.z;
			bend = glm::normalize(bend);

			const float near = (goal.Upper * goal.Upper - goal.Lower * goal.Lower + distance * distance) / (2.0f * distance);
			const glm::vec3 knee = hip + along * near + bend * std::sqrt(std::max(goal.Upper * goal.Upper - near * near, 0.0f));
			const glm::vec3 ankle = hip + along * distance;

			const glm::quat thigh = glm::rotation(glm::normalize(goal.Knee - goal.Hip), glm::normalize(knee - hip)) * goal.Thigh;
			const glm::quat calf = glm::rotation(glm::normalize(goal.Ankle - goal.Knee), glm::normalize(ankle - knee)) * goal.Calf;
			pose[static_cast<size_t>(leg.Thigh)].Rotation = glm::normalize(glm::inverse(ParentRotation(skeleton, globals, leg.Thigh)) * thigh);
			pose[static_cast<size_t>(leg.Calf)].Rotation = glm::normalize(glm::inverse(thigh) * calf);
			pose[static_cast<size_t>(leg.Foot)].Rotation = glm::normalize(glm::inverse(calf) * goal.Foot);
		}
	}

	void PlantBlend(const Skeleton& skeleton, const StrideRig& rig, const Pose& from, const Pose& to, float t, Pose& pose)
	{
		if (from.size() != skeleton.Nodes.size() || to.size() != from.size() || pose.size() != from.size())
			return;
		std::vector<glm::mat4> before, after, now;
		ComputeGlobalTransforms(skeleton, from, before);
		ComputeGlobalTransforms(skeleton, to, after);
		ComputeGlobalTransforms(skeleton, pose, now);
		const auto ankle = [&](const std::vector<glm::mat4>& globals, size_t leg) { return glm::vec3(globals[static_cast<size_t>(rig.Legs[leg].Foot)][3]); };
		const auto across = [&](size_t leg) {
			const glm::vec3 way = ankle(after, leg) - ankle(before, leg);
			return std::sqrt(way.x * way.x + way.z * way.z);
		};
		const size_t first = across(1) > across(0) ? 1 : 0;
		const auto soft = [](float x) { x = std::clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); };
		StrideAdjustment adjustment;
		for (size_t leg = 0; leg < 2; leg++)
		{
			const float step = soft(leg == first ? t * 2.0f : t * 2.0f - 1.0f);
			glm::vec3 place = glm::mix(ankle(before, leg), ankle(after, leg), step);
			place.y += std::min(across(leg) * s_StepLift, s_MaxLift) * 4.0f * step * (1.0f - step);
			adjustment.FootOffsets[leg] = place - ankle(now, leg);
		}
		ApplyStride(skeleton, rig, adjustment, pose);
	}

	bool IsFootDown(float phase, float contact, int foot)
	{
		const float step = phase + (foot == 1 ? 0.5f : 0.0f);
		return contact > 0.0f && step - std::floor(step) < contact;
	}

}
