/*
  Q Light Controller Plus
  musicanalysis.cpp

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

#include <QObject>
#include <algorithm>
#include <cstring>
#include <cmath>

#include "musicanalysis.h"
#include "audioplugincache.h"
#include "audiodecoder.h"
#include "beattracker.h"

namespace
{
/* the onset of a transient comes out this late (analysis window) */
constexpr double kOnsetLatencyHops = 0.0;   // calibrated in the unit test, see below

double interp(const std::vector<double> &v, double x)
{
    if (x < 0 || x >= double(v.size() - 1))
        return 0;
    const size_t i = size_t(x);
    const double f = x - double(i);
    return v[i] * (1.0 - f) + v[i + 1] * f;
}

/* how well beats of @a period frames at @a phase line up with the onsets */
double combScore(const std::vector<double> &onset, double period, double phase)
{
    double sum = 0;
    int n = 0;
    for (double x = phase; x < double(onset.size() - 1); x += period, n++)
        sum += interp(onset, x);
    return n > 0 ? sum / n : 0;
}

/* @a onset is already smoothed: a beat half a hop off still counts */
double bestPhase(const std::vector<double> &onset, double period, double *score, double step = 0.5)
{
    double best = 0, bestScore = -1;
    for (double ph = 0; ph < period; ph += step)
    {
        const double s = combScore(onset, period, ph);
        if (s > bestScore)
        {
            bestScore = s;
            best = ph;
        }
    }
    if (score)
        *score = bestScore;
    return best;
}

double percentile(std::vector<double> v, double p)
{
    if (v.empty())
        return 0;
    std::sort(v.begin(), v.end());
    const size_t i = size_t(qBound(0.0, p, 1.0) * double(v.size() - 1));
    return v[i];
}
}

QString MusicAnalysis::kindLabel(const QString &kind)
{
    if (kind == "intro")   return QStringLiteral("Intro");
    if (kind == "verse")   return QStringLiteral("Verso");
    if (kind == "build")   return QStringLiteral("Subida");
    if (kind == "chorus")  return QString::fromUtf8("Refrão");
    if (kind == "drop")    return QStringLiteral("Drop");
    if (kind == "break")   return QStringLiteral("Pausa");
    if (kind == "outro")   return QStringLiteral("Final");
    return kind;
}

MusicAnalysis::Result MusicAnalysis::analyzeSamples(const std::vector<float> &mono, int sampleRate)
{
    Result r;
    if (sampleRate <= 0 || mono.size() < size_t(sampleRate) * 8)
    {
        r.error = QObject::tr("A música é demasiado curta para analisar (mínimo 8 segundos).");
        return r;
    }
    r.durationMs = double(mono.size()) * 1000.0 / sampleRate;

    // 1. onset strength, one value per 512-sample hop
    BeatOnsetExtractor extractor(sampleRate);
    std::vector<double> onset;
    onset.reserve(mono.size() / 512 + 8);
    const int block = 8192;
    for (size_t i = 0; i < mono.size(); i += block)
        extractor.push(mono.data() + i, int(std::min<size_t>(block, mono.size() - i)), onset);
    const double rate = extractor.frameRateHz();
    if (onset.size() < 64)
    {
        r.error = QObject::tr("Não foi possível ler ritmo nesta música.");
        return r;
    }
    double mean = 0;
    for (double v : onset)
        mean += v;
    mean /= double(onset.size());
    std::vector<double> centered(onset.size());
    for (size_t i = 0; i < onset.size(); i++)
        centered[i] = onset[i] - mean;

    // 2. tempo: harmonic comb over the autocorrelation of the whole song,
    // with a soft preference for 120 BPM (octave errors)
    const int maxLag = int(4.0 * 60.0 * rate / 60.0) + 2;
    std::vector<double> acf(size_t(maxLag) + 1, 0.0);
    for (int lag = 1; lag <= maxLag; lag++)
    {
        double s = 0;
        for (size_t i = size_t(lag); i < centered.size(); i++)
            s += centered[i] * centered[i - size_t(lag)];
        acf[size_t(lag)] = s / double(centered.size() - size_t(lag));
    }
    double bestBpm = 0, bestScore = -1e300, secondScore = -1e300;
    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.05)
    {
        const double lag = 60.0 * rate / bpm;
        double s = 0;
        static const double weights[] = { 1.0, 0.7, 0.45, 0.3 };
        for (int h = 1; h <= 4; h++)
            s += weights[h - 1] * interp(acf, lag * h);
        const double octaves = std::log2(bpm / 120.0);
        s *= std::exp(-0.5 * (octaves / 0.9) * (octaves / 0.9));
        if (s > bestScore)
        {
            secondScore = bestScore;
            bestScore = s;
            bestBpm = bpm;
        }
    }
    if (bestBpm <= 0 || bestScore <= 0)
    {
        r.error = QObject::tr("Não foi possível encontrar a batida desta música.");
        return r;
    }

    // 3. refine tempo and phase together over the whole song: a tempo a
    // hair off would drift away from the beats by the end. Coarse, then fine
    std::vector<double> smooth(onset.size(), 0.0);
    for (size_t i = 1; i + 1 < onset.size(); i++)
        smooth[i] = 0.25 * onset[i - 1] + 0.5 * onset[i] + 0.25 * onset[i + 1];
    double bestPeriod = 60.0 * rate / bestBpm;
    double phaseScore = 0;
    double phase = bestPhase(smooth, bestPeriod, &phaseScore);
    double center = bestBpm;
    for (const double span : { 0.6, 0.06 })
    {
        const double stepBpm = span / 10.0;
        const double from = center - span, to = center + span + stepBpm / 2;
        for (double bpm = from; bpm <= to; bpm += stepBpm)
        {
            const double period = 60.0 * rate / bpm;
            double s = 0;
            const double ph = bestPhase(smooth, period, &s);
            if (s > phaseScore)
            {
                phaseScore = s;
                bestPeriod = period;
                phase = ph;
            }
        }
        center = 60.0 * rate / bestPeriod;
    }
    phase = bestPhase(smooth, bestPeriod, &phaseScore, 0.125);
    r.bpm = std::round(60.0 * rate / bestPeriod * 100.0) / 100.0;
    r.confidence = qBound(0.0, (bestScore - std::max(0.0, secondScore)) / bestScore + 0.5, 1.0);

    // 4. bar lines: the music starts on beat 1, so the first beat with real
    // sound is a downbeat (more reliable than guessing from accents)
    const double hopMs = 1000.0 / rate;
    double firstBeat = (phase - kOnsetLatencyHops) * hopMs;
    const double periodMs = bestPeriod * hopMs;
    {
        std::vector<double> rms;
        for (double t = firstBeat; t < r.durationMs; t += periodMs)
        {
            const size_t a = size_t(std::max(0.0, t) * sampleRate / 1000.0);
            const size_t b = std::min(mono.size(), size_t((t + periodMs) * sampleRate / 1000.0));
            double sum = 0;
            for (size_t i = a; i < b; i++)
                sum += double(mono[i]) * double(mono[i]);
            rms.push_back(b > a ? std::sqrt(sum / double(b - a)) : 0.0);
        }
        const double loud = percentile(rms, 0.9);
        for (size_t i = 0; i < rms.size(); i++)
            if (rms[i] > loud * 0.2)
            {
                firstBeat += double(i) * periodMs;
                break;
            }
        // keep the bar lines but start the grid at the first bar of the song
        while (firstBeat - 4 * periodMs >= 0)
            firstBeat -= 4 * periodMs;
    }
    r.firstBeatMs = std::max(0.0, firstBeat);

    // 5. loudness of every beat
    const double beatMs = r.beatMs();
    std::vector<double> energy;
    for (double t = r.firstBeatMs; t + beatMs <= r.durationMs + 1; t += beatMs)
    {
        const size_t a = size_t(t * sampleRate / 1000.0);
        const size_t b = std::min(mono.size(), size_t((t + beatMs) * sampleRate / 1000.0));
        double s = 0;
        for (size_t i = a; i < b; i++)
            s += double(mono[i]) * double(mono[i]);
        energy.push_back(b > a ? std::sqrt(s / double(b - a)) : 0.0);
    }
    const double ref = std::max(1e-6, percentile(energy, 0.95));
    for (double e : energy)
        r.beatEnergy.append(float(qBound(0.0, e / ref, 1.0)));

    // 6. parts of the song: phrases of 8 bars, by loudness
    const int beatsPerPhrase = 32;
    QVector<Section> phrases;
    for (int b = 0; b < r.beatEnergy.count(); b += beatsPerPhrase)
    {
        const int n = std::min(beatsPerPhrase, int(r.beatEnergy.count()) - b);
        if (n < 8 && !phrases.isEmpty())
        {
            phrases.last().bars += (n + 3) / 4;
            phrases.last().endMs = r.durationMs;
            break;
        }
        Section s;
        s.firstBar = b / 4;
        s.bars = (n + 3) / 4;
        s.startMs = r.firstBeatMs + b * beatMs;
        s.endMs = std::min(r.durationMs, s.startMs + n * beatMs);
        double sum = 0, head = 0, tail = 0;
        for (int i = 0; i < n; i++)
        {
            sum += r.beatEnergy.at(b + i);
            if (i < n / 4)
                head += r.beatEnergy.at(b + i);
            if (i >= n - n / 4)
                tail += r.beatEnergy.at(b + i);
        }
        s.energy = sum / n;
        // rising inside the phrase: a build-up
        s.kind = (n >= 8 && tail > head * 1.35 && tail - head > 0.15 * std::max(1, n / 4)) ? "build" : QString();
        phrases.append(s);
    }
    if (phrases.isEmpty())
    {
        r.ok = true;
        return r;
    }
    if (r.firstBeatMs > 0)
        phrases.first().startMs = 0;

    std::vector<double> levels;
    for (const Section &s : phrases)
        levels.push_back(s.energy);
    const double high = percentile(levels, 0.75);
    const double low = percentile(levels, 0.25);
    const double maxE = *std::max_element(levels.begin(), levels.end());
    for (int i = 0; i < phrases.count(); i++)
    {
        Section &s = phrases[i];
        const double prev = i > 0 ? phrases.at(i - 1).energy : s.energy;
        if (!s.kind.isEmpty())
            ;   // build, already known
        else if (s.energy >= high * 0.97 && s.energy >= maxE * 0.75)
            s.kind = (i > 0 && s.energy > prev * 1.35) ? "drop" : "chorus";
        else if (s.energy <= low * 1.03 && i > 0 && prev >= high * 0.9)
            s.kind = "break";
        else
            s.kind = "verse";
        s.energy = maxE > 0 ? s.energy / maxE : 0;
    }
    // quiet start and end
    if (phrases.count() > 2)
    {
        if (phrases.first().energy < 0.7 && phrases.first().kind != "chorus" && phrases.first().kind != "drop")
            phrases.first().kind = "intro";
        if (phrases.last().energy < 0.8 && phrases.last().kind != "drop")
            phrases.last().kind = "outro";
    }
    // the same kind next to each other is one part (a drop is only its start)
    for (const Section &s : std::as_const(phrases))
    {
        if (!r.sections.isEmpty() && r.sections.last().kind == s.kind && s.kind != "build")
        {
            Section &last = r.sections.last();
            last.energy = (last.energy * last.bars + s.energy * s.bars) / (last.bars + s.bars);
            last.bars += s.bars;
            last.endMs = s.endMs;
            if (last.kind == "drop")
                last.kind = "chorus";   // a drop that keeps going is a chorus after its first phrase
            continue;
        }
        r.sections.append(s);
    }
    r.ok = true;
    return r;
}

MusicAnalysis::Result MusicAnalysis::analyzeFile(AudioPluginCache *cache, const QString &path)
{
    Result r;
    AudioDecoder *decoder = cache ? cache->getDecoderForFile(path) : nullptr;
    if (decoder == nullptr)
    {
        r.error = QObject::tr("Não consigo abrir este ficheiro de áudio.");
        return r;
    }
    decoder->seek(0);
    const AudioParameters ap = decoder->audioParameters();
    const int channels = std::max(1, ap.channels());
    const int sampleSize = ap.sampleSize();
    const int sampleRate = int(ap.sampleRate());
    if (sampleSize <= 0 || sampleRate <= 0)
    {
        delete decoder;
        r.error = QObject::tr("Formato de áudio desconhecido.");
        return r;
    }

    std::vector<float> mono;
    mono.reserve(size_t(sampleRate) * 300);
    std::vector<char> buffer(size_t(sampleSize * channels) * 4096);
    std::vector<char> pending;
    while (true)
    {
        const qint64 n = decoder->read(buffer.data(), qint64(buffer.size()));
        if (n <= 0)
            break;
        pending.insert(pending.end(), buffer.data(), buffer.data() + n);
        const size_t frameBytes = size_t(sampleSize * channels);
        const size_t frames = pending.size() / frameBytes;
        for (size_t f = 0; f < frames; f++)
        {
            double sum = 0;
            for (int c = 0; c < channels; c++)
            {
                const char *p = pending.data() + f * frameBytes + size_t(c * sampleSize);
                double v = 0;
                switch (ap.format())
                {
                    case PCM_S8:    v = double(qint8(*p)) / 128.0; break;
                    case PCM_S16LE: { qint16 x; memcpy(&x, p, 2); v = double(x) / 32768.0; } break;
                    case PCM_S24LE: { qint32 x; memcpy(&x, p, 4); x = (x << 8) >> 8; v = double(x) / 8388608.0; } break;
                    case PCM_S32LE: { qint32 x; memcpy(&x, p, 4); v = double(x) / 2147483648.0; } break;
                    default: break;
                }
                sum += v;
            }
            mono.push_back(float(sum / channels));
        }
        pending.erase(pending.begin(), pending.begin() + long(frames * frameBytes));
        if (mono.size() > size_t(sampleRate) * 60 * 20)   // 20 minutes is plenty
            break;
    }
    delete decoder;
    return analyzeSamples(mono, sampleRate);
}
