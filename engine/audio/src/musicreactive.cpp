/*
  Q Light Controller Plus
  musicreactive.cpp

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

#include <QDebug>
#include <cmath>

#include "musicreactive.h"
#include "inputoutputmap.h"
#include "mastertimer.h"
#include "function.h"
#include "doc.h"

#define UI_UPDATE_MS    30
#define TICK_MS         10
#define BEAT_PULSE_DECAY 0.85

MusicReactive::MusicReactive(Doc *doc, QObject *parent)
    : QObject(parent)
    , m_doc(doc)
    , m_capture(new AudioReactiveCapture(this))
    , m_running(false)
    , m_lastEmit(0)
    , m_lastBpm(0)
{
    Q_ASSERT(m_doc != nullptr);
    m_clock.start();

    connect(m_capture, &AudioReactiveCapture::samplesReady, this, &MusicReactive::slotSamples);
    m_tick.setInterval(TICK_MS);
    connect(&m_tick, &QTimer::timeout, this, &MusicReactive::slotTick);

    // A new/loaded project invalidates every reference we hold
    connect(m_doc, &Doc::clearing, this, &MusicReactive::stop);
}

MusicReactive::~MusicReactive()
{
    stop();
}

void MusicReactive::applySettings()
{
    const MusicReactiveConfig &cfg = m_doc->musicReactiveConfig();
    m_analyzer.setSensitivity(cfg.sensitivity);
    m_analyzer.setAutoGain(cfg.autoGain);
    m_analyzer.setOnsetThreshold(cfg.onsetThreshold);
}

bool MusicReactive::start()
{
    stop();
    m_error.clear();
    applySettings();
    m_analyzer.reset();

    const MusicReactiveConfig &cfg = m_doc->musicReactiveConfig();
    AudioReactiveCapture::Device device;
    device.kind = cfg.sourceKind == MusicReactiveConfig::SystemLoopback ?
                      AudioReactiveCapture::Loopback : AudioReactiveCapture::Input;
    device.id = cfg.deviceId;
    device.name = cfg.deviceName;

    qDebug() << "[MusicReactive] start" << (device.kind == AudioReactiveCapture::Loopback ? "loopback" : "input")
             << device.id << device.name;
    if (!m_capture->start(device))
    {
        m_error = m_capture->errorString();
        emit errorOccurred(m_error);
        return false;
    }

    m_running = true;
    m_samplesReceived = 0;
    m_lastSamples = -1;
    m_lastTrackerBeat = -1;
    m_tick.start();
    emit runningChanged(true);
    return true;
}

QString MusicReactive::diagnostics() const
{
    if (!m_running)
        return QString();
    const QString capture = m_capture->diagnostics();
#ifndef QLC_ULTIMATE_BUILD
#define QLC_ULTIMATE_BUILD "unknown"
#endif
    return QString("build %1 · %2%3amostras analisadas %4")
            .arg(QLC_ULTIMATE_BUILD)
            .arg(capture, capture.isEmpty() ? QString() : QString(" · "))
            .arg(m_samplesReceived);
}

void MusicReactive::stop()
{
    qDebug() << "[MusicReactive] stop requested, running" << m_running;
    m_tick.stop();
    m_capture->stop();
    releaseAll();
    m_snapshot = Snapshot();
    m_pending = Snapshot();

    if (m_running)
    {
        m_running = false;
        emit runningChanged(false);
        emit snapshotUpdated();
    }
}

void MusicReactive::slotSamples(const QVector<float> &mono, int sampleRate)
{
    processSamples(mono.constData(), mono.size(), sampleRate);
}

void MusicReactive::processSamples(const float *mono, int count, int sampleRate)
{
    m_samplesReceived += count;
    m_lastSamples = now();
    m_analyzer.setSampleRate(sampleRate);
    if (m_analyzer.process(mono, count) == 0 && !m_analyzer.beat())
        return;

    Snapshot s;
    for (int b = 0; b < AudioReactiveAnalyzer::BandCount; b++)
    {
        const AudioReactiveAnalyzer::BandState &band = m_analyzer.band(AudioReactiveAnalyzer::Band(b));
        s.level[b] = band.level;
        s.hit[b] = band.onset;
    }
    s.volume = qMax(s.level[0], qMax(s.level[1], s.level[2]));
    // The tempo tracker needs several seconds of steady music to lock: until
    // it reports beats, a bass hit counts as a beat so that "Beat" rules work
    const qint64 nowMs = now();
    if (m_analyzer.beat())
        m_lastTrackerBeat = nowMs;
    const bool trackerLocked = m_lastTrackerBeat >= 0 && nowMs - m_lastTrackerBeat < 2500;
    s.beat = m_analyzer.beat() || (!trackerLocked && s.hit[0]);
    s.bpm = m_analyzer.bpm();
    s.beatPulse = s.beat ? 1.0 : m_snapshot.beatPulse * BEAT_PULSE_DECAY;

    applyAnalysis(s, nowMs);
}

double MusicReactive::ruleLevel(const Snapshot &s, MusicReactiveConfig::Trigger trigger)
{
    switch (trigger)
    {
        case MusicReactiveConfig::Bass:   return s.level[0];
        case MusicReactiveConfig::Mid:    return s.level[1];
        case MusicReactiveConfig::Treble: return s.level[2];
        case MusicReactiveConfig::Beat:   return s.beatPulse;
        case MusicReactiveConfig::Volume: return s.volume;
    }
    return 0.0;
}

bool MusicReactive::ruleHit(const Snapshot &s, MusicReactiveConfig::Trigger trigger)
{
    switch (trigger)
    {
        case MusicReactiveConfig::Bass:   return s.hit[0];
        case MusicReactiveConfig::Mid:    return s.hit[1];
        case MusicReactiveConfig::Treble: return s.hit[2];
        case MusicReactiveConfig::Beat:   return s.beat;
        case MusicReactiveConfig::Volume: return s.hit[0] || s.hit[1] || s.hit[2];
    }
    return false;
}

void MusicReactive::applyAnalysis(const Snapshot &s, qint64 nowMs)
{
    m_snapshot = s;

    // keep hits visible in the UI until the next refresh
    for (int b = 0; b < 3; b++)
        m_pending.hit[b] = m_pending.hit[b] || s.hit[b];
    m_pending.beat = m_pending.beat || s.beat;

    const MusicReactiveConfig &cfg = m_doc->musicReactiveConfig();
    MasterTimer *timer = m_doc->masterTimer();

    for (const MusicReactiveConfig::Rule &rule : cfg.rules)
    {
        if (!rule.enabled)
            continue;

        Function *function = m_doc->function(rule.functionId);
        if (function == nullptr)
            continue;

        const bool hit = ruleHit(s, rule.trigger);

        switch (rule.action)
        {
            case MusicReactiveConfig::Flash:
                if (hit)
                {
                    if (function->stopped())
                        function->start(timer, FunctionParent::master());
                    m_started.insert(rule.functionId);
                    m_flashUntil[rule.functionId] = nowMs + rule.holdMs;
                }
            break;

            case MusicReactiveConfig::Toggle:
                if (hit)
                {
                    if (function->stopped())
                    {
                        function->start(timer, FunctionParent::master());
                        m_started.insert(rule.functionId);
                    }
                    else
                    {
                        function->stop(FunctionParent::master());
                        m_started.remove(rule.functionId);
                    }
                }
            break;

            case MusicReactiveConfig::Intensity:
            {
                const double level = ruleLevel(s, rule.trigger);
                const double value = rule.minIntensity + (rule.maxIntensity - rule.minIntensity) * level;

                if (!m_intensityOverride.contains(rule.functionId))
                {
                    m_intensityOverride[rule.functionId] =
                        function->requestAttributeOverride(Function::Intensity, value);
                }
                else
                {
                    function->adjustAttribute(value, m_intensityOverride[rule.functionId]);
                }

                if (function->stopped())
                {
                    function->start(timer, FunctionParent::master());
                    m_started.insert(rule.functionId);
                }
            }
            break;
        }
    }

    if (cfg.syncTempo && s.bpm >= 40.0)
    {
        const int bpm = int(std::lround(s.bpm));
        if (bpm != m_lastBpm)
        {
            InputOutputMap *ioMap = m_doc->inputOutputMap();
            if (ioMap->beatGeneratorType() == InputOutputMap::Disabled)
                ioMap->setBeatGeneratorType(InputOutputMap::Internal);
            if (ioMap->beatGeneratorType() == InputOutputMap::Internal)
                ioMap->setBpmNumber(bpm);
            m_lastBpm = bpm;
        }
    }

    processTimeouts(nowMs);

    if (nowMs - m_lastEmit >= UI_UPDATE_MS)
    {
        Snapshot shown = s;
        for (int b = 0; b < 3; b++)
            shown.hit[b] = m_pending.hit[b];
        shown.beat = m_pending.beat;
        m_snapshot = shown;
        m_pending = Snapshot();
        m_lastEmit = nowMs;
        emit snapshotUpdated();
    }
}

void MusicReactive::processTimeouts(qint64 nowMs)
{
    QMutableHashIterator<quint32, qint64> it(m_flashUntil);
    while (it.hasNext())
    {
        it.next();
        if (nowMs < it.value())
            continue;

        Function *function = m_doc->function(it.key());
        if (function != nullptr && !function->stopped())
            function->stop(FunctionParent::master());
        m_started.remove(it.key());
        it.remove();
    }
}

void MusicReactive::slotTick()
{
    processTimeouts(now());
}

void MusicReactive::releaseAll()
{
    for (auto it = m_intensityOverride.constBegin(); it != m_intensityOverride.constEnd(); ++it)
    {
        Function *function = m_doc->function(it.key());
        if (function != nullptr)
            function->releaseAttributeOverride(it.value());
    }
    m_intensityOverride.clear();

    for (quint32 id : std::as_const(m_started))
    {
        Function *function = m_doc->function(id);
        if (function != nullptr && !function->stopped())
            function->stop(FunctionParent::master());
    }
    m_started.clear();
    m_flashUntil.clear();
    m_lastBpm = 0;
}
