#include "impacts.hh"

#include <spear/physics/bullet/object_data.hh>
#include <spear/rendering/vulkan/texture/stb_texture.hh>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace spearhead
{

namespace
{

constexpr size_t kSparkCount = 24;
constexpr size_t kHoleCount = 48;
constexpr size_t kDustCount = 3;
constexpr int kSparksPerHit = 6;
constexpr float kHoleLife = 25.0f;
// Seconds a dust emitter stays on: long enough to be simulated once and prime its particles.
constexpr float kDustBurst = 0.05f;
constexpr float kGravity = 30.0f;

constexpr int kTextureSize = 32;
// Sprite fragments below this alpha are discarded.
constexpr float kAlphaCutoff = 0.5f;

/// Radial RGBA texture; shade(r) gives the color and alpha at distance r (0 center, 1 edge).
template <typename Shade>
std::shared_ptr<spear::rendering::vulkan::STBTexture> radialTexture(const ModelContext& context, Shade shade)
{
    std::vector<unsigned char> pixels(kTextureSize * kTextureSize * 4);
    const float c = (kTextureSize - 1) * 0.5f;
    for (int y = 0; y < kTextureSize; ++y)
        for (int x = 0; x < kTextureSize; ++x)
        {
            const float r = std::hypot(x - c, y - c) / c;
            const glm::vec4 color = glm::clamp(shade(r, std::atan2(y - c, x - c)), 0.0f, 1.0f);
            for (int i = 0; i < 4; ++i)
                pixels[(y * kTextureSize + x) * 4 + i] = static_cast<unsigned char>(color[i] * 255.0f);
        }
    auto texture = std::make_shared<spear::rendering::vulkan::STBTexture>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue);
    texture->loadFromRGBA(pixels.data(), kTextureSize, kTextureSize);
    return texture;
}

std::shared_ptr<spear::rendering::vulkan::Sprite3D> makeSprite(
        const ModelContext& context, const std::shared_ptr<spear::rendering::vulkan::STBTexture>& texture,
        bool unlit)
{
    auto sprite = std::make_shared<spear::rendering::vulkan::Sprite3D>(
            context.device, context.physicalDevice, texture, context.descriptorPool, context.descriptorSetLayout,
            spear::physics::bullet::ObjectData({}, 0.0f, {}, glm::vec3(1.0f)));
    sprite->setAlphaCutoff(kAlphaCutoff);
    sprite->setUnlit(unlit);
    sprite->setDoubleSided(true);
    sprite->setCastsShadow(false);
    // Hidden until used: a zero matrix collapses the quad.
    sprite->setModel(glm::mat4(0.0f));
    return sprite;
}

/// Places a unit quad (facing +Z) at position, facing along normal, turned by roll radians.
glm::mat4 facing(const glm::vec3& position, const glm::vec3& normal, float roll, float size)
{
    const glm::vec3 z = glm::normalize(normal);
    const glm::vec3 reference = std::abs(z.y) < 0.95f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 x = glm::normalize(glm::cross(reference, z));
    const glm::vec3 y = glm::cross(z, x);
    glm::mat4 model(glm::vec4(x, 0.0f), glm::vec4(y, 0.0f), glm::vec4(z, 0.0f), glm::vec4(position, 1.0f));
    model = glm::rotate(model, roll, glm::vec3(0.0f, 0.0f, 1.0f));
    return glm::scale(model, glm::vec3(size));
}

} // namespace

Impacts::Impacts(const ModelContext& context, spear::rendering::SmokeManager& smoke)
    : m_smoke(smoke)
{
    // A hot white core fading to orange.
    auto spark_texture = radialTexture(context, [](float r, float)
                                       {
        const float heat = std::max(0.0f, 1.0f - r * 1.4f);
        return glm::vec4(1.0f, 0.75f + 0.25f * heat, 0.35f + 0.65f * heat * heat, 1.0f - r); });
    // A dark hole with a ragged, lighter rim of torn material.
    auto hole_texture = radialTexture(context, [](float r, float angle)
                                      {
        const float edge = 0.62f + 0.08f * std::sin(angle * 5.0f) + 0.05f * std::sin(angle * 11.0f + 1.3f);
        const float shade = r < 0.35f ? 0.03f : 0.03f + (r - 0.35f) * 0.35f;
        return glm::vec4(glm::vec3(shade), r < edge ? 1.0f : 0.0f); });

    for (size_t i = 0; i < kSparkCount; ++i)
    {
        m_sparks.push_back({makeSprite(context, spark_texture, true)});
        m_objects.push_back(m_sparks.back().sprite);
    }
    for (size_t i = 0; i < kHoleCount; ++i)
    {
        m_holes.push_back({makeSprite(context, hole_texture, false)});
        m_objects.push_back(m_holes.back().sprite);
    }
    for (size_t i = 0; i < kDustCount; ++i)
    {
        spear::rendering::SmokeEmitter dust;
        dust.enabled = false;
        dust.radius = 0.15f;
        dust.lifetime = 0.9f;
        dust.color = glm::vec3(0.62f, 0.55f, 0.43f);
        dust.opacity = 0.4f;
        dust.startSize = 0.15f;
        dust.endSize = 1.1f;
        dust.rate = 14.0f;
        dust.turbulence = 0.4f;
        m_dust.push_back({m_smoke.addEmitter(dust)});
    }
}

void Impacts::add(Surface surface, const glm::vec3& point, const glm::vec3& normal, const glm::vec3& direction)
{
    std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
    const glm::vec3 n = glm::length(normal) > 0.0f ? glm::normalize(normal) : -direction;

    if (surface == Surface::Steel)
    {
        // Sparks spray off the plate, mostly along the reflected shot.
        const glm::vec3 reflected = glm::reflect(glm::normalize(direction), n);
        for (int i = 0; i < kSparksPerHit; ++i)
        {
            auto& spark = m_sparks[m_nextSpark];
            m_nextSpark = (m_nextSpark + 1) % m_sparks.size();
            const glm::vec3 jitter(unit(m_random), unit(m_random), unit(m_random));
            spark.position = point + n * 0.05f;
            spark.velocity = glm::normalize(reflected + n * 0.5f + jitter * 0.8f) * (9.0f + 7.0f * unit(m_random));
            spark.age = 0.0f;
            spark.life = 0.16f + 0.08f * unit(m_random);
            spark.size = 0.1f + 0.04f * unit(m_random);
        }
        return;
    }

    auto& hole = m_holes[m_nextHole];
    m_nextHole = (m_nextHole + 1) % m_holes.size();
    hole.position = point + n * 0.02f;
    hole.normal = n;
    hole.roll = unit(m_random) * 3.14159265f;
    hole.size = 0.16f + 0.03f * unit(m_random);
    hole.age = 0.0f;
    hole.alive = true;
    hole.sprite->setModel(facing(hole.position, hole.normal, hole.roll, hole.size));

    auto& dust = m_dust[m_nextDust];
    m_nextDust = (m_nextDust + 1) % m_dust.size();
    if (auto* emitter = m_smoke.getEmitter(dust.id))
    {
        emitter->position = point + n * 0.1f;
        emitter->velocity = n * 2.2f + glm::vec3(0.0f, 0.8f, 0.0f);
        emitter->enabled = true;
    }
    dust.timer = kDustBurst;
}

void Impacts::update(float delta_time, const glm::vec3& eye)
{
    for (auto& spark : m_sparks)
    {
        if (spark.age >= spark.life)
            continue;
        spark.age += delta_time;
        if (spark.age >= spark.life)
        {
            spark.sprite->setModel(glm::mat4(0.0f));
            continue;
        }
        spark.velocity.y -= kGravity * delta_time;
        spark.position += spark.velocity * delta_time;
        const float shrink = 1.0f - spark.age / spark.life;
        spark.sprite->setModel(facing(spark.position, eye - spark.position, 0.0f, spark.size * shrink));
    }

    for (auto& hole : m_holes)
    {
        if (!hole.alive)
            continue;
        hole.age += delta_time;
        // Old holes shrink away over their last second.
        const float remaining = kHoleLife - hole.age;
        if (remaining <= 0.0f)
        {
            hole.alive = false;
            hole.sprite->setModel(glm::mat4(0.0f));
        }
        else if (remaining < 1.0f)
        {
            hole.sprite->setModel(facing(hole.position, hole.normal, hole.roll, hole.size * remaining));
        }
    }

    for (auto& dust : m_dust)
    {
        if (dust.timer <= 0.0f)
            continue;
        dust.timer -= delta_time;
        if (dust.timer <= 0.0f)
            if (auto* emitter = m_smoke.getEmitter(dust.id))
                emitter->enabled = false;
    }
}

} // namespace spearhead
