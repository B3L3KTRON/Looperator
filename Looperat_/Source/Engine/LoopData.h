#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include <atomic>
#include <vector>

namespace lr
{
/** One loop in memory (always stereo, at the file's own sample rate).
    Playback is phase-locked to the master clock, so the loop is
    automatically time-stretched by resampling ("repitch", like Dschihad). */
struct LoopData
{
    juce::AudioBuffer<float> buffer;  // 2 channels, may be larger than numFrames (record buffers)
    int numFrames = 0;                // frames actually used
    double sampleRate = 44100.0;
    double numBeats = 4.0;            // musical length
    double anchorBeat = 0.0;          // master beat at which the loop's first sample sits (mod numBeats)
    double sourceBpm = 0.0;           // detected from file name (0 = unknown)
    juce::String name;
    juce::File file;                  // empty for live recordings that were never saved
    bool isRecording = false;         // true while being written by the recorder

    std::vector<float> peaks;         // waveform overview (abs peak per bin), message thread only

    void computePeaks (int numBins = 400);

    /** Loads an audio file and estimates its musical length. Runs on any background thread. */
    static std::unique_ptr<LoopData> loadFromFile (const juce::File& f,
                                                   juce::AudioFormatManager& formats,
                                                   double currentTempo,
                                                   juce::String& error);

    /** Writes the used part of the buffer as a 24-bit WAV. */
    bool saveToWav (const juce::File& f) const;

    /** "BOSE-RMX-131" -> 131, "li_booty_144" -> 144, "TONKA2008-130" -> 130. 0 if none. */
    static double detectBpmFromName (const juce::String& name);

    /** Picks a sensible beat count for `seconds` of audio at `bpm`
        (snaps to 1,2,4,8,16... beats if close, otherwise whole beats). */
    static double guessBeats (double seconds, double bpm);
};

} // namespace lr
