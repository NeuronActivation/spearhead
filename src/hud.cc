#include "hud.hh"

#include <cmath>
#include <vector>

namespace spearhead
{

namespace
{

constexpr int kCrosshairSize = 64;
// Crosshair height in normalized device coordinates.
constexpr float kCrosshairExtent = 0.07f;

/// White shape with a dark outline; inside(x, y, grow) tests a pixel against the shape grown
/// by grow pixels.
template <typename Inside>
std::vector<unsigned char> outlinedPixels(Inside inside)
{
    std::vector<unsigned char> pixels(kCrosshairSize * kCrosshairSize * 4, 0);
    for (int y = 0; y < kCrosshairSize; ++y)
    {
        for (int x = 0; x < kCrosshairSize; ++x)
        {
            unsigned char* p = &pixels[(y * kCrosshairSize + x) * 4];
            if (inside(static_cast<float>(x), static_cast<float>(y), 0.0f))
            {
                p[0] = p[1] = p[2] = 235;
                p[3] = 230;
            }
            else if (inside(static_cast<float>(x), static_cast<float>(y), 1.2f))
            {
                p[3] = 150;
            }
        }
    }
    return pixels;
}

/// Four ticks around a gap and a center dot.
std::vector<unsigned char> crosshairPixels()
{
    const float c = (kCrosshairSize - 1) * 0.5f;
    return outlinedPixels([c](float x, float y, float grow)
                          {
        const float dx = std::abs(x - c);
        const float dy = std::abs(y - c);
        const bool tick = (dx <= 1.5f + grow && dy >= 8.0f - grow && dy <= 26.0f + grow) ||
                          (dy <= 1.5f + grow && dx >= 8.0f - grow && dx <= 26.0f + grow);
        const bool dot = dx * dx + dy * dy <= (1.8f + grow) * (1.8f + grow);
        return tick || dot; });
}

/// Four diagonal ticks between the crosshair's.
std::vector<unsigned char> hitMarkerPixels()
{
    const float c = (kCrosshairSize - 1) * 0.5f;
    return outlinedPixels([c](float x, float y, float grow)
                          {
        // Distance across and along the nearest diagonal.
        const float dx = std::abs(x - c);
        const float dy = std::abs(y - c);
        const float across = std::abs(dx - dy) * 0.70710678f;
        const float along = (dx + dy) * 0.70710678f;
        return across <= 1.6f + grow && along >= 9.0f - grow && along <= 20.0f + grow; });
}

} // namespace

Hud::Hud(const ModelContext& context, const std::string& font_path, float aspect_ratio)
    : m_renderer(context.device, context.physicalDevice, context.commandPool, context.graphicsQueue,
                 context.descriptorPool, context.descriptorSetLayout, font_path, 40, 0.0016f)
{
    m_crosshairTexture = std::make_shared<spear::rendering::vulkan::STBTexture>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue);
    m_crosshairTexture->loadFromRGBA(crosshairPixels().data(), kCrosshairSize, kCrosshairSize);
    m_crosshair = &m_renderer.addQuad(m_crosshairTexture, 0.0f, 0.0f, 0.0f, 0.0f);
    m_hitMarkerTexture = std::make_shared<spear::rendering::vulkan::STBTexture>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue);
    m_hitMarkerTexture->loadFromRGBA(hitMarkerPixels().data(), kCrosshairSize, kCrosshairSize);
    m_hitMarker = &m_renderer.addQuad(m_hitMarkerTexture, 0.0f, 0.0f, 0.0f, 0.0f);
    setAspectRatio(aspect_ratio);

    m_ammo = &m_renderer.addText(" ", 0.62f, -0.92f);
    m_score = &m_renderer.addText(" ", -0.95f, 0.84f);
    m_status = &m_renderer.addText(" ", 0.0f, 0.72f);
    m_status->setColor({255, 225, 120, 255});
    auto& hint = m_renderer.addText("LMB fire  RMB aim  R reload  1/2 weapon  T drill  Esc menu", -0.95f, -0.92f);
    hint.setScale(0.0009f);
    hint.setColor({220, 220, 220, 255});
}

void Hud::setAspectRatio(float aspect_ratio)
{
    m_aspectRatio = aspect_ratio;
    const float width = kCrosshairExtent / m_aspectRatio;
    const glm::vec2 position(-width * 0.5f, -kCrosshairExtent * 0.5f);
    m_crosshair->setPosition(position);
    m_hitMarker->setPosition(position);
    showQuad(*m_crosshair, m_crosshairVisible);
    showQuad(*m_hitMarker, m_hitMarkerTime > 0.0f);
}

void Hud::showQuad(spear::ui::BaseQuad2D& quad, bool visible)
{
    // Hidden quads are collapsed to nothing. Every change waits for the GPU, so only on changes.
    quad.setSize(visible ? glm::vec2(kCrosshairExtent / m_aspectRatio, kCrosshairExtent) : glm::vec2(0.0f));
}

void Hud::setCrosshairVisible(bool visible)
{
    if (visible == m_crosshairVisible)
        return;
    m_crosshairVisible = visible;
    showQuad(*m_crosshair, visible);
}

void Hud::flashHitMarker()
{
    if (m_hitMarkerTime <= 0.0f)
        showQuad(*m_hitMarker, true);
    m_hitMarkerTime = 0.15f;
}

void Hud::update(float delta_time)
{
    if (m_hitMarkerTime <= 0.0f)
        return;
    m_hitMarkerTime -= delta_time;
    if (m_hitMarkerTime <= 0.0f)
        showQuad(*m_hitMarker, false);
}

void Hud::setStatus(const std::string& status)
{
    if (status == m_statusString)
        return;
    m_statusString = status;
    // An empty string would leave the old texture in place.
    m_status->setString(status.empty() ? " " : status);
    m_status->setPosition({-m_status->getSize().x * 0.5f, 0.72f});
}

void Hud::setAmmo(int rounds, bool reloading)
{
    const std::string text = reloading ? "RELOADING" : std::to_string(rounds) + " | inf";
    if (text == m_ammoString)
        return;
    m_ammoString = text;
    m_ammo->setString(text);
    m_ammo->setColor(rounds == 0 && !reloading ? SDL_Color{240, 80, 60, 255} : SDL_Color{245, 235, 210, 255});
}

void Hud::setScore(int hits, int shots)
{
    const int accuracy = shots > 0 ? (hits * 100 + shots / 2) / shots : 0;
    const std::string text = "HITS " + std::to_string(hits) + "   SHOTS " + std::to_string(shots) + "   " +
                             std::to_string(accuracy) + "%";
    if (text == m_scoreString)
        return;
    m_scoreString = text;
    m_score->setString(text);
}

} // namespace spearhead
