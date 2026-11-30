#include "PluginProcessor.h"
#include "PluginEditor.h"
#include <regex>
#include <cmath>
#include <array>
#include <vector>
#include <algorithm>

#if JUCE_WINDOWS
 #include <windows.h>
#endif

namespace
{
    struct AudioAnalysisResult
    {
        int bpm { 0 };
        juce::String key;
        int tuningCents { 0 };
    };

    juce::String cleanUrl(const juce::String& raw)
    {
        auto u = raw.trim();
        if (u.isEmpty())
            return {};

        auto pos = u.indexOf("&");
        if (pos > 0)
            u = u.substring(0, pos);

        if (u.startsWithIgnoreCase("http://") || u.startsWithIgnoreCase("https://"))
            return u;

        return {};
    }

    juce::String normalizeNote(const juce::String& noteRaw)
    {
        auto n = noteRaw.trim();
        if (n.isEmpty())
            return {};

        auto first = juce::String::charToString(juce::CharacterFunctions::toUpperCase(n[0]));
        auto rest = n.substring(1).toLowerCase();
        rest = rest.replace("sharp", "#").replace("flat", "b");

        if (rest == "#" || rest == "b")
            return first + rest;

        return first;
    }

    juce::String parseKeyToken(const juce::String& tokenRaw)
    {
        auto t = tokenRaw.trim();
        if (t.isEmpty())
            return {};

        t = t.replaceCharacters(".,;:()[]{}<>\"'\\/|-_", "                   ").trim();
        if (t.isEmpty())
            return {};

        std::string s = t.toStdString();
        std::smatch m;

        std::regex reMin("^([A-Ga-g](?:#|b|sharp|flat)?)\\s*(?:m|min|minor)$", std::regex_constants::icase);
        if (std::regex_match(s, m, reMin))
        {
            auto note = normalizeNote(juce::String(m.str(1)));
            if (note.isNotEmpty())
                return note + "m";
        }

        std::regex reMaj("^([A-Ga-g](?:#|b|sharp|flat)?)\\s*(?:maj|major)?$", std::regex_constants::icase);
        if (std::regex_match(s, m, reMaj))
        {
            auto note = normalizeNote(juce::String(m.str(1)));
            if (note.isNotEmpty())
                return note;
        }

        return {};
    }

    juce::String extractBpmFromText(const juce::String& title, const juce::String& desc)
    {
        std::regex re1("(?:bpm|tempo)\\s*[:=-]?\\s*(\\d{2,3}(?:\\.\\d{1,2})?)", std::regex_constants::icase);
        std::regex re2("(\\d{2,3}(?:\\.\\d{1,2})?)\\s*bpm", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, re1) || std::regex_search(s, m, re2))
            {
                double val = std::stod(m.str(1));
                if (val >= 40.0 && val <= 300.0)
                    return juce::String(m.str(1));
            }
        }
        return {};
    }

    juce::String extractKeyFromText(const juce::String& title, const juce::String& desc)
    {
        std::regex reLabel("(?:key|tonacja|scale)\\s*[:=-]?\\s*([A-Ga-g](?:#|b|sharp|flat)?\\s*(?:minor|major|min|maj|m)?)", std::regex_constants::icase);
        std::regex reInline("\\b([A-Ga-g](?:#|b)?(?:minor|major|min|maj|m))\\b", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, reLabel))
            {
                auto k = parseKeyToken(juce::String(m.str(1)));
                if (k.isNotEmpty())
                    return k;
            }
            if (std::regex_search(s, m, reInline))
            {
                auto k = parseKeyToken(juce::String(m.str(1)));
                if (k.isNotEmpty())
                    return k;
            }
        }
        return {};
    }

    juce::String extractDetuneFromText(const juce::String& title, const juce::String& desc)
    {
        std::regex reDetune("detun(?:e|ed)?\\s*(?:by)?\\s*[:=-]?\\s*([+-]?\\d+(?:\\.\\d+)?)\\s*(?:cents?|c)?", std::regex_constants::icase);
        std::regex reCents("([+-]\\d+)\\s*(?:cents?|c)\\b", std::regex_constants::icase);
        std::regex reHz("\\b(4[2-5][0-9])\\s*hz\\b", std::regex_constants::icase);

        for (const auto& src : { title, desc })
        {
            std::string s = src.toStdString();
            std::smatch m;
            if (std::regex_search(s, m, reDetune))
            {
                auto val = juce::String(m.str(1));
                if (!val.startsWithChar('+') && !val.startsWithChar('-'))
                    val = "+" + val;
                return val + "c";
            }
            if (std::regex_search(s, m, reCents))
                return juce::String(m.str(1)) + "c";

            if (std::regex_search(s, m, reHz))
            {
                int hz = std::stoi(m.str(1));
                if (hz != 440)
                    return juce::String(hz) + "Hz";
            }
        }
        return {};
    }

    AudioAnalysisResult analyzeAudioFileDSP(const juce::File& file)
    {
        AudioAnalysisResult result;
        if (!file.existsAsFile())
            return result;

        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();

        std::unique_ptr<juce::AudioFormatReader> reader(formatManager.createReaderFor(file));
        if (reader == nullptr || reader->sampleRate <= 0.0 || reader->lengthInSamples <= 0)
            return result;

        const double srcRate = reader->sampleRate;
        const int64 maxSamplesToRead = static_cast<int64>(std::min<double>(reader->lengthInSamples, srcRate * 150.0));
        const int64 startSample = reader->lengthInSamples > maxSamplesToRead
            ? (reader->lengthInSamples - maxSamplesToRead) / 4
            : 0;

        const int blockSize = 65536;
        juce::AudioBuffer<float> readBuf(static_cast<int>(reader->numChannels), blockSize);

        // Downsample to ~11025 Hz mono for fast & ultra-clean rhythmic + harmonic analysis
        const int decim = std::max(1, static_cast<int>(std::round(srcRate / 11025.0)));
        const double procRate = srcRate / static_cast<double>(decim);

        std::vector<float> mono;
        mono.reserve(static_cast<size_t>(maxSamplesToRead / decim) + 1024);

        int64 pos = startSample;
        int64 remaining = maxSamplesToRead;
        double acc = 0.0;
        int accCount = 0;

        while (remaining > 0)
        {
            int toRead = static_cast<int>(std::min<int64>(blockSize, remaining));
            if (!reader->read(&readBuf, 0, toRead, pos, true, true))
                break;

            int numCh = readBuf.getNumChannels();
            for (int i = 0; i < toRead; ++i)
            {
                float s = 0.0f;
                for (int ch = 0; ch < numCh; ++ch)
                    s += readBuf.getSample(ch, i);
                s /= static_cast<float>(std::max(1, numCh));

                acc += static_cast<double>(s);
                ++accCount;
                if (accCount >= decim)
                {
                    mono.push_back(static_cast<float>(acc / static_cast<double>(accCount)));
                    acc = 0.0;
                    accCount = 0;
                }
            }

            pos += toRead;
            remaining -= toRead;
        }

        if (mono.size() < static_cast<size_t>(procRate * 3.0))
            return result;

        // 1. High-resolution FFT (8192) for HPCP Key Detection + Tuning Estimation + Multi-band Spectral Flux BPM
        constexpr int fftOrder = 13; // 8192 samples (~0.74s window @ 11025 Hz -> ~1.34 Hz bin resolution)
        constexpr int fftSize = 1 << fftOrder;
        constexpr int hopSize = 512; // ~21.5 frames/sec

        juce::dsp::FFT fft(fftOrder);
        std::vector<float> window(fftSize);
        for (int i = 0; i < fftSize; ++i)
            window[i] = 0.5f * (1.0f - std::cos(2.0f * juce::MathConstants<float>::pi * static_cast<float>(i) / static_cast<float>(fftSize - 1)));

        std::vector<float> fftData(fftSize * 2, 0.0f);
        std::vector<float> prevMag(fftSize / 2, 0.0f);
        std::vector<double> onsetEnv;
        onsetEnv.reserve(mono.size() / hopSize + 16);

        // 36-bin HPCP (3 bins per semitone = 33.3 cents resolution) for tuning & harmonic pitch profile
        std::array<double, 36> hpcp36 {};
        std::array<double, 12> bassChroma {};

        const int minBin = std::max(1, static_cast<int>(std::floor(35.0 * fftSize / procRate)));
        const int maxBin = std::min(fftSize / 2 - 1, static_cast<int>(std::ceil(4200.0 * fftSize / procRate)));

        for (size_t offset = 0; offset + fftSize <= mono.size(); offset += hopSize)
        {
            std::fill(fftData.begin(), fftData.end(), 0.0f);
            double frameEnergy = 0.0;
            for (int i = 0; i < fftSize; ++i)
            {
                float v = mono[offset + static_cast<size_t>(i)] * window[i];
                fftData[static_cast<size_t>(i)] = v;
                frameEnergy += static_cast<double>(v * v);
            }

            if (frameEnergy < 1e-8)
            {
                onsetEnv.push_back(0.0);
                continue;
            }

            fft.performFrequencyOnlyForwardTransform(fftData.data());

            double fluxLow = 0.0;
            double fluxMid = 0.0;
            double fluxHigh = 0.0;

            for (int b = minBin; b <= maxBin; ++b)
            {
                float mag = fftData[static_cast<size_t>(b)];
                float diff = std::max(0.0f, mag - prevMag[static_cast<size_t>(b)]);
                prevMag[static_cast<size_t>(b)] = mag;

                double freq = static_cast<double>(b) * procRate / static_cast<double>(fftSize);
                if (freq < 180.0)
                    fluxLow += static_cast<double>(diff);
                else if (freq < 2000.0)
                    fluxMid += static_cast<double>(diff);
                else
