#ifndef SPEARHEAD_PISTOL_HH
#define SPEARHEAD_PISTOL_HH

#include "held_item.hh"

#include <spear/audio/audio.hh>

#include <memory>
#include <vector>

namespace spearhead
{

/// Sounds the pistol plays. Any of them may be null.
struct PistolSounds
{
    spear::audio::Sound* shot = nullptr;
    spear::audio::Sound* dryFire = nullptr;
    spear::audio::Sound* magOut = nullptr;
    spear::audio::Sound* magIn = nullptr;
    spear::audio::Sound* slideRelease = nullptr;
    spear::audio::Sound* casing = nullptr;
};

/// Semi-automatic M1911: seven round magazine plus one in the chamber, unlimited spare
/// magazines. Drives the view model's clips and times the mechanical sounds to them.
class Pistol
{
public:
    static constexpr int magazineSize = 7;

    Pistol(std::shared_ptr<HeldItem> view_model, const PistolSounds& sounds);

    /// Pull the trigger. Returns true if a round was fired.
    bool trigger();
    /// Starts a reload unless already reloading or full.
    void reload();
    void update(float delta_time);

    int getRounds() const
    {
        return m_rounds;
    }
    bool isReloading() const
    {
        return m_state == State::Reloading;
    }

private:
    enum class State
    {
        Ready,
        Reloading,
    };

    struct ScheduledSound
    {
        float time;
        spear::audio::Sound* sound;
    };

    void schedule(float delay, spear::audio::Sound* sound);
    void play(const char* clip, float blend);

    std::shared_ptr<HeldItem> m_viewModel;
    PistolSounds m_sounds;
    State m_state = State::Ready;
    int m_rounds = magazineSize + 1;
    int m_reloadTo = 0;
    float m_cooldown = 0.0f;
    float m_reloadTime = 0.0f;
    float m_clock = 0.0f;
    std::vector<ScheduledSound> m_pending;
};

} // namespace spearhead

#endif
