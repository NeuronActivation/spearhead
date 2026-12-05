#ifndef SPEARHEAD_PAUSE_MENU_HH
#define SPEARHEAD_PAUSE_MENU_HH

#include "model_context.hh"

#include <spear/rendering/vulkan/texture/stb_texture.hh>
#include <spear/rendering/vulkan/ui/ui_renderer.hh>

#include <SDL3/SDL_keycode.h>

#include <array>
#include <memory>
#include <string>

namespace spearhead
{

/// Esc menu over a dimmed screen: resume, mouse sensitivity, volume and quit. Driven by the
/// keyboard: Up/Down select, Left/Right adjust, Enter picks, Esc resumes.
class PauseMenu
{
public:
    struct Settings
    {
        float sensitivity = 0.1f;
        /// 0 to 1.
        float volume = 0.8f;
    };

    enum class Action
    {
        None,
        Resume,
        /// A setting changed.
        Changed,
        Quit,
    };

    /// Draws into the HUD's renderer; create it after the HUD so it draws on top.
    PauseMenu(const ModelContext& context, spear::ui::vulkan::UIRenderer& renderer, const Settings& settings);

    void open();
    void close();
    bool isOpen() const
    {
        return m_open;
    }
    Action keyPressed(SDL_Keycode key);

    const Settings& getSettings() const
    {
        return m_settings;
    }

private:
    enum Item
    {
        Resume,
        Sensitivity,
        Volume,
        Quit,
        ItemCount,
    };

    std::string label(int item) const;
    void refresh();

    std::shared_ptr<spear::rendering::vulkan::STBTexture> m_backdropTexture;
    spear::ui::BaseQuad2D* m_backdrop = nullptr;
    spear::ui::BaseText* m_title = nullptr;
    std::array<spear::ui::BaseText*, ItemCount> m_items{};
    std::array<std::string, ItemCount> m_shown;
    Settings m_settings;
    int m_selected = Resume;
    bool m_open = false;
};

} // namespace spearhead

#endif
