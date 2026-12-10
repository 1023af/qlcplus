/*
  Q Light Controller Plus
  theatrecueengine.h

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

#ifndef THEATRECUEENGINE_H
#define THEATRECUEENGINE_H

#include <QVector>
#include <QString>
#include <QMap>
#include <QHash>
#include <QPair>

/**
 * Theatre style cue stack playback, independent from the rest of QLC+ so it
 * can be tested on its own.
 *
 * - Tracking: a cue only stores what changes. The state of cue N is every
 *   value of cues 0..N, later cues overriding earlier ones.
 * - Split fades: channels going up use the cue fade-in time, channels going
 *   down use the fade-out time.
 * - Follow: a cue with followMs >= 0 fires the next one by itself, followMs
 *   after its own fade has completed. followMs < 0 waits for GO.
 */
class TheatreCueEngine final
{
public:
    typedef QPair<quint32, quint32> Key;   // fixture id, channel index
    typedef QMap<Key, uchar> Values;

    struct Cue
    {
        QString number;       //! "1", "1.5", "12"...
        QString label;
        QString notes;
        int fadeInMs = 3000;
        int fadeOutMs = 3000;
        int followMs = -1;    //! < 0: manual GO
        int delayMs = 0;      //! wait before the fade starts
        QHash<quint32, int> fixtureDelayMs;   //! cascade: extra wait per light
        Values values;        //! only the channels this cue changes

        bool operator==(const Cue &o) const
        {
            return number == o.number && label == o.label && notes == o.notes &&
                   fadeInMs == o.fadeInMs && fadeOutMs == o.fadeOutMs && followMs == o.followMs &&
                   delayMs == o.delayMs && fixtureDelayMs == o.fixtureDelayMs && values == o.values;
        }
    };

    TheatreCueEngine() = default;

    /** Replace the cue list. Playback keeps going from the current output */
    void setCues(const QVector<Cue> &cues);
    const QVector<Cue> &cues() const { return m_cues; }

    /** Tracked state of cue @a index (all values of cues 0..index) */
    Values trackedState(int index) const;

    /** Next cue (wraps to nothing past the end) */
    bool go(qint64 nowMs);
    /** Previous cue, with @a backFadeMs fade */
    bool back(qint64 nowMs, int backFadeMs = 1000);
    /** Jump to cue @a index with its own times */
    /** Jump to @a index; @a fadeMs >= 0 overrides the cue's own fade
     *  ("go to cue 12 in 2 s", as on Eos) */
    bool gotoCue(int index, qint64 nowMs, int fadeMs = -1);
    /** Stop playback: the cue stack stops sending values */
    void release();

    /** HOLD: freeze the running fade (and follow timers) / continue it */
    void pause(qint64 nowMs);
    void resume(qint64 nowMs);
    bool isPaused() const { return m_paused; }

    /** Manual crossfade: when on, every GO waits for the fader instead
     *  of running on time. @a level 0-100 is the fader position */
    void setManualMode(bool on) { m_manualMode = on; }
    bool manualMode() const { return m_manualMode; }
    void setManualLevel(int level, qint64 nowMs);
    int manualLevel() const { return m_manualLevel; }
    bool isManual() const { return m_manual; }

    /** Rehearsal: every cue change is instant (no fades, no delays).
     *  Follows still wait their own time */
    void setQuickFades(bool on) { m_quick = on; }
    bool quickFades() const { return m_quick; }
    /** Time (engine clock) the current cue was started */
    qint64 currentStartMs() const { return m_startMs; }

    /** Output at @a nowMs. Also fires follow cues */
    Values tick(qint64 nowMs);

    bool isActive() const { return m_current >= 0; }
    int currentIndex() const { return m_current; }
    /** 0-100 progress of the running fade (100 when complete) */
    int progress(qint64 nowMs) const;

    /*********************************************************************
     * Cue number helpers
     *********************************************************************/
    /** "1.5" < "2" < "10": numeric compare, falls back to text */
    static bool numberLess(const QString &a, const QString &b);
    /** Index where cue @a number must be inserted to keep the order */
    int insertIndex(const QString &number) const;
    /** Index of cue @a number, -1 if missing */
    int indexOf(const QString &number) const;

    /** Cue number, label and notes are kept in a chaser step note
     *  as "number|label|notes" (readable in the Chaser editor too) */
    static QString packNote(const Cue &cue);
    static void unpackNote(const QString &note, int index, Cue &cue);

private:
    void startTransition(int target, qint64 nowMs, int inMs, int outMs, bool allowManual = true);
    int transitionLength() const;

private:
    QVector<Cue> m_cues;
    int m_current = -1;
    Values m_from;
    Values m_to;
    Values m_last;            //! last output, start point of the next fade
    qint64 m_startMs = 0;
    int m_inMs = 0;
    int m_outMs = 0;
    int m_delayMs = 0;
    QHash<quint32, int> m_fxDelay;   //! cascade of the running transition
    int m_fxDelayMax = 0;
    bool m_paused = false;
    qint64 m_pausedAt = 0;
    bool m_manualMode = false;
    bool m_manual = false;    //! this transition follows the fader
    int m_manualLevel = 0;
    bool m_quick = false;
    qint64 elapsedAt(qint64 nowMs) const;
};

#endif
