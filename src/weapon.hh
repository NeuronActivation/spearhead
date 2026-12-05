#ifndef SPEARHEAD_WEAPON_HH
#define SPEARHEAD_WEAPON_HH

#include "held_item.hh"

#include <spear/audio/audio.hh>

#include <memory>
#include <vector>

namespace spearhead
{

/// Sounds a weapon plays. Any of them may be null.
struct WeaponSounds
{
    spear::audio::Sound* shot = nullptr;
    spear::audio::Sound* dryFire = nullptr;
    spear::audio::Sound* magOut = nullptr;
    spear::audio::Sound* magIn = nullptr;
    spear::audio::Sound* slideRelease = nullptr;
    spear::audio::Sound* casing = nullptr;
    spear::audio::Sound* pump = nullptr;
    spear::audio::Sound* shellIn = nullptr;
};

/// How a weapon fires and reloads. Times are seconds into the clip they belong to.
struct WeaponSpec
{
    enum class Reload
    {
        /// Swap the magazine: Reload or ReloadEmpty, then full. A loaded gun keeps the chambered round.
        Magazine,
        /// One LoadShell clip per round, interrupted by the trigger. From empty, finish with Pump.
        PerShell,
    };

    /// Rounds in the magazine or tube, plus one in the chamber.
    int capacity = 7;
    /// Shortest time between shots.
    float fireInterval = 0.11f;
    /// Projectiles per shot, each traced on its own.
    int pellets = 1;
    /// Half angle of the shot cone in degrees, from the hip.
    float spread = 0.0f;
    /// Muzzle climb in degrees and the random sideways kick around it.
    float recoilPitch = 1.8f;
    float recoilYaw = 0.6f;

    Reload reload = Reload::Magazine;
    // Magazine reloads.
    float magOutTime = 0.0f;
    float magInTime = 0.0f;
    float slideReleaseTime = 0.0f;
    // Per shell reloads and the pump action.
    float shellInTime = 0.0f;
    float pumpTime = 0.0f;
    /// The pump sound this long after a shot. Negative for no pump.
    float firePumpTime = -1.0f;

    /// The casing lands about this long after the shot. Negative for no casing sound.
    float casingDelay = 0.42f;
};

/// A gun in the player's hand with unlimited spare ammunition. Drives the view model's clips
/// (Idle, Fire, FireLast, Reload, ReloadEmpty or LoadShell, Pump) and times the mechanical
/// sounds to them.
class Weapon
{
public:
    Weapon(std::shared_ptr<HeldItem> view_model, const WeaponSpec& spec, const WeaponSounds& sounds);

    /// Pull the trigger. Returns true if a round was fired.
    bool trigger();
    /// Starts a reload unless busy or full.
    void reload();
    /// Brings the weapon up; it cannot fire until it is raised.
    void draw();
    void update(float delta_time);

    const WeaponSpec& getSpec() const
    {
        return m_spec;
    }
    std::shared_ptr<HeldItem> getViewModel() const
    {
        return m_viewModel;
    }
    int getRounds() const
    {
        return m_rounds;
    }
    int getMaxRounds() const
    {
        return m_spec.capacity + 1;
    }
    bool isReloading() const
    {
        return m_state == State::Reloading;
    }

private:
    enum class State
    {
        Ready,
        Drawing,
        Reloading,
    };

    /// Steps of a per shell reload.
    enum class Step
    {
        LoadShell,
        Pump,
    };

    struct ScheduledSound
    {
        float time;
        spear::audio::Sound* sound;
    };

    void schedule(float delay, spear::audio::Sound* sound);
    /// Plays the clip once and returns its length, or 0 if the model lacks it.
    float play(const char* clip, float blend);
    void loadShell();
    void pump();
    void finishStep();

    std::shared_ptr<HeldItem> m_viewModel;
    WeaponSpec m_spec;
    WeaponSounds m_sounds;
    State m_state = State::Ready;
    Step m_step = Step::LoadShell;
    int m_rounds = 0;
    bool m_chambered = true;
    int m_reloadTo = 0;
    float m_cooldown = 0.0f;
    float m_stepTime = 0.0f;
    float m_clock = 0.0f;
    std::vector<ScheduledSound> m_pending;
};

} // namespace spearhead

#endif
