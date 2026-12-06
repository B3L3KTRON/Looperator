#include "Clock.h"
#include <ableton/Link.hpp>
#include <ableton/link/HostTimeFilter.hpp>
#include <cmath>

namespace lr
{
static constexpr double kQuantum = 4.0; // one bar

struct Clock::LinkState
{
    ableton::Link link { 120.0 };
    ableton::link::HostTimeFilter<ableton::Link::Clock> hostTimeFilter;
};

Clock::Clock() : linkState (std::make_unique<LinkState>())
{
    linkState->link.enableStartStopSync (true);
}

Clock::~Clock()
{
    linkState->link.enable (false);
}

void Clock::prepare (double sr)
{
    sampleRate = sr;
    sampleTime = 0;
    linkState->hostTimeFilter.reset();
}

void Clock::setSource (int s)
{
    source.store (s);
    linkState->link.enable (s == Link);
}

int Clock::getNumLinkPeers() const
{
    return (int) linkState->link.numPeers();
}

void Clock::tap()
{
    auto now = juce::Time::getMillisecondCounterHiRes();
    auto dt = now - lastTapMs;
    lastTapMs = now;
    if (dt > 2000.0 || dt < 200.0)
    {
        tapIntervals.clear();
        return;
    }
    tapIntervals.add (dt);
    if (tapIntervals.size() > 4)
        tapIntervals.remove (0);
    double sum = 0.0;
    for (auto v : tapIntervals)
        sum += v;
    requestTempo (juce::jlimit (60.0, 200.0, 60000.0 / (sum / tapIntervals.size())));
}

void Clock::handleMidiClockMessage (const juce::MidiMessage& m)
{
    auto now = juce::Time::getMillisecondCounterHiRes();
    if (m.isMidiClock())
    {
        auto last = midiLastTickMs.load();
        if (last > 0.0)
        {
            auto dt = now - last;
            if (dt > 2.0 && dt < 120.0) // 20..1250 BPM range guard
                midiTickIntervalMs.store (midiTickIntervalMs.load() * 0.9 + dt * 0.1);
        }
        midiLastTickMs.store (now);
        if (midiRunning.load())
            midiTicks.fetch_add (1);
    }
    else if (m.isMidiStart())
    {
        midiTicks.store (0);
        midiLastTickMs.store (now);
        midiRunning.store (true);
    }
    else if (m.isMidiContinue())
    {
        midiRunning.store (true);
    }
    else if (m.isMidiStop())
    {
        midiRunning.store (false);
    }
    else if (m.isSongPositionPointer())
    {
        midiTicks.store ((juce::int64) m.getSongPositionPointerMidiBeat() * 6);
    }
}

Clock::Block Clock::advance (int numSamples, double outputLatencySeconds)
{
    Block b;
    const auto src = source.load();
    const bool wasPlaying = playing;

    if (src != lastSource)
    {
        lastSource = src;
        linkState->hostTimeFilter.reset();
    }

    auto reqTempo = requestedTempo.load();
    auto reqPlay = requestedPlaying.exchange (-1);

    if (src == Link)
    {
        auto& link = linkState->link;
        const auto hostTime = linkState->hostTimeFilter.sampleTimeToHostTime ((double) sampleTime)
                              + std::chrono::microseconds ((juce::int64) (outputLatencySeconds * 1.0e6));
        auto state = link.captureAudioSessionState();
        bool dirty = false;

        if (std::abs (reqTempo - appliedTempo) > 1.0e-4)
        {
            state.setTempo (reqTempo, hostTime);
            appliedTempo = reqTempo;
            dirty = true;
        }
        if (reqPlay >= 0)
        {
            state.setIsPlayingAndRequestBeatAtTime (reqPlay == 1, hostTime, 0.0, kQuantum);
            dirty = true;
        }
        if (dirty)
            link.commitAudioSessionState (state);

        playing = state.isPlaying();
        b.tempo = state.tempo();
        beat = state.beatAtTime (hostTime, kQuantum);
        appliedTempo = b.tempo; // follow peers
        requestedTempo.store (b.tempo);
    }
    else if (src == MidiIn)
    {
        playing = midiRunning.load();
        auto interval = midiTickIntervalMs.load();
        b.tempo = juce::jlimit (20.0, 400.0, 60000.0 / (interval * 24.0));
        auto ticks = (double) midiTicks.load();
        auto since = juce::Time::getMillisecondCounterHiRes() - midiLastTickMs.load();
        auto frac = juce::jlimit (0.0, 0.999, since / juce::jmax (1.0, interval));
        beat = (ticks + frac) / 24.0;
        requestedTempo.store (b.tempo);
        appliedTempo = b.tempo;
    }
    else // Internal
    {
        if (reqPlay >= 0)
        {
            playing = reqPlay == 1;
            if (playing)
                beat = 0.0; // restart master phase
        }
        appliedTempo = juce::jlimit (20.0, 400.0, reqTempo);
        b.tempo = appliedTempo;
    }

    b.playing = playing;
    b.justStarted = playing && ! wasPlaying;
    b.justStopped = ! playing && wasPlaying;
    b.beatStart = beat;
    b.beatsPerSample = playing ? b.tempo / 60.0 / sampleRate : 0.0;

    if (src == Internal && playing)
        beat += b.beatsPerSample * numSamples;

    sampleTime += numSamples;
    currentTempo.store (b.tempo);
    playingNow.store (playing);
    displayBeat.store (b.beatStart);
    return b;
}

void Clock::renderMidiClock (const Block& b, int numSamples, juce::MidiBuffer& out)
{
    if (b.justStarted)
    {
        out.addEvent (juce::MidiMessage::midiStart(), 0);
        lastClockOutBeat = -1.0;
    }
    if (b.justStopped)
        out.addEvent (juce::MidiMessage::midiStop(), 0);
    if (! b.playing || b.beatsPerSample <= 0.0)
        return;

    const double tickLen = 1.0 / 24.0;
    const double endBeat = b.beatStart + b.beatsPerSample * numSamples;
    double nextTick = std::ceil (b.beatStart / tickLen - 1.0e-9) * tickLen;
    if (lastClockOutBeat >= 0.0 && nextTick <= lastClockOutBeat + 1.0e-9)
        nextTick = lastClockOutBeat + tickLen;

    while (nextTick < endBeat)
    {
        auto offset = (int) ((nextTick - b.beatStart) / b.beatsPerSample);
        out.addEvent (juce::MidiMessage::midiClock(), juce::jlimit (0, numSamples - 1, offset));
        lastClockOutBeat = nextTick;
        nextTick += tickLen;
    }
}

} // namespace lr
