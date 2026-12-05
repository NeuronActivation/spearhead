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

    /// Offset and tilt while aiming down the sights, lined up with the screen center.
    void setAimPose(const glm::vec3& offset, const glm::vec3& rotation)
    {
        m_aimOffset = offset;
        m_aimRotation = rotation;
    }
    /// 0 at the hip, 1 fully aimed. Aiming also steadies the bob and sway.
    void setAim(float aim)
    {
        m_aim = aim;
    }
    /// 0 in the hand, 1 dropped out of view (switching weapons).
    void setLowered(float lowered)
    {
        m_lowered = lowered;
    }
    /// Hidden items are not drawn (the holstered weapon).
    void setVisible(bool visible)
    {
        m_visible = visible;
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
    glm::vec3 m_aimOffset{0.0f, -0.3f, 1.6f};
    glm::vec3 m_aimRotation{0.0f, -90.0f, 0.0f};
    float m_aim = 0.0f;
    float m_lowered = 0.0f;
    bool m_visible = true;

    ItemMotion m_motion;
};

} // namespace spearhead

#endif
