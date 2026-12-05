#include "weapon.hh"

#include <algorithm>

namespace spearhead
{

namespace
{

// Seconds to bring a weapon up after switching to it.
constexpr float kDrawTime = 0.35f;

} // namespace

Weapon::Weapon(std::shared_ptr<HeldItem> view_model, const WeaponSpec& spec, const WeaponSounds& sounds)
    : m_viewModel(std::move(view_model)),
      m_spec(spec),
      m_sounds(sounds),
      m_rounds(spec.capacity + 1)
{
    play("Idle", 0.0f);
}

float Weapon::play(const char* clip, float blend)
{
    auto* animator = m_viewModel->getAnimator();
    if (!animator || !animator->play(clip, spear::animation::Animator::Mode::Once, blend))
        return 0.0f;
    return animator->getDuration(clip);
}

void Weapon::schedule(float delay, spear::audio::Sound* sound)
{
    if (sound && delay >= 0.0f)
        m_pending.push_back({m_clock + delay, sound});
}

bool Weapon::trigger()
{
    // The trigger stops a per shell reload once there is something to shoot. An empty gun
    // still has to chamber a round first.
    if (m_state == State::Reloading && m_spec.reload == WeaponSpec::Reload::PerShell && m_step == Step::LoadShell &&
        m_rounds > 0)
    {
        m_pending.clear();
        if (!m_chambered)
        {
            pump();
            return false;
        }
        m_state = State::Ready;
    }

    if (m_state != State::Ready || m_cooldown > 0.0f)
        return false;
    if (m_rounds == 0)
    {
        // Slide locked back or tube empty: the trigger is dead. Start a reload instead.
        if (m_sounds.dryFire)
            m_sounds.dryFire->play();
        reload();
        return false;
    }

    --m_rounds;
    // The slide or the pump in the Fire clip feeds the next round.
    m_chambered = m_rounds > 0;
    m_cooldown = m_spec.fireInterval;
    auto* animator = m_viewModel->getAnimator();
    const bool slide_lock = m_rounds == 0 && animator && animator->hasClip("FireLast");
    play(slide_lock ? "FireLast" : "Fire", 0.0f);
    if (m_sounds.shot)
        m_sounds.shot->play();
    schedule(m_spec.casingDelay, m_sounds.casing);
    schedule(m_spec.firePumpTime, m_sounds.pump);
    return true;
}

void Weapon::reload()
{
    if (m_state != State::Ready || m_rounds == getMaxRounds())
        return;
    m_state = State::Reloading;

    if (m_spec.reload == WeaponSpec::Reload::PerShell)
    {
        loadShell();
        return;
    }

    const bool empty = m_rounds == 0;
    // A loaded gun keeps the chambered round.
    m_reloadTo = empty ? m_spec.capacity : m_spec.capacity + 1;
    m_stepTime = play(empty ? "ReloadEmpty" : "Reload", 0.06f);
    schedule(m_spec.magOutTime, m_sounds.magOut);
    schedule(m_spec.magInTime, m_sounds.magIn);
    if (empty)
        schedule(m_spec.slideReleaseTime, m_sounds.slideRelease);
}

void Weapon::draw()
{
    // Whatever was going on when the weapon was put away is lost.
    m_pending.clear();
    m_state = State::Drawing;
    m_stepTime = kDrawTime;
    m_cooldown = 0.0f;
    play("Idle", 0.0f);
    m_viewModel->setLowered(1.0f);
}

void Weapon::loadShell()
{
    m_step = Step::LoadShell;
    m_stepTime = play("LoadShell", 0.06f);
    schedule(m_spec.shellInTime, m_sounds.shellIn);
}

void Weapon::pump()
{
    m_state = State::Reloading;
    m_step = Step::Pump;
    m_stepTime = play("Pump", 0.06f);
    schedule(m_spec.pumpTime, m_sounds.pump);
}

void Weapon::finishStep()
{
    if (m_spec.reload == WeaponSpec::Reload::Magazine)
    {
        m_rounds = m_reloadTo;
        m_chambered = true;
        m_state = State::Ready;
        return;
    }

    if (m_step == Step::Pump)
    {
        m_chambered = true;
        m_state = State::Ready;
        return;
    }

    // A shell went into the tube. An empty gun's tube is full one round early: the last
    // place is the chamber, filled by the pump.
    ++m_rounds;
    const bool tube_full = m_rounds == (m_chambered ? m_spec.capacity + 1 : m_spec.capacity);
    if (!tube_full)
        loadShell();
    else if (!m_chambered)
        pump();
    else
    {
        play("Idle", 0.1f);
        m_state = State::Ready;
    }
}

void Weapon::update(float delta_time)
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

    if (m_state == State::Drawing)
    {
        m_stepTime -= delta_time;
        if (m_stepTime <= 0.0f)
            m_state = State::Ready;
        const float t = std::max(m_stepTime, 0.0f) / kDrawTime;
        // Ease out: quick at first, settling into the hand.
        m_viewModel->setLowered(t * t);
    }
    else if (m_state == State::Reloading)
    {
        m_stepTime -= delta_time;
        if (m_stepTime <= 0.0f)
            finishStep();
    }

    m_viewModel->updateAnimation(delta_time);
}

} // namespace spearhead
