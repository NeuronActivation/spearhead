#include "pistol.hh"

#include <algorithm>

namespace spearhead
{

namespace
{

// Shortest time between shots, a little longer than the slide cycle.
constexpr float kFireInterval = 0.11f;

// Moments in the reload clips (authored at 60 fps in tools/rig_colt1911.py).
constexpr float kMagOutTime = 15.0f / 60.0f;
constexpr float kMagInTime = 67.0f / 60.0f;
constexpr float kSlideReleaseTime = 81.0f / 60.0f;
// The casing lands about this long after the shot.
constexpr float kCasingDelay = 0.42f;

} // namespace

Pistol::Pistol(std::shared_ptr<HeldItem> view_model, const PistolSounds& sounds)
    : m_viewModel(std::move(view_model)),
      m_sounds(sounds)
{
    play("Idle", 0.0f);
}

void Pistol::play(const char* clip, float blend)
{
    if (auto* animator = m_viewModel->getAnimator())
        animator->play(clip, spear::animation::Animator::Mode::Once, blend);
}

void Pistol::schedule(float delay, spear::audio::Sound* sound)
{
    if (sound)
        m_pending.push_back({m_clock + delay, sound});
}

bool Pistol::trigger()
{
    if (m_state != State::Ready || m_cooldown > 0.0f)
        return false;
    if (m_rounds == 0)
    {
        // Slide locked back: the trigger is dead. Start a reload instead.
        if (m_sounds.dryFire)
            m_sounds.dryFire->play();
        reload();
        return false;
    }

    --m_rounds;
    m_cooldown = kFireInterval;
    play(m_rounds == 0 ? "FireLast" : "Fire", 0.0f);
    if (m_sounds.shot)
        m_sounds.shot->play();
    schedule(kCasingDelay, m_sounds.casing);
    return true;
}

void Pistol::reload()
{
    if (m_state != State::Ready || m_rounds == magazineSize + 1)
        return;
    const bool empty = m_rounds == 0;
    // A loaded gun keeps the chambered round.
    m_reloadTo = empty ? magazineSize : magazineSize + 1;
    const char* clip = empty ? "ReloadEmpty" : "Reload";
    play(clip, 0.06f);
    m_state = State::Reloading;
    m_reloadTime = 0.0f;
    if (auto* animator = m_viewModel->getAnimator())
        m_reloadTime = animator->getDuration(clip);

    schedule(kMagOutTime, m_sounds.magOut);
    schedule(kMagInTime, m_sounds.magIn);
    if (empty)
        schedule(kSlideReleaseTime, m_sounds.slideRelease);
}

void Pistol::update(float delta_time)
{
    m_clock += delta_time;
    m_cooldown = std::max(0.0f, m_cooldown - delta_time);

    for (auto it = m_pending.begin(); it != m_pending.end();)
    {
        if (it->time <= m_clock)
        {
            it->sound->play();
            it = m_pending.erase(it);
        }
        else
        {
            ++it;
        }
    }

    if (m_state == State::Reloading)
    {
        m_reloadTime -= delta_time;
        if (m_reloadTime <= 0.0f)
        {
            m_rounds = m_reloadTo;
            m_state = State::Ready;
        }
    }

    m_viewModel->updateAnimation(delta_time);
}

} // namespace spearhead
