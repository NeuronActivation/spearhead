#ifndef SPEARHEAD_STEEL_TARGET_HH
#define SPEARHEAD_STEEL_TARGET_HH

#include "model_context.hh"

#include <spear/audio/audio.hh>
#include <spear/rendering/vulkan/model/gltf_model.hh>

#include <btBulletDynamicsCommon.h>
#include <glm/vec3.hpp>

#include <memory>
#include <string>

namespace spearhead
{

/// Steel popper: falls back when shot and springs up again a few seconds later. Its physics
/// body covers the plate and leaves the world while the plate is down, so shots pass over it.
class SteelTarget : public spear::rendering::vulkan::GLTFModel
{
public:
    struct Sounds
    {
        spear::audio::Sound* hit = nullptr;
        spear::audio::Sound* reset = nullptr;
    };

    /// base is where the stand touches the floor. A non-zero travel moves the target side to
    /// side by up to that many units, one cycle every period seconds.
    SteelTarget(const ModelContext& context,
                const std::string& file_path,
                std::shared_ptr<btDiscreteDynamicsWorld> world,
                const glm::vec3& base,
                const Sounds& sounds,
                float travel = 0.0f,
                float period = 4.0f);

    void update(float delta_time);
    /// Knocks the target down. Returns false if it was already down.
    bool hit();
    /// Targets spring back up on their own a few seconds after a hit, unless this is off.
    void setAutoReset(bool auto_reset)
    {
        m_autoReset = auto_reset;
    }
    /// Raises a downed target now.
    void reset();

    bool isUp() const
    {
        return m_state == State::Up;
    }
    glm::vec3 getBase() const
    {
        return m_position;
    }

private:
    enum class State
    {
        Up,
        Down,
        Rising,
    };

    void place();

    std::shared_ptr<btDiscreteDynamicsWorld> m_world;
    Sounds m_sounds;
    glm::vec3 m_base;
    glm::vec3 m_position;
    float m_travel;
    float m_period;
    float m_clock = 0.0f;
    float m_timer = 0.0f;
    State m_state = State::Up;
    bool m_autoReset = true;
};

} // namespace spearhead

#endif
