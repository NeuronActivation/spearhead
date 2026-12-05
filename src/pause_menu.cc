#include "pause_menu.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace spearhead
{

namespace
{

constexpr float kTop = 0.25f;
constexpr float kSpacing = 0.14f;
constexpr float kLeft = -0.3f;

constexpr float kSensitivityStep = 0.01f;
constexpr float kMinSensitivity = 0.02f;
constexpr float kMaxSensitivity = 0.5f;
constexpr float kVolumeStep = 0.1f;

} // namespace

PauseMenu::PauseMenu(const ModelContext& context, spear::ui::vulkan::UIRenderer& renderer,
                     const Settings& settings)
    : m_settings(settings)
{
    // One translucent black texel stretched over the screen.
    const unsigned char shade[4] = {0, 0, 0, 150};
    m_backdropTexture = std::make_shared<spear::rendering::vulkan::STBTexture>(
            context.device, context.physicalDevice, context.commandPool, context.graphicsQueue);
    m_backdropTexture->loadFromRGBA(shade, 1, 1);
    m_backdrop = &renderer.addQuad(m_backdropTexture, -1.0f, -1.0f, 0.0f, 0.0f);

    m_title = &renderer.addText(" ", kLeft, kTop + kSpacing * 1.4f);
    for (int i = 0; i < ItemCount; ++i)
        m_items[i] = &renderer.addText(" ", kLeft, kTop - kSpacing * static_cast<float>(i));
}

std::string PauseMenu::label(int item) const
{
    char value[32];
    switch (item)
    {
        case Resume:
            return "RESUME";
        case Sensitivity:
            std::snprintf(value, sizeof(value), "SENSITIVITY  < %.2f >", m_settings.sensitivity);
            return value;
        case Volume:
            std::snprintf(value, sizeof(value), "VOLUME  < %d%% >", static_cast<int>(std::lround(m_settings.volume * 100.0f)));
            return value;
        case Quit:
            return "QUIT";
    }
    return "";
}

void PauseMenu::refresh()
{
    // Every text change rebuilds a texture, so only touch what changed.
    for (int i = 0; i < ItemCount; ++i)
    {
        const std::string text = !m_open ? " " : (i == m_selected ? "> " : "  ") + label(i);
        if (text == m_shown[i])
            continue;
        m_shown[i] = text;
        m_items[i]->setString(text);
        m_items[i]->setColor(i == m_selected ? SDL_Color{255, 225, 120, 255} : SDL_Color{235, 235, 235, 255});
    }
}

void PauseMenu::open()
{
    if (m_open)
        return;
    m_open = true;
    m_selected = Resume;
    m_backdrop->setSize({2.0f, 2.0f});
    m_title->setString("PAUSED");
    refresh();
}

void PauseMenu::close()
{
    if (!m_open)
        return;
    m_open = false;
    m_backdrop->setSize({0.0f, 0.0f});
    m_title->setString(" ");
    refresh();
}

PauseMenu::Action PauseMenu::keyPressed(SDL_Keycode key)
{
    if (!m_open)
        return Action::None;

    int step = 0;
    switch (key)
    {
        case SDLK_ESCAPE:
            return Action::Resume;
        case SDLK_UP:
        case SDLK_W:
            m_selected = (m_selected + ItemCount - 1) % ItemCount;
            refresh();
            return Action::None;
        case SDLK_DOWN:
        case SDLK_S:
            m_selected = (m_selected + 1) % ItemCount;
            refresh();
            return Action::None;
        case SDLK_LEFT:
        case SDLK_A:
            step = -1;
            break;
        case SDLK_RIGHT:
        case SDLK_D:
            step = 1;
            break;
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_SPACE:
            if (m_selected == Resume)
                return Action::Resume;
            if (m_selected == Quit)
                return Action::Quit;
            return Action::None;
        default:
            return Action::None;
    }

    if (m_selected == Sensitivity)
        m_settings.sensitivity = std::clamp(m_settings.sensitivity + kSensitivityStep * static_cast<float>(step),
                                            kMinSensitivity, kMaxSensitivity);
    else if (m_selected == Volume)
        m_settings.volume = std::clamp(m_settings.volume + kVolumeStep * static_cast<float>(step), 0.0f, 1.0f);
    else
        return Action::None;
    refresh();
    return Action::Changed;
}

} // namespace spearhead
