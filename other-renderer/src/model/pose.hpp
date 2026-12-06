/**
 * \file model/pose.hpp
 **/
#ifndef OTHER_RENDERER_MODEL_POSE_HPP
#define OTHER_RENDERER_MODEL_POSE_HPP

#include <span>

#include "model/animation_clip.hpp"
#include "model/skeleton.hpp"

namespace other {

  /// local-space TRS per joint, index-aligned with skeleton::joints
  struct pose {
    ostd::vector<glm::vec3> positions;
    ostd::vector<glm::quat> rotations;
    ostd::vector<glm::vec3> scales;

    void reset_to_bind(const skeleton& skel);  /// sizes + fills from the joint bind TRS
    size_t size() const { return positions.size(); }
  };

  /// track index -> joint index, resolved once per (clip, skeleton) pair;
  ///  -1 = the clip track has no joint in this skeleton
  struct clip_binding {
    ostd::vector<int16_t> joint_of_track;
    /// the clip's serial when this was built
    uint64_t clip_serial = 0;

    void build(const animation_clip& clip, const skeleton& skel);
    /// false for a clip that was put under its name again since: its address says nothing
    bool built_for(const animation_clip& clip) const { return clip_serial == clip.serial && joint_of_track.size() == clip.joint_tracks.size(); }
  };

  /// where a script holds a joint, over what its clip or graph gives it. by the joint's
  ///  name, so that it is the same joint when the object is given another model
  struct joint_hold {
    natural_t joint_name_hash = 0;
    bool position_held = false;
    bool rotation_held = false;
    bool scale_held = false;
    /// in the space of the joint's parent, as a pose is
    glm::vec3 position{ 0.f };
    glm::quat rotation{ 1.f, 0.f, 0.f, 0.f };
    glm::vec3 scale{ 1.f };
    /// 0 is the pose as it was, 1 is what is held
    float weight = 1.f;
  };

  /// each held part is mixed into the pose by its weight. a joint the skeleton has not
  ///  is passed over
  void apply_joint_holds(const skeleton& skel, std::span<const joint_hold> held, pose& p);

  /// where a joint is in the model's own space, the one its vertices are drawn in
  glm::mat4 joint_model_transform(const skeleton& skel, const pose& p, size_t joint);

  /// bound tracks overwrite their joint's TRS; unbound joints keep whatever @p out holds
  ///  (reset_to_bind first for a full-body sample). time clamps to key range; wrapping is caller's policy
  void sample_clip(const animation_clip& clip, const clip_binding& binding, float time, pose& out);

  /// component-wise lerp (positions/scales) + normalized slerp (rotations); a and b
  ///  must be the same size, @p out is resized (aliasing a or b is fine)
  void blend_poses(const pose& a, const pose& b, float alpha, pose& out);

  /// model-space walk (single forward pass - parents precede children), each palette
  ///  entry = root_transform * model_space * inverse_bind
  void build_palette(const skeleton& skel, const pose& p, std::span<glm::mat4> out_palette);

}  // namespace other

#endif  // OTHER_RENDERER_MODEL_POSE_HPP
