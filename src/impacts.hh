#ifndef SPEARHEAD_IMPACTS_HH
#define SPEARHEAD_IMPACTS_HH

#include "model_context.hh"

#include <spear/rendering/smoke.hh>
#include <spear/rendering/vulkan/sprite_3d.hh>
#include <spear/scene.hh>

#include <glm/vec3.hpp>

#include <memory>
#include <random>
#include <vector>

namespace spearhead
{

/// What a shot leaves behind: sparks off steel, and a dust puff and a bullet hole on the range.
/// Every sprite is made up front and reused; add getObjects() to the scene once.
class Impacts
{
public:
    enum class Surface
    {
        /// Moving steel targets: sparks only, a hole would not follow the plate.
        Steel,
        /// The static range: dust and a hole.
        Ground,
    };

    Impacts(const ModelContext& context, spear::rendering::SmokeManager& smoke);

    /// normal is the surface normal at point, direction the shot's travel.
    void add(Surface surface, const glm::vec3& point, const glm::vec3& normal, const glm::vec3& direction);
    /// Moves the sparks and turns them to face the eye, ages the holes and dust.
    void update(float delta_time, const glm::vec3& eye);

    const spear::Scene::Container& getObjects() const
    {
        return m_objects;
    }

private:
    struct Spark
    {
        std::shared_ptr<spear::rendering::vulkan::Sprite3D> sprite;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float age = 0.0f;
        float life = 0.0f;
        float size = 0.0f;
    };

    struct Hole
    {
        std::shared_ptr<spear::rendering::vulkan::Sprite3D> sprite;
        glm::vec3 position{0.0f};
        glm::vec3 normal{0.0f, 1.0f, 0.0f};
        float roll = 0.0f;
        float size = 0.0f;
        float age = 0.0f;
        bool alive = false;
    };

    struct Dust
    {
        spear::rendering::SmokeManager::Id id = 0;
        float timer = 0.0f;
    };

    spear::rendering::SmokeManager& m_smoke;
    std::mt19937 m_random{4511};
    std::vector<Spark> m_sparks;
    std::vector<Hole> m_holes;
    std::vector<Dust> m_dust;
    size_t m_nextSpark = 0;
    size_t m_nextHole = 0;
    size_t m_nextDust = 0;
    spear::Scene::Container m_objects;
};

} // namespace spearhead

#endif
