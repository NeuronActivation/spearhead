#include "steel_target.hh"

#include <spear/physics/bullet/object_data.hh>

#include <glm/gtc/matrix_transform.hpp>

#include <cmath>

namespace spearhead
{

namespace
{

// Plate collision box relative to the base, matching tools/build_range.py: a 2 x 3.2 unit plate
// standing 2.05 units above the floor.
const glm::vec3 kPlateCenter(0.0f, 3.65f, 0.0f);
const glm::vec3 kPlateHalfExtents(1.0f, 1.6f, 0.15f);

constexpr float kDownSeconds = 2.5f;

} // namespace

SteelTarget::SteelTarget(const ModelContext& context,
                         const std::string& file_path,
                         std::shared_ptr<btDiscreteDynamicsWorld> world,
                         const glm::vec3& base,
                         const Sounds& sounds,
                         float travel,
                         float period)
    : GLTFModel(context.device, context.physicalDevice, context.commandPool, context.graphicsQueue, file_path,
                context.descriptorPool, context.descriptorSetLayout,
                spear::physics::bullet::ObjectData(world, 0.0f, base + kPlateCenter, kPlateHalfExtents)),
      m_world(std::move(world)),
      m_sounds(sounds),
      m_base(base),
      m_position(base),
      m_travel(travel),
      m_period(period)
{
    // Kinematic: moved by code, never by the solver.
    auto* body = getRigidBody();
    body->setCollisionFlags(body->getCollisionFlags() | btCollisionObject::CF_KINEMATIC_OBJECT);
    body->setActivationState(DISABLE_DEACTIVATION);
    if (auto* animator = getAnimator())
        animator->play("Idle");
    place();
}

void SteelTarget::place()
{
    // The physics object constructor scaled the model by the box size; draw it unscaled.
    setModel(glm::translate(glm::mat4(1.0f), m_position));

    btTransform transform;
    transform.setIdentity();
    const glm::vec3 center = m_position + kPlateCenter;
    transform.setOrigin(btVector3(center.x, center.y, center.z));
    auto* body = getRigidBody();
    body->setWorldTransform(transform);
    body->getMotionState()->setWorldTransform(transform);
    if (m_state == State::Up)
        m_world->updateSingleAabb(body);
}

bool SteelTarget::hit()
{
    if (m_state != State::Up)
        return false;
    m_state = State::Down;
    m_timer = kDownSeconds;
    m_world->removeRigidBody(getRigidBody());
    if (auto* animator = getAnimator())
        animator->play("Hit");
    if (m_sounds.hit)
        m_sounds.hit->playAt(m_position + kPlateCenter);
    return true;
}

void SteelTarget::reset()
{
    if (m_state == State::Down)
        m_timer = 0.0f;
}

void SteelTarget::update(float delta_time)
{
    m_clock += delta_time;
    if (m_travel != 0.0f && m_state == State::Up)
    {
        const float phase = m_clock * 6.28318530718f / m_period;
        m_position = m_base + glm::vec3(std::sin(phase) * m_travel, 0.0f, 0.0f);
    }

    // Without auto reset the timer waits for reset().
    if (m_autoReset)
        m_timer -= delta_time;
    auto* animator = getAnimator();
    if (m_state == State::Down && m_timer <= 0.0f)
    {
        m_state = State::Rising;
        if (animator)
            animator->play("Reset");
        if (m_sounds.reset)
            m_sounds.reset->playAt(m_position + kPlateCenter);
    }
    else if (m_state == State::Rising && (!animator || !animator->isPlaying()))
    {
        m_state = State::Up;
        m_world->addRigidBody(getRigidBody());
    }

    place();
    updateAnimation(delta_time);
}

} // namespace spearhead
