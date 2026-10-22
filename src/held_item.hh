#ifndef STONER_SIM_HELD_ITEM_HH
#define STONER_SIM_HELD_ITEM_HH

#include <spear/rendering/vulkan/model/gltf_model.hh>

#include <glm/glm.hpp>

#include <string>

namespace stoner
{

/// Walk bob for a held item. Presentation only: update once per frame, never per draw.
struct ItemMotion
{
    float phase = 0.0f;
    glm::vec3 bob{0.0f};

    /// walk_speed is the player's full walking speed in units per second.
    void update(float dt, const glm::vec3& velocity, bool grounded, float walk_speed);
};

/// glTF model drawn in the player's hand: fixed in view space in front of the camera,
/// like nx-3D's first-person gun.
class HeldItem : public spear::rendering::vulkan::GLTFModel
{
public:
    /// The model is centered on its bounding box and scaled so its height is item_height.
    HeldItem(VkDevice device,
             VkPhysicalDevice physDevice,
             VkCommandPool commandPool,
             VkQueue graphicsQueue,
             const std::string& file_path,
             VkDescriptorPool descriptorPool,
             VkDescriptorSetLayout descriptorSetLayout,
             float item_height);

    void render(spear::Camera& camera) override;

    /// Offset from the camera (right, up, forward). Keep forward above about 2: the camera's
    /// projection maps closer points outside Vulkan's depth range, so they are clipped.
    void setViewOffset(const glm::vec3& offset)
    {
        m_viewOffset = offset;
    }
    /// Tilt in degrees around the view's x, y and z axes.
    void setViewRotation(const glm::vec3& rotation)
    {
        m_viewRotation = rotation;
    }

    void updateAnimation(float delta_time, const glm::vec3& velocity, bool grounded, float walk_speed)
    {
        m_motion.update(delta_time, velocity, grounded, walk_speed);
    }

private:
    float m_modelScale = 1.0f;
    glm::vec3 m_modelCenter{0.0f};

    glm::vec3 m_viewOffset{0.75f, -0.45f, 2.6f};
    glm::vec3 m_viewRotation{-6.0f, 20.0f, -8.0f};

    ItemMotion m_motion;
};

} // namespace stoner

#endif
