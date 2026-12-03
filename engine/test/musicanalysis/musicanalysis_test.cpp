/*
  Q Light Controller Plus
  musicanalysis_test.cpp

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

#include <QtTest>
#include <cmath>
#include <random>

#include "musicanalysis.h"

static const double kPi = 3.14159265358979323846;

/* A synthetic song: kick on every beat, hi-hat on the off-beats, a bass note,
   parts with different loudness (intro, verse, build, drop, break, chorus,
   outro), starting after @a leadMs of quiet room noise */
static std::vector<float> makeSong(double bpm, double leadMs, int sr, QVector<QPair<int, double>> parts)
{
    const double beat = 60.0 / bpm;
    int totalBars = 0;
    for (const auto &p : parts)
        totalBars += p.first;
    const double seconds = leadMs / 1000.0 + totalBars * 4 * beat + 1.0;
    std::vector<float> out(size_t(seconds * sr), 0.0f);
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> noise(-1.0f, 1.0f);
    for (float &v : out)
        v = noise(rng) * 0.002f;

    int bar = 0;
    for (const auto &p : parts)
    {
        for (int b = 0; b < p.first; b++, bar++)
        {
            for (int k = 0; k < 4; k++)
            {
                // a build-up gets louder bar by bar
                double amp = p.second;
                if (amp < 0)
                    amp = 0.25 + 0.75 * double(b) / std::max(1, p.first - 1);
                const double t0 = leadMs / 1000.0 + (bar * 4 + k) * beat;
                const size_t s0 = size_t(t0 * sr);
                for (int i = 0; i < int(0.12 * sr) && s0 + size_t(i) < out.size(); i++)
                {
                    const double t = double(i) / sr;
                    const double kick = std::sin(2 * kPi * (55 + 90 * std::exp(-t * 30)) * t) * std::exp(-t * 18);
                    out[s0 + size_t(i)] += float(amp * 0.8 * kick * (k == 0 ? 1.0 : 0.85));
                }
                // off-beat hat
                const size_t h0 = size_t((t0 + beat / 2) * sr);
                for (int i = 0; i < int(0.03 * sr) && h0 + size_t(i) < out.size(); i++)
                    out[h0 + size_t(i)] += float(amp * 0.25 * noise(rng) * std::exp(-double(i) / sr * 120));
                // sustained bass, louder parts are fuller
                const size_t b0 = s0, b1 = std::min(out.size(), size_t((t0 + beat) * sr));
                for (size_t i = b0; i < b1; i++)
                    out[i] += float(amp * amp * 0.15 * std::sin(2 * kPi * 110 * double(i) / sr));
            }
        }
    }
    return out;
}

class MusicAnalysis_Test final : public QObject
{
    Q_OBJECT

private slots:
    void tempoPhaseAndParts();
    void slowerSong();
    void tooShort();
};

void MusicAnalysis_Test::tempoPhaseAndParts()
{
    const int sr = 44100;
    const double bpm = 126.5, lead = 700;
    const std::vector<float> song = makeSong(bpm, lead, sr, {
        { 8, 0.2 }, { 8, 0.45 }, { 8, -1 }, { 16, 1.0 }, { 8, 0.15 }, { 8, 1.0 }, { 8, 0.2 } });
    const MusicAnalysis::Result r = MusicAnalysis::analyzeSamples(song, sr);
    QVERIFY2(r.ok, qPrintable(r.error));
    qDebug() << "bpm" << r.bpm << "first beat" << r.firstBeatMs << "confidence" << r.confidence;
    QVERIFY2(std::fabs(r.bpm - bpm) < 0.15, qPrintable(QString::number(r.bpm)));

    // the grid lands on the real beats, also at the end of the song
    const double beatMs = 60000.0 / bpm;
    const double off = std::fmod(r.firstBeatMs - lead + 100 * beatMs, beatMs);
    const double err = std::min(off, beatMs - off);
    QVERIFY2(err < 25, qPrintable(QString("first beat %1 ms off").arg(err)));
    const int lastBeat = 60 * 4 - 1;
    const double drift = std::fabs((r.firstBeatMs + (lastBeat + std::round((r.firstBeatMs - lead) / -beatMs)) * r.beatMs())
                                   - (lead + lastBeat * beatMs));
    QVERIFY2(drift < 40, qPrintable(QString("drift %1 ms").arg(drift)));

    // the downbeat: bar lines start on beat 1 of the song
    const double barMs = 4 * beatMs;
    const double barOff = std::fmod(r.firstBeatMs - lead + 100 * barMs, barMs);
    QVERIFY2(std::min(barOff, barMs - barOff) < 30, qPrintable(QString("bar off %1").arg(barOff)));

    QStringList kinds;
    for (const auto &s : r.sections)
        kinds << s.kind;
    qDebug() << kinds;
    QCOMPARE(kinds.first(), QString("intro"));
    QCOMPARE(kinds.last(), QString("outro"));
    QVERIFY(kinds.contains("drop") || kinds.contains("chorus"));
    QVERIFY(kinds.contains("break"));
    QVERIFY(kinds.contains("build"));
    QVERIFY(r.beatEnergy.count() >= 60 * 4 - 2);
    QCOMPARE(MusicAnalysis::kindLabel("chorus"), QString::fromUtf8("Refrão"));
}

void MusicAnalysis_Test::slowerSong()
{
    const int sr = 44100;
    const std::vector<float> song = makeSong(92.0, 1500, sr, { { 8, 0.3 }, { 16, 0.9 }, { 8, 0.3 } });
    const MusicAnalysis::Result r = MusicAnalysis::analyzeSamples(song, sr);
    QVERIFY2(r.ok, qPrintable(r.error));
    qDebug() << "bpm" << r.bpm << "first beat" << r.firstBeatMs;
    QVERIFY2(std::fabs(r.bpm - 92.0) < 0.15 || std::fabs(r.bpm - 184.0) < 0.3, qPrintable(QString::number(r.bpm)));
}

void MusicAnalysis_Test::tooShort()
{
    std::vector<float> s(44100 * 3, 0.0f);
    const MusicAnalysis::Result r = MusicAnalysis::analyzeSamples(s, 44100);
    QVERIFY(!r.ok);
    QVERIFY(!r.error.isEmpty());
}

QTEST_APPLESS_MAIN(MusicAnalysis_Test)
#include "musicanalysis_test.moc"
