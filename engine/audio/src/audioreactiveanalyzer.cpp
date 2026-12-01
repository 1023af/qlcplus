/*
  Q Light Controller Plus
  audioreactiveanalyzer.cpp

  Copyright (c) Q Light Controller Plus

  Licensed under the Apache License, Version 2.0 (the "License");
  you may not use this file except in compliance with the License.
  You may obtain a copy of the License at

      http://www.apache.org/licenses/LICENSE-2.0.txt

  Unless required by applicable law or agreed to in writing, software
  distributed under the License is distributed on an "AS IS" BASIS,
  WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
  See the License for the specific language governing permissions and
  limitations under the License.
*/

#include <algorithm>
#include <cmath>

#include "audioreactiveanalyzer.h"
#include "beattracker.h"

namespace
{
const double kPi = 3.14159265358979323846;

/* Envelope time constants, expressed per hop (~11.6 ms at 44.1 kHz) */
const double kAttack = 0.6;        // fraction of the gap closed per hop when rising
const double kRelease = 0.15;      // ... when falling
const double kPeakDecay = 0.9985;  // auto-gain peak decay per hop (~8 s half-life)
const double kAverageRate = 0.05;  // slow average for onset detection (~0.25 s)
const double kNoiseFloor = 1e-7;   // band power below this is silence
const double kRefractorySec = 0.10;
const double kRiseRatio = 1.3;     // an onset needs the energy to be rising
const double kMinShare = 1e-3;     // ...and to be a relevant share of the total

/* In-place iterative radix-2 FFT */
void fft(std::vector<std::complex<double>> &a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; i++)
    {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(a[i], a[j]);
    }

    for (size_t len = 2; len <= n; len <<= 1)
    {
        const double angle = -2.0 * kPi / double(len);
        const std::complex<double> wlen(std::cos(angle), std::sin(angle));
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w(1.0, 0.0);
            for (size_t k = 0; k < len / 2; k++)
            {
                const std::complex<double> u = a[i + k];
                const std::complex<double> v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}
}

AudioReactiveAnalyzer::AudioReactiveAnalyzer(int sampleRate)
    : m_sampleRate(sampleRate > 0 ? sampleRate : 44100)
    , m_sensitivity(1.0)
    , m_autoGain(true)
    , m_onsetThreshold(1.6)
    , m_pending(0)
    , m_beat(false)
    , m_beatCount(0)
    , m_rms(0.0)
{
    m_window.resize(FFTSize);
    for (int i = 0; i < FFTSize; i++)
        m_window[i] = 0.5 - 0.5 * std::cos(2.0 * kPi * i / (FFTSize - 1));
    m_fft.resize(FFTSize);
    m_beatTracker.reset(new BeatTracker(m_sampleRate, 1));
    reset();
}

AudioReactiveAnalyzer::~AudioReactiveAnalyzer()
{
}

void AudioReactiveAnalyzer::setSampleRate(int sampleRate)
{
    if (sampleRate <= 0 || sampleRate == m_sampleRate)
        return;
    m_sampleRate = sampleRate;
    m_beatTracker->setFormat(m_sampleRate, 1);
    reset();
}

void AudioReactiveAnalyzer::reset()
{
    m_buffer.assign(FFTSize, 0.0f);
    m_pending = 0;
    for (int b = 0; b < BandCount; b++)
    {
        m_bands[b] = BandState();
        m_peak[b] = 0.0;
        m_average[b] = 0.0;
        m_refractory[b] = 0;
    }
    m_beatTracker->reset();
    m_beat = false;
    m_beatCount = 0;
    m_rms = 0.0;
}

void AudioReactiveAnalyzer::setSensitivity(double sensitivity)
{
    m_sensitivity = std::max(0.1, std::min(10.0, sensitivity));
}

void AudioReactiveAnalyzer::bandRange(Band b, double &lowHz, double &highHz)
{
    switch (b)
    {
        case Bass:   lowHz = 20.0;   highHz = 250.0;   break;
        case Mid:    lowHz = 250.0;  highHz = 4000.0;  break;
        case Treble: lowHz = 4000.0; highHz = 16000.0; break;
        default:     lowHz = 0.0;    highHz = 0.0;     break;
    }
}

double AudioReactiveAnalyzer::bpm() const
{
    return m_beatTracker->bpm();
}

int AudioReactiveAnalyzer::process(const float *samples, int count)
{
    if (samples == nullptr || count <= 0)
        return 0;

    for (int b = 0; b < BandCount; b++)
        m_bands[b].onset = false;

    // Beat tracking works on int16 blocks
    m_int16.resize(size_t(count));
    for (int i = 0; i < count; i++)
    {
        const float s = std::max(-1.0f, std::min(1.0f, samples[i]));
        m_int16[size_t(i)] = int16_t(std::lround(s * 32767.0f));
    }
    m_beat = m_beatTracker->processAudio(m_int16.data(), count);
    if (m_beat)
        m_beatCount++;

    int hops = 0;
    int offset = 0;
    while (offset < count)
    {
        const int needed = HopSize - m_pending;
        const int chunk = std::min(needed, count - offset);

        // slide the window left and append the new samples
        std::move(m_buffer.begin() + chunk, m_buffer.end(), m_buffer.begin());
        std::copy(samples + offset, samples + offset + chunk, m_buffer.end() - chunk);

        m_pending += chunk;
        offset += chunk;

        if (m_pending == HopSize)
        {
            m_pending = 0;
            analyzeHop();
            hops++;
        }
    }

    return hops;
}

int AudioReactiveAnalyzer::processInt16(const int16_t *samples, int frames, int channels)
{
    if (samples == nullptr || frames <= 0 || channels <= 0)
        return 0;

    std::vector<float> mono(size_t(frames), 0.0f);
    for (int f = 0; f < frames; f++)
    {
        float acc = 0.0f;
        for (int c = 0; c < channels; c++)
            acc += float(samples[f * channels + c]) / 32768.0f;
        mono[size_t(f)] = acc / float(channels);
    }
    return process(mono.data(), frames);
}

void AudioReactiveAnalyzer::analyzeHop()
{
    double sumSquares = 0.0;
    for (int i = 0; i < FFTSize; i++)
    {
        const double s = double(m_buffer[size_t(i)]);
        sumSquares += s * s;
        m_fft[size_t(i)] = std::complex<double>(s * m_window[size_t(i)], 0.0);
    }
    m_rms = std::sqrt(sumSquares / FFTSize);

    fft(m_fft);

    const double binHz = double(m_sampleRate) / FFTSize;
    // Hann window coherent gain is 0.5: normalize so that a full scale
    // sine has a band power of ~0.5 (the power of the sine itself)
    const double norm = 2.0 / (FFTSize * 0.5);
    const int refractoryHops = std::max(1, int(kRefractorySec * m_sampleRate / HopSize));

    double bandPower[BandCount];
    double totalPower = 0.0;
    for (int b = 0; b < BandCount; b++)
    {
        double lowHz, highHz;
        bandRange(Band(b), lowHz, highHz);
        int lowBin = std::max(1, int(std::ceil(lowHz / binHz)));
        int highBin = std::min(FFTSize / 2 - 1, int(std::floor(highHz / binHz)));

        double power = 0.0;
        for (int k = lowBin; k <= highBin; k++)
        {
            const double mag = std::abs(m_fft[size_t(k)]) * norm;
            power += mag * mag * 0.5;
        }

        bandPower[b] = power;
        totalPower += power;
    }

    for (int b = 0; b < BandCount; b++)
    {
        const double power = bandPower[b];
        BandState &state = m_bands[b];
        const double previous = state.energy;
        state.energy = power;

        /* Level: auto-gain against a slowly decaying peak, or plain RMS */
        double target;
        if (m_autoGain)
        {
            m_peak[b] = std::max(power, m_peak[b] * kPeakDecay);
            target = (m_peak[b] > kNoiseFloor) ? std::sqrt(power / m_peak[b]) : 0.0;
        }
        else
        {
            target = std::sqrt(power) * std::sqrt(2.0);
        }
        target = std::min(1.0, target * m_sensitivity);

        const double rate = (target > state.level) ? kAttack : kRelease;
        state.level += (target - state.level) * rate;
        if (state.level < 1e-4)
            state.level = 0.0;

        /* Onset: energy jumps well above its recent average */
        if (m_refractory[b] > 0)
            m_refractory[b]--;

        const double threshold = m_onsetThreshold / std::max(0.1, m_sensitivity);
        if (power > kNoiseFloor && m_refractory[b] == 0 &&
            power > totalPower * kMinShare &&
            power > previous * kRiseRatio &&
            power > m_average[b] * threshold)
        {
            state.onset = true;
            state.onsetCount++;
            m_refractory[b] = refractoryHops;
        }

        m_average[b] += (power - m_average[b]) * kAverageRate;
    }
}
