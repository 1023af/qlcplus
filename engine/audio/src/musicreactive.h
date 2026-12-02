/*
  Q Light Controller Plus
  musicreactive.h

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

#ifndef MUSICREACTIVE_H
#define MUSICREACTIVE_H

#include <QObject>
#include <QElapsedTimer>
#include <QTimer>
#include <QHash>
#include <QSet>

#include "audioreactiveanalyzer.h"
#include "audioreactivecapture.h"
#include "musicreactiveconfig.h"

class Doc;

/** @addtogroup engine_audio Audio
 * @{
 */

/**
 * The Music Reactive engine: listens to an audio source, analyzes it and
 * applies the project rules (Doc::musicReactiveConfig()) to functions.
 *
 * All the rule logic lives in applyAnalysis()/processTimeouts(), which are
 * independent from the audio hardware so they can be unit tested.
 */
class MusicReactive final : public QObject
{
    Q_OBJECT

public:
    /** One analysis result, as shown by the UI and consumed by the rules */
    struct Snapshot
    {
        double level[3] = { 0, 0, 0 };   ///< bass, mid, treble [0..1]
        bool hit[3] = { false, false, false };
        double volume = 0.0;              ///< overall level [0..1]
        bool beat = false;
        double bpm = 0.0;
        double beatPulse = 0.0;           ///< 1 on a beat, decays to 0
    };

    explicit MusicReactive(Doc *doc, QObject *parent = nullptr);
    ~MusicReactive() override;

    /** Start listening to the source configured in the project */
    bool start();
    void stop();
    bool isRunning() const { return m_running; }
    QString errorString() const { return m_error; }

    /** Audio samples received since start(): 0 means the source sends nothing */
    qint64 samplesReceived() const { return m_samplesReceived; }
    /** Capture format and counters, plus the samples analysed */
    QString diagnostics() const;
    /** True when audio arrived in the last second */
    bool receivingAudio() const { return m_lastSamples >= 0 && now() - m_lastSamples < 1000; }

    /** Re-read analyzer settings from the project configuration */
    void applySettings();

    const Snapshot &lastSnapshot() const { return m_snapshot; }

    /** Feed audio directly (used by the capture, and by tests) */
    void processSamples(const float *mono, int count, int sampleRate);

    /** Apply the rules to an analysis result at time @a nowMs */
    void applyAnalysis(const Snapshot &snapshot, qint64 nowMs);

    /** Stop the flashed functions whose hold time expired */
    void processTimeouts(qint64 nowMs);

    /** Release everything the engine started or overrode */
    void releaseAll();

    static double ruleLevel(const Snapshot &snapshot, MusicReactiveConfig::Trigger trigger);
    static bool ruleHit(const Snapshot &snapshot, MusicReactiveConfig::Trigger trigger);

signals:
    /** Emitted at most every 30 ms with the latest analysis */
    void snapshotUpdated();
    void runningChanged(bool running);
    void errorOccurred(const QString &message);

private slots:
    void slotSamples(const QVector<float> &mono, int sampleRate);
    void slotTick();

private:
    qint64 now() const { return m_clock.elapsed(); }

private:
    Doc *m_doc;
    AudioReactiveCapture *m_capture;
    AudioReactiveAnalyzer m_analyzer;
    bool m_running;
    QString m_error;
    Snapshot m_snapshot;
    Snapshot m_pending;           ///< hits accumulated between two UI updates
    QElapsedTimer m_clock;
    qint64 m_lastEmit;
    QTimer m_tick;

    /** Flash: function id -> time at which it must be stopped */
    QHash<quint32, qint64> m_flashUntil;
    /** Functions started by the engine (stopped on release) */
    QSet<quint32> m_started;
    /** Intensity overrides: function id -> attribute override id */
    QHash<quint32, int> m_intensityOverride;
    int m_lastBpm;
    qint64 m_samplesReceived = 0;
    qint64 m_lastSamples = -1;
    qint64 m_lastTrackerBeat = -1;
};

/** @} */

#endif // MUSICREACTIVE_H
