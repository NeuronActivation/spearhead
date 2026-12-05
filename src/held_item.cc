#include "held_item.hh"

#include <spear/animation/animator.hh>
#include <spear/model/gltf_loader.hh>
#include <spear/physics/bullet/object_data.hh>
#include <spear/rendering/vulkan/frame_context.hh>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace spearhead
{

void ItemMotion::update(float dt, const glm::vec3& velocity, bool grounded, float walk_speed)
{
    if (!std::isfinite(dt) || dt <= 0.0f)
        return;
    const float speed = glm::length(glm::vec2(velocity.x, velocity.z));
    glm::vec3 target(0.0f);
    // Ignore tiny drift, vertical motion and teleports.
    if (grounded && std::isfinite(speed) && speed > walk_speed * 0.05f && speed < walk_speed * 5.0f)
    {
        constexpr float tau = 6.28318530718f;
        const float pace = std::min(speed / walk_speed, 1.0f);
        phase = std::fmod(phase + dt * tau * 1.5f * pace, tau);
        target.x = std::sin(phase) * 0.025f * pace;
        target.y = std::cos(phase * 2.0f) * 0.018f * pace;
    }
    bob += (target - bob) * (1.0f - std::exp(-12.0f * dt));
    // Sway springs back to the center.
    sway *= std::exp(-10.0f * dt);
}

void ItemMotion::look(float dx, float dy)
{
    constexpr float strength = 0.0009f;
    constexpr float limit = 0.06f;
    sway.x = std::clamp(sway.x - dx * strength, -limit, limit);
    sway.y = std::clamp(sway.y + dy * strength, -limit, limit);
}

HeldItem::HeldItem(const ModelContext& context, const std::string& file_path, float item_height)
    : GLTFModel(context.device, context.physicalDevice, context.commandPool, context.graphicsQueue, file_path,
                context.descriptorPool, context.descriptorSetLayout,
                spear::physics::bullet::ObjectData({}, 0.0f, {}, glm::vec3(1.0f)))
{
    // Fit the model's bounding box: centered on the hand, item_height tall.
    spear::GLTFLoader loader;
    if (!loader.load(file_path, false))
        return;
    glm::vec3 low(std::numeric_limits<float>::max());
    glm::vec3 high(std::numeric_limits<float>::lowest());
    spear::animation::Animator pose(loader.getSkeleton());
    pose.play("Idle");
    for (const auto& material : loader.getMaterials())
    {
        auto vertices = material.vertices;
        spear::animation::skinVertices(material.vertices, pose.getJointMatrices(), vertices);
        for (const auto& vertex : vertices)
        {
            low = glm::min(low, vertex.position);
            high = glm::max(high, vertex.position);
        }
    }
    if (high.y > low.y)
    {
        m_modelCenter = (low + high) * 0.5f;
        m_modelScale = item_height / (high.y - low.y);
    }
    if (auto* animator = getAnimator())
        animator->play("Idle");
}

void HeldItem::render(spear::Camera& camera)
{
    auto& frame = spear::rendering::vulkan::g_frameContext;
    if (frame.shadowPass || !m_visible)
        return;

    // Draw directly in camera space, so the item stays steady in the hand however the player
    // moves or turns. Positive forward distance becomes view-space -Z.
    const float steadiness = 1.0f - 0.8f * m_aim;
    glm::vec3 offset = glm::mix(m_viewOffset, m_aimOffset, m_aim) +
                       (m_motion.bob + glm::vec3(m_motion.sway, 0.0f)) * steadiness;
    // Lowered items drop below the screen and tip forward.
    offset.y -= 0.7f * m_lowered;
    offset.z = -offset.z;
    glm::vec3 rotation = glm::mix(m_viewRotation, m_aimRotation, m_aim);
    rotation.x -= 35.0f * m_lowered;
    glm::mat4 model = glm::translate(glm::mat4(1.0f), offset);
    model = glm::rotate(model, glm::radians(rotation.x), glm::vec3(1.0f, 0.0f, 0.0f));
    model = glm::rotate(model, glm::radians(rotation.y), glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::rotate(model, glm::radians(rotation.z), glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::scale(model, glm::vec3(m_modelScale));
    model = glm::translate(model, -m_modelCenter);
    setModel(model);

    // A camera at the origin with the player's field of view and aspect ratio.
    const glm::mat4 projection = camera.getProjectionMatrix();
    const float fov = glm::degrees(2.0f * std::atan(1.0f / projection[1][1]));
    spear::Camera view_camera(glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f), -90.0f, 0.0f, 0.0f, 0.0f, fov);
    view_camera.setAspectRatio(projection[1][1] / projection[0][0]);

    // The view model flag makes the textured shader skip world-space lighting.
    frame.viewModel = true;
    GLTFModel::render(view_camera);
    frame.viewModel = false;
}

} // namespace spearhead
