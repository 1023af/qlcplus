/*
  Q Light Controller Plus
  musicanalysis.h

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

#ifndef MUSICANALYSIS_H
#define MUSICANALYSIS_H

#include <QString>
#include <QVector>
#include <vector>

class AudioPluginCache;

/** @addtogroup engine_audio Audio
 * @{
 */

/**
 * Offline analysis of a whole song, for the Show Manager timeline:
 * exact tempo and first beat (a beat grid that does not drift like a rounded
 * BPM would), the bar where the music starts, the loudness of every beat and
 * the parts of the song (intro, verse, build-up, chorus, drop, break, outro).
 *
 * The onsets come from the same front end as the live beat tracker
 * (BeatOnsetExtractor); tempo and phase are fitted over the whole song.
 */
class MusicAnalysis
{
public:
    struct Section
    {
        double startMs = 0;
        double endMs = 0;
        int firstBar = 0;
        int bars = 0;
        double energy = 0;   ///< 0..1, relative to the loudest part
        QString kind;        ///< intro, verse, build, chorus, drop, break, outro
    };

    struct Result
    {
        bool ok = false;
        QString error;
        double bpm = 0;
        double firstBeatMs = 0;    ///< a beat on bar line 1 (a downbeat)
        double durationMs = 0;
        double confidence = 0;     ///< 0..1
        QVector<float> beatEnergy; ///< loudness of every beat from firstBeatMs, 0..1
        QVector<Section> sections;

        double beatMs() const { return bpm > 0 ? 60000.0 / bpm : 0; }
    };

    /** Decode @a path with the QLC+ audio plugins and analyse it */
    static Result analyzeFile(AudioPluginCache *cache, const QString &path);

    /** Analyse mono samples in [-1, 1] */
    static Result analyzeSamples(const std::vector<float> &mono, int sampleRate);

    /** Portuguese name of a section kind ("Refrão" for "chorus"...) */
    static QString kindLabel(const QString &kind);
};

/** @} */

#endif
