#include "drill.hh"

#include <algorithm>
#include <cstdio>

namespace spearhead
{

namespace
{

std::string seconds(float time)
{
    char text[16];
    std::snprintf(text, sizeof(text), "%.2f", time);
    return text;
}

} // namespace

Drill::Drill(std::vector<std::shared_ptr<SteelTarget>> targets, spear::audio::Sound* beep)
    : m_targets(std::move(targets)),
      m_beep(beep)
{
}

void Drill::setAutoReset(bool auto_reset)
{
    for (auto& target : m_targets)
        target->setAutoReset(auto_reset);
}

void Drill::start()
{
    setAutoReset(false);
    for (auto& target : m_targets)
        target->reset();
    // A random wait, so the beep cannot be anticipated.
    m_delay = std::uniform_real_distribution<float>(1.5f, 3.0f)(m_random);
    m_state = State::Standby;
}

void Drill::update(float delta_time)
{
    if (m_state == State::Standby)
    {
        m_delay -= delta_time;
        // Targets shot before the beep come straight back up.
        for (auto& target : m_targets)
            target->reset();
        const bool all_up = std::all_of(m_targets.begin(), m_targets.end(), [](const auto& target)
                                        { return target->isUp(); });
        if (m_delay <= 0.0f && all_up)
        {
            if (m_beep)
                m_beep->play();
            m_state = State::Running;
            m_time = 0.0f;
            m_hits = 0;
            m_shots = 0;
        }
    }
    else if (m_state == State::Running)
    {
        m_time += delta_time;
        const bool any_up = std::any_of(m_targets.begin(), m_targets.end(), [](const auto& target)
                                        { return target->isUp(); });
        if (!any_up)
        {
            m_state = State::Done;
            m_best = m_best > 0.0f ? std::min(m_best, m_time) : m_time;
            setAutoReset(true);
        }
    }
}

void Drill::recordShot(bool hit)
{
    if (m_state != State::Running)
        return;
    ++m_shots;
    if (hit)
        ++m_hits;
}

std::string Drill::getStatus() const
{
    switch (m_state)
    {
        case State::Free:
            return "";
        case State::Standby:
            return "STANDBY";
        case State::Running:
            return seconds(m_time);
        case State::Done:
            return "TIME " + seconds(m_time) + "   BEST " + seconds(m_best) + "   HITS " + std::to_string(m_hits) +
                   "/" + std::to_string(m_shots);
    }
    return "";
}

} // namespace spearhead
