/*
  Q Light Controller Plus
  audioreactiveanalyzer.h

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

#ifndef AUDIOREACTIVEANALYZER_H
#define AUDIOREACTIVEANALYZER_H

#include <complex>
#include <cstdint>
#include <vector>
#include <memory>

class BeatTracker;

/** @addtogroup engine_audio Audio
 * @{
 */

/**
 * Real-time music analyzer used by the "Music Reactive" engine.
 *
 * It is fed with mono float PCM in [-1, 1] at any block size, and every
 * FFT hop (512 frames, 1024-point Hann window) it updates:
 *  - three bands (bass 20-250 Hz, mid 250-4000 Hz, treble 4-16 kHz), each
 *    with a raw energy, an auto-gain normalized level in [0, 1] smoothed by
 *    an attack/release envelope, and an onset (hit) flag;
 *  - the tempo and beat events, through the existing BeatTracker.
 *
 * The class has no Qt dependency and is fully deterministic, so it can be
 * unit tested with synthetic signals.
 */
class AudioReactiveAnalyzer final
{
public:
    enum Band { Bass = 0, Mid, Treble, BandCount };

    struct BandState
    {
        double energy = 0.0;     ///< mean power of the band in the last hop
        double level = 0.0;      ///< normalized, smoothed level [0..1]
        bool onset = false;      ///< a hit was detected in the last hop
        int onsetCount = 0;      ///< total hits since reset()
    };

    explicit AudioReactiveAnalyzer(int sampleRate = 44100);
    ~AudioReactiveAnalyzer();

    void setSampleRate(int sampleRate);
    int sampleRate() const { return m_sampleRate; }

    void reset();

    /** Global gain applied before auto-gain (0.1 .. 10, default 1) */
    void setSensitivity(double sensitivity);
    double sensitivity() const { return m_sensitivity; }

    /** Enable/disable automatic gain (peak tracking). When disabled the
     *  level is the band RMS scaled by the sensitivity. */
    void setAutoGain(bool enable) { m_autoGain = enable; }
    bool autoGain() const { return m_autoGain; }

    /** Ratio above the recent average energy that counts as a hit (default 1.6) */
    void setOnsetThreshold(double ratio) { m_onsetThreshold = ratio; }
    double onsetThreshold() const { return m_onsetThreshold; }

    /** Feed mono samples. Returns the number of analysis hops processed. */
    int process(const float *samples, int count);

    /** Convenience: feed interleaved int16 samples (downmixed to mono) */
    int processInt16(const int16_t *samples, int frames, int channels);

    const BandState &band(Band b) const { return m_bands[b]; }

    /** Current tempo estimate (0 while unknown) */
    double bpm() const;

    /** True if a beat was detected during the last process() call */
    bool beat() const { return m_beat; }
    int beatCount() const { return m_beatCount; }

    /** Overall level of the signal (RMS of the last hop, 0..1) */
    double rms() const { return m_rms; }

    static const int FFTSize = 1024;
    static const int HopSize = 512;

    /** Frequency limits of a band, in Hz */
    static void bandRange(Band b, double &lowHz, double &highHz);

private:
    void analyzeHop();

private:
    int m_sampleRate;
    double m_sensitivity;
    bool m_autoGain;
    double m_onsetThreshold;

    std::vector<float> m_buffer;       ///< sliding window of FFTSize samples
    int m_pending;                     ///< samples received since the last hop
    std::vector<double> m_window;
    std::vector<std::complex<double>> m_fft;

    BandState m_bands[BandCount];
    double m_peak[BandCount];          ///< auto-gain peak tracker
    double m_average[BandCount];       ///< slow average energy, for onsets
    int m_refractory[BandCount];       ///< hops to wait before a new onset

    std::unique_ptr<BeatTracker> m_beatTracker;
    std::vector<int16_t> m_int16;
    bool m_beat;
    int m_beatCount;
    double m_rms;
};

/** @} */

#endif // AUDIOREACTIVEANALYZER_H
