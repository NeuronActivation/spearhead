#ifndef SPEARHEAD_HUD_HH
#define SPEARHEAD_HUD_HH

#include "model_context.hh"

#include <spear/rendering/vulkan/texture/stb_texture.hh>
#include <spear/rendering/vulkan/ui/ui_renderer.hh>

#include <memory>
#include <string>

namespace spearhead
{

/// Crosshair, hit marker, ammo counter, score, drill status and a controls hint. Texts are only
/// rebuilt when they change.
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
    /// A line centered at the top of the screen; empty hides it.
    void setStatus(const std::string& status);
    void setCrosshairVisible(bool visible);
    /// Shows the hit marker around the crosshair for a moment.
    void flashHitMarker();
    void setAspectRatio(float aspect_ratio);
    void update(float delta_time);

private:
    void showQuad(spear::ui::BaseQuad2D& quad, bool visible);

    spear::ui::vulkan::UIRenderer m_renderer;
    std::shared_ptr<spear::rendering::vulkan::STBTexture> m_crosshairTexture;
    std::shared_ptr<spear::rendering::vulkan::STBTexture> m_hitMarkerTexture;
    spear::ui::BaseQuad2D* m_crosshair = nullptr;
    spear::ui::BaseQuad2D* m_hitMarker = nullptr;
    spear::ui::BaseText* m_ammo = nullptr;
    spear::ui::BaseText* m_score = nullptr;
    spear::ui::BaseText* m_status = nullptr;
    std::string m_ammoString;
    std::string m_scoreString;
    std::string m_statusString;
    float m_aspectRatio = 1.0f;
    float m_hitMarkerTime = 0.0f;
    bool m_crosshairVisible = true;
};

} // namespace spearhead

#endif
