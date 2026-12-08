/**
 * \file renderer/gpu_structs.hpp
 **/
#ifndef OTHER_RENDERER_RENDERER_GPU_STRUCTS_HPP
#define OTHER_RENDERER_RENDERER_GPU_STRUCTS_HPP

#include <glm/glm.hpp>

#include "core/defines.hpp"

#include "model/animation_limits.hpp"

#include "glm/fwd.hpp"

namespace other {
  namespace gpu {

    enum material_type : int {
      MATERIAL_LAMBERTIAN = 0,
      MATERIAL_METAL,
      MATERIAL_DIELECTRIC,

      MATERIAL_NUM_TYPES,
      INVALID_MATERIAL = -1
    };

    enum shape_type : int {
      SHAPE_SPHERE = 0,
      SHAPE_PLANE,
      SHAPE_TRIANGLE,
      SHAPE_CUBE,

      SHAPE_NUM_TYPES,
      INVALID_SHAPE = -1
    };

    constexpr static inline size_t kGpuAlignment = 16;
#ifdef OTHER_ENVIRONMENT_WINDOWS
  #define GPU_ALIGN __declspec(align(gpu::kGpuAlignment))
#elif defined(OTHER_ENVIRONMENT_LINUX) || defined(OTHER_ENVIRONMENT_MACOS)
  #define GPU_ALIGN alignas(gpu::kGpuAlignment)
#else
  #error "Unsupported environment for GPU alignment."
#endif

    /// one thing drawn this frame, as the shaders' instance_buffer has it (std430, 96 bytes).
    ///  place: x = the first matrix of its pose in the frame's palettes, y = how many joints
    ///  (0 is not posed), z = which of the frame's materials it is drawn with, w = kUnshadowed
    ///  for one no shadow falls on
    struct instance {
      glm::mat4 model{ 1.f };
      glm::vec4 tint{ 1.f };
      glm::ivec4 place{ 0 };

      constexpr static inline int32_t kUnshadowed = 1;
    };
    static_assert(sizeof(instance) == 96, "the shaders' instance_buffer is a mat4, a vec4 and an ivec4 an instance");

    GPU_ALIGN struct lambertian {
      glm::vec3 albedo;
    };

    GPU_ALIGN struct metal {
      glm::vec3 albedo;
      real_t fuzziness = 0.0f;
    };

    GPU_ALIGN struct dielectric {
      glm::vec3 albedo;
      real_t refraction_index = 1.0f;
    };

    constexpr size_t kMaxLambertian = 100;
    GPU_ALIGN struct lambertian_buffer {
      lambertian materials[kMaxLambertian];
    };

    constexpr size_t kMaxMetal = 100;
    GPU_ALIGN struct metal_buffer {
      metal materials[kMaxMetal];
    };

    constexpr size_t kMaxDielectric = 100;
    GPU_ALIGN struct dielectric_buffer {
      dielectric materials[kMaxDielectric];
    };

    GPU_ALIGN struct sphere {
      glm::vec3 position;
      real_t radius;
    };

    constexpr size_t kMaxSpheres = 100;
    GPU_ALIGN struct sphere_buffer {
      sphere spheres[kMaxSpheres];
    };

    GPU_ALIGN struct shape {
      shape_type type = INVALID_SHAPE;
      int shape_index = -1;
    };

    GPU_ALIGN struct object {
      shape sh;
      int material_index = -1;
    };

    constexpr size_t kMaxObjects = 100;
    GPU_ALIGN struct object_buffer {
      object objects[kMaxObjects];
    };

    /// a light as the shaders read it (std430): four rows of four numbers
    GPU_ALIGN struct light {
      glm::vec4 position = glm::vec4(0.f);   //< where a point or a spot light is
      /// TOWARDS a directional light; the way a spot light shines. w, the view's to say: one
      ///  more than which of the lamps' shadow maps is its own, 0 for a light with none
      glm::vec4 direction = glm::vec4(0.f);
      glm::vec4 color = glm::vec4(0.f);      //< rgb, as strong as it is
      float range = 0.f;                     //< where a point or a spot light has come to nothing
      float cone_edge = 0.f;                 //< a spot light's: the cosine of half its cone's width
      float cone_scale = 0.f;                //< one over (the cosine of half its full-strength part - cone_edge)
      float light_type = 0.f;                //< a float is the easier to read on the gpu

      constexpr static inline float kPoint = 1.0f;
      constexpr static inline float kDirection = 2.0f;
      constexpr static inline float kSpot = 3.0f;
    };
    static_assert(sizeof(light) == 64, "a light is four rows of four numbers, as basic-lighting.glsl has it");

    /// how many lights the shaders are given: a scene's lights past this many are not drawn
    constexpr size_t kMaxLights = 256;
    GPU_ALIGN struct light_buffer {
      light lights[kMaxLights];
    };

    GPU_ALIGN struct simulation_environment_buffer {
      /// xyz = unit vector TO sun, w = angular radius in radians. what a scene that says
      ///  nothing of its sky is given is a clear day: the sun high and to one side, so that
      ///  things have a lit side and a shadow beside them, a little larger than the real
      ///  one so that it is more than a pixel of the sky; a blue sky paling to the horizon;
      ///  and ground of no particular colour
      constexpr static inline float kSunAngularRadius = 0.02f;
      glm::vec4 sun_direction = glm::vec4(0.36f, 0.82f, 0.45f, kSunAngularRadius);
      glm::vec4 sun_color = glm::vec4(1.f, 0.95f, 0.86f, 1.6f);       //< rgb = radiance, w = intensity scale
      glm::vec4 ambient_color = glm::vec4(0.f);                       //< rgb = average of all nearby light sources, w = intensity scale
      glm::vec4 zenith_color = glm::vec4(0.2f, 0.38f, 0.72f, 1.0f);   //< rgb = color, w = turbidity
      glm::vec4 horizon_color = glm::vec4(0.72f, 0.8f, 0.88f, 1.0f);  //< rgb = color, w = padding
      glm::vec4 ground_color = glm::vec4(0.3f, 0.28f, 0.26f, 1.0f);   //< rgb = color, w = padding
      glm::vec4 world_min = glm::vec4(0.f);                           //< AABB min, w = padding
      glm::vec4 world_max = glm::vec4(0.f);                           //< AABB max, w = exposure
    };

    GPU_ALIGN struct camera_data {
      glm::vec4 position;
      glm::vec4 forward;

      // near & far clip, defocus angle, padding
      glm::vec4 camera_features;

      glm::vec4 defocus_disk_u;  /// horizontal
      glm::vec4 defocus_disk_v;  // vertical

      glm::mat4 view_matrix;
      glm::mat4 projection_matrix;
    };

    GPU_ALIGN struct scene_metadata {
      glm::vec4 window_size;

      /// x = num_spheres, y = num_objects, z = num_materials, w = padding
      glm::ivec4 object_data;

      int samples_per_pixel = 100;
      int max_depth = 50;
      int frame_index = 0;
    };

    GPU_ALIGN struct ray_gen_data {
      glm::vec4 pixel00_loc;
      glm::vec4 pixel_delta_u;
      glm::vec4 pixel_delta_v;
    };

  }  // namespace gpu
}  // namespace other

#endif  // OTHER_RENDERER_RENDERER_GPU_STRUCTS_HPP