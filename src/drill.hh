#ifndef SPEARHEAD_DRILL_HH
#define SPEARHEAD_DRILL_HH

#include "steel_target.hh"

#include <spear/audio/audio.hh>

#include <memory>
#include <random>
#include <string>
#include <vector>

namespace spearhead
{

/// Timed run: raise every target, wait a random moment, beep, and time how long it takes to
/// knock them all down. Targets stay down during a run; afterwards free shooting resumes and
/// the result stays on screen.
class Drill
{
public:
    enum class State
    {
        /// No drill yet.
        Free,
        /// Targets raised, waiting for the beep.
        Standby,
        Running,
        Done,
    };

    Drill(std::vector<std::shared_ptr<SteelTarget>> targets, spear::audio::Sound* beep);

    /// Starts a new run, abandoning any run in progress.
    void start();
    void update(float delta_time);
    /// Counts a fired shot, and whether it knocked a target down, toward the run.
    void recordShot(bool hit);

    State getState() const
    {
        return m_state;
    }
    /// One line for the HUD: standby, the running clock or the last result. Empty in free play.
    std::string getStatus() const;

private:
    void setAutoReset(bool auto_reset);

    std::vector<std::shared_ptr<SteelTarget>> m_targets;
    spear::audio::Sound* m_beep;
    std::mt19937 m_random{std::random_device{}()};
    State m_state = State::Free;
    float m_delay = 0.0f;
    float m_time = 0.0f;
    float m_best = 0.0f;
    int m_hits = 0;
    int m_shots = 0;
};

} // namespace spearhead

#endif
