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

/// Four ticks around a gap and a center dot, white with a dark outline.
std::vector<unsigned char> crosshairPixels()
{
    std::vector<unsigned char> pixels(kCrosshairSize * kCrosshairSize * 4, 0);
    const float c = (kCrosshairSize - 1) * 0.5f;
    auto inside = [c](float x, float y, float grow)
    {
        const float dx = std::abs(x - c);
        const float dy = std::abs(y - c);
        const bool tick = (dx <= 1.5f + grow && dy >= 8.0f - grow && dy <= 26.0f + grow) ||
                          (dy <= 1.5f + grow && dx >= 8.0f - grow && dx <= 26.0f + grow);
        const bool dot = dx * dx + dy * dy <= (1.8f + grow) * (1.8f + grow);
        return tick || dot;
    };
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

} // namespace

Hud::Hud(const ModelContext& context, const std::string& font_path, float aspect_ratio)
    : m_renderer(context.device, context.physicalDevice, context.commandPool, context.graphicsQueue,
                 context.descriptorPool, context.descriptorSetLayout, font_path, 40, 0.0016f)
{
    m_crosshairTexture = std::make_shared<spear::rendering::vulkan::STBTexture>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue);
    const auto pixels = crosshairPixels();
    m_crosshairTexture->loadFromRGBA(pixels.data(), kCrosshairSize, kCrosshairSize);
    m_crosshair = &m_renderer.addQuad(m_crosshairTexture, 0.0f, 0.0f, 0.0f, 0.0f);
    setAspectRatio(aspect_ratio);

    m_ammo = &m_renderer.addText(" ", 0.62f, -0.92f);
    m_score = &m_renderer.addText(" ", -0.95f, 0.84f);
    auto& hint = m_renderer.addText("LMB fire   R reload   WASD move   Esc quit", -0.95f, -0.92f);
    hint.setScale(0.0009f);
    hint.setColor({220, 220, 220, 255});
}

void Hud::setAspectRatio(float aspect_ratio)
{
    const float width = kCrosshairExtent / aspect_ratio;
    m_crosshair->setPosition({-width * 0.5f, -kCrosshairExtent * 0.5f});
    m_crosshair->setSize({width, kCrosshairExtent});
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
