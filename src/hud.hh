#ifndef SPEARHEAD_HUD_HH
#define SPEARHEAD_HUD_HH

#include "model_context.hh"

#include <spear/rendering/vulkan/texture/stb_texture.hh>
#include <spear/rendering/vulkan/ui/ui_renderer.hh>

#include <memory>
#include <string>

namespace spearhead
{

/// Crosshair, ammo counter, score and a controls hint. Texts are only rebuilt when they change.
class Hud
{
public:
    Hud(const ModelContext& context, const std::string& font_path, float aspect_ratio);

    spear::ui::vulkan::UIRenderer& getRenderer()
    {
        return m_renderer;
    }

    void setAmmo(int rounds, bool reloading);
    void setScore(int hits, int shots);
    void setAspectRatio(float aspect_ratio);

private:
    spear::ui::vulkan::UIRenderer m_renderer;
    std::shared_ptr<spear::rendering::vulkan::STBTexture> m_crosshairTexture;
    spear::ui::BaseQuad2D* m_crosshair = nullptr;
    spear::ui::BaseText* m_ammo = nullptr;
    spear::ui::BaseText* m_score = nullptr;
    std::string m_ammoString;
    std::string m_scoreString;
};

} // namespace spearhead

#endif
