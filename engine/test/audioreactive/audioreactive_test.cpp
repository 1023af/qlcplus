/*
  Q Light Controller Plus
  audioreactive_test.cpp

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

#include <QTest>
#include <cmath>
#include <vector>

#include "audioreactiveanalyzer.h"
#include "audioreactive_test.h"

namespace
{
const int kRate = 44100;
const double kPi = 3.14159265358979323846;

std::vector<float> sine(double freq, double seconds, double amplitude)
{
    std::vector<float> out(size_t(seconds * kRate));
    for (size_t i = 0; i < out.size(); i++)
        out[i] = float(amplitude * std::sin(2.0 * kPi * freq * double(i) / kRate));
    return out;
}

/** Synthetic kick drum: decaying 55 Hz burst every 60/bpm seconds (max 0.25 s long) */
std::vector<float> kicks(double bpm, double seconds)
{
    std::vector<float> out(size_t(seconds * kRate), 0.0f);
    const size_t period = size_t(60.0 / bpm * kRate);
    // 2 ms attack and a decay that reaches silence: no broadband click
    const size_t length = size_t(0.25 * kRate);
    for (size_t start = 0; start < out.size(); start += period)
    {
        for (size_t i = 0; i < length && start + i < out.size(); i++)
        {
            const double t = double(i) / kRate;
            const double envelope = (1.0 - std::exp(-t / 0.002)) * std::exp(-t * 30.0);
            out[start + i] = float(0.9 * envelope * std::sin(2.0 * kPi * 55.0 * t));
        }
    }
    return out;
}

void feed(AudioReactiveAnalyzer &a, const std::vector<float> &signal, int block = 441)
{
    for (size_t off = 0; off < signal.size(); off += size_t(block))
    {
        const int n = int(std::min(size_t(block), signal.size() - off));
        a.process(signal.data() + off, n);
    }
}
}

void AudioReactive_Test::silence()
{
    AudioReactiveAnalyzer a(kRate);
    std::vector<float> zeros(kRate, 0.0f);
    feed(a, zeros);

    for (int b = 0; b < AudioReactiveAnalyzer::BandCount; b++)
    {
        QCOMPARE(a.band(AudioReactiveAnalyzer::Band(b)).level, 0.0);
        QCOMPARE(a.band(AudioReactiveAnalyzer::Band(b)).onsetCount, 0);
    }
    QCOMPARE(a.rms(), 0.0);
}

void AudioReactive_Test::bassTone()
{
    AudioReactiveAnalyzer a(kRate);
    feed(a, sine(80.0, 1.0, 0.5));

    const auto &bass = a.band(AudioReactiveAnalyzer::Bass);
    const auto &mid = a.band(AudioReactiveAnalyzer::Mid);
    const auto &treble = a.band(AudioReactiveAnalyzer::Treble);
    QVERIFY2(bass.level > 0.9, qPrintable(QString::number(bass.level)));
    QVERIFY(bass.energy > 100.0 * mid.energy);
    QVERIFY(bass.energy > 100.0 * treble.energy);
}

void AudioReactive_Test::midTone()
{
    AudioReactiveAnalyzer a(kRate);
    feed(a, sine(1000.0, 1.0, 0.5));

    const auto &mid = a.band(AudioReactiveAnalyzer::Mid);
    QVERIFY(mid.level > 0.9);
    QVERIFY(mid.energy > 100.0 * a.band(AudioReactiveAnalyzer::Bass).energy);
    QVERIFY(mid.energy > 100.0 * a.band(AudioReactiveAnalyzer::Treble).energy);
}

void AudioReactive_Test::trebleTone()
{
    AudioReactiveAnalyzer a(kRate);
    feed(a, sine(8000.0, 1.0, 0.5));

    const auto &treble = a.band(AudioReactiveAnalyzer::Treble);
    QVERIFY(treble.level > 0.9);
    QVERIFY(treble.energy > 100.0 * a.band(AudioReactiveAnalyzer::Bass).energy);
    QVERIFY(treble.energy > 100.0 * a.band(AudioReactiveAnalyzer::Mid).energy);
}

void AudioReactive_Test::autoGainNormalizesQuietSignal()
{
    // A very quiet line-in still drives the lights at full scale...
    AudioReactiveAnalyzer quiet(kRate);
    feed(quiet, sine(80.0, 1.0, 0.01));
    QVERIFY(quiet.band(AudioReactiveAnalyzer::Bass).level > 0.9);

    // ...while without auto-gain it stays low
    AudioReactiveAnalyzer fixed(kRate);
    fixed.setAutoGain(false);
    feed(fixed, sine(80.0, 1.0, 0.01));
    QVERIFY(fixed.band(AudioReactiveAnalyzer::Bass).level < 0.05);
}

void AudioReactive_Test::sensitivityScalesFixedGain()
{
    AudioReactiveAnalyzer low(kRate), high(kRate);
    low.setAutoGain(false);
    high.setAutoGain(false);
    high.setSensitivity(4.0);
    feed(low, sine(80.0, 1.0, 0.1));
    feed(high, sine(80.0, 1.0, 0.1));

    const double l = low.band(AudioReactiveAnalyzer::Bass).level;
    const double h = high.band(AudioReactiveAnalyzer::Bass).level;
    QVERIFY(l > 0.05 && l < 0.2);
    QVERIFY(std::abs(h - 4.0 * l) < 0.05);

    // clamped to the documented range
    high.setSensitivity(100.0);
    QCOMPARE(high.sensitivity(), 10.0);
    high.setSensitivity(0.0);
    QCOMPARE(high.sensitivity(), 0.1);
}

void AudioReactive_Test::kickDrumOnsets()
{
    // 8 seconds at 120 BPM = 16 kicks
    AudioReactiveAnalyzer a(kRate);
    feed(a, kicks(120.0, 8.0));

    const int hits = a.band(AudioReactiveAnalyzer::Bass).onsetCount;
    QVERIFY2(hits >= 15 && hits <= 17, qPrintable(QString::number(hits)));
    // kicks have (almost) no treble content
    QVERIFY(a.band(AudioReactiveAnalyzer::Treble).onsetCount < hits / 2);
}

void AudioReactive_Test::steadyToneHasSingleOnset()
{
    AudioReactiveAnalyzer a(kRate);
    feed(a, sine(80.0, 3.0, 0.5));
    QCOMPARE(a.band(AudioReactiveAnalyzer::Bass).onsetCount, 1);
}

void AudioReactive_Test::blockSizeIndependence()
{
    const std::vector<float> signal = kicks(128.0, 4.0);
    AudioReactiveAnalyzer a(kRate), b(kRate);
    feed(a, signal, 128);
    feed(b, signal, 1500);

    for (int i = 0; i < AudioReactiveAnalyzer::BandCount; i++)
    {
        const auto band = AudioReactiveAnalyzer::Band(i);
        QCOMPARE(a.band(band).onsetCount, b.band(band).onsetCount);
        QVERIFY(std::abs(a.band(band).level - b.band(band).level) < 1e-9);
    }
}

void AudioReactive_Test::tempoFromClickTrack()
{
    AudioReactiveAnalyzer a(kRate);
    feed(a, kicks(120.0, 20.0));

    const double bpm = a.bpm();
    QVERIFY2(std::abs(bpm - 120.0) < 3.0, qPrintable(QString::number(bpm)));
    QVERIFY(a.beatCount() > 10);
}

void AudioReactive_Test::int16Downmix()
{
    // Stereo with the tone on the left channel only
    const std::vector<float> tone = sine(1000.0, 1.0, 0.5);
    std::vector<int16_t> stereo(tone.size() * 2, 0);
    for (size_t i = 0; i < tone.size(); i++)
        stereo[i * 2] = int16_t(tone[i] * 32767.0f);

    AudioReactiveAnalyzer a(kRate);
    a.processInt16(stereo.data(), int(tone.size()), 2);
    QVERIFY(a.band(AudioReactiveAnalyzer::Mid).level > 0.9);
    QVERIFY(a.rms() > 0.15 && a.rms() < 0.2); // 0.25 amplitude sine -> 0.177 RMS
}

QTEST_MAIN(AudioReactive_Test)
