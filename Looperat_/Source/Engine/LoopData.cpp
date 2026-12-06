#include "LoopData.h"
#include <cmath>

namespace lr
{
void LoopData::computePeaks (int numBins)
{
    peaks.assign ((size_t) numBins, 0.0f);
    if (numFrames <= 0)
        return;

    for (int b = 0; b < numBins; ++b)
    {
        auto start = (int) ((int64_t) b * numFrames / numBins);
        auto end = (int) ((int64_t) (b + 1) * numFrames / numBins);
        float mx = 0.0f;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* d = buffer.getReadPointer (ch);
            for (int i = start; i < end; ++i)
                mx = juce::jmax (mx, std::abs (d[i]));
        }
        peaks[(size_t) b] = juce::jmin (1.0f, mx);
    }
}

double LoopData::detectBpmFromName (const juce::String& name)
{
    // Split at anything that is not a digit and keep plausible tempo numbers.
    juce::String current;
    double found = 0.0;
    auto check = [&found] (const juce::String& token)
    {
        if (token.length() >= 2 && token.length() <= 3)
        {
            auto v = token.getIntValue();
            if (v >= 60 && v <= 200)
                found = (double) v; // last plausible number wins ("-130" at the end is the usual convention)
        }
    };

    for (auto c : name)
    {
        if (juce::CharacterFunctions::isDigit (c))
            current += c;
        else
        {
            check (current);
            current.clear();
        }
    }
    check (current);
    return found;
}

double LoopData::guessBeats (double seconds, double bpm)
{
    if (bpm <= 0.0 || seconds <= 0.0)
        return 4.0;

    auto beats = seconds * bpm / 60.0;
    // Snap to power of two if within 8 %
    for (double p = 1.0; p <= 256.0; p *= 2.0)
        if (std::abs (beats - p) / p < 0.08)
            return p;
    return juce::jmax (1.0, std::round (beats));
}

std::unique_ptr<LoopData> LoopData::loadFromFile (const juce::File& f,
                                                  juce::AudioFormatManager& formats,
                                                  double currentTempo,
                                                  juce::String& error)
{
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (f));
    if (reader == nullptr)
    {
        error = "Dateiformat nicht lesbar: " + f.getFileName();
        return {};
    }

    constexpr juce::int64 maxFrames = (juce::int64) 48000 * 60 * 10; // 10 minutes
    if (reader->lengthInSamples <= 0 || reader->lengthInSamples > maxFrames)
    {
        error = "Datei ist leer oder zu lang (max. 10 Minuten): " + f.getFileName();
        return {};
    }

    auto d = std::make_unique<LoopData>();
    d->numFrames = (int) reader->lengthInSamples;
    d->sampleRate = reader->sampleRate > 0 ? reader->sampleRate : 44100.0;
    d->buffer.setSize (2, d->numFrames);
    reader->read (&d->buffer, 0, d->numFrames, 0, true, true);
    if (reader->numChannels == 1)
        d->buffer.copyFrom (1, 0, d->buffer, 0, 0, d->numFrames);

    d->name = f.getFileNameWithoutExtension();
    d->file = f;
    d->sourceBpm = detectBpmFromName (d->name);

    auto seconds = d->numFrames / d->sampleRate;
    d->numBeats = guessBeats (seconds, d->sourceBpm > 0.0 ? d->sourceBpm : currentTempo);
    d->computePeaks();
    return d;
}

bool LoopData::saveToWav (const juce::File& f) const
{
    f.getParentDirectory().createDirectory();
    f.deleteFile();
    std::unique_ptr<juce::OutputStream> out (f.createOutputStream());
    if (out == nullptr)
        return false;

    juce::WavAudioFormat wav;
    auto options = juce::AudioFormatWriterOptions{}
                       .withSampleRate (sampleRate)
                       .withNumChannels (2)
                       .withBitsPerSample (24);
    auto writer = wav.createWriterFor (out, options);
    if (writer == nullptr)
        return false;
    return writer->writeFromAudioSampleBuffer (buffer, 0, numFrames);
}

} // namespace lr
