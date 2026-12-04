#ifndef SPEARHEAD_HELD_ITEM_HH
#define SPEARHEAD_HELD_ITEM_HH

#include "model_context.hh"

#include <spear/rendering/vulkan/model/gltf_model.hh>

#include <glm/glm.hpp>

#include <string>

namespace spearhead
{

/// Walk bob and look sway for a held item. Presentation only: update once per frame, never per draw.
struct ItemMotion
{
    float phase = 0.0f;
    glm::vec3 bob{0.0f};
    /// Lags behind mouse look: x right, y up, in view-space units.
    glm::vec2 sway{0.0f};

    /// walk_speed is the player's full walking speed in units per second.
    void update(float dt, const glm::vec3& velocity, bool grounded, float walk_speed);
    /// Mouse motion in pixels since the last frame.
    void look(float dx, float dy);
};

/// glTF model drawn in the player's hand: fixed in view space in front of the camera. Animated
/// files are fitted to their Idle pose, so hidden parts (ejected casings, flashes) do not count.
class HeldItem : public spear::rendering::vulkan::GLTFModel
{
public:
    /// The model is centered on its bounding box and scaled so its height is item_height.
    HeldItem(const ModelContext& context, const std::string& file_path, float item_height);

    void render(spear::Camera& camera) override;

    /// Offset from the camera (right, up, forward). Keep the whole model beyond the camera's near
    /// plane (1 unit), or its back is cut open.
    void setViewOffset(const glm::vec3& offset)
    {
        m_viewOffset = offset;
    }
    /// Tilt in degrees around the view's x, y and z axes.
    void setViewRotation(const glm::vec3& rotation)
    {
        m_viewRotation = rotation;
    }

    ItemMotion& getMotion()
    {
        return m_motion;
    }

private:
    float m_modelScale = 1.0f;
    glm::vec3 m_modelCenter{0.0f};

    glm::vec3 m_viewOffset{0.52f, -0.44f, 1.75f};
    glm::vec3 m_viewRotation{-6.0f, 20.0f, -8.0f};

    ItemMotion m_motion;
};

} // namespace spearhead

#endif
