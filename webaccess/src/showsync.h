/*
  Q Light Controller Plus
  showsync.h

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

#ifndef SHOWSYNC_H
#define SHOWSYNC_H

#include <QElapsedTimer>
#include <QStringList>
#include <QList>

class Show;
class Doc;

/**
 * A Show that follows the clock of another computer: the music plays on
 * the sound PC (the /player page in a browser) and that page sends where
 * the song is. The Show starts, pauses, jumps and stops with it; its own
 * audio tracks are muted meanwhile, so this PC plays only the lights.
 *
 * Commands (after QLC+LIVE|):
 *   syncshows                       -> LIVE|syncshows|id|name|durationMs|audio|...
 *   sync|showId|play|timeMs         every ~250 ms while playing
 *   sync|showId|pause|timeMs
 *   sync|showId|stop
 * Reply: LIVE|syncstate|showId|state|timeMs|corrections
 */
class ShowSync
{
public:
    explicit ShowSync(Doc *doc);
    ~ShowSync();

    QString showsMessage() const;
    QString handle(const QStringList &args);

    /** Restart the Show when the music and the lights are further apart
     *  than this (a restart costs a flicker; small drifts are left alone) */
    static constexpr int kMaxDriftMs = 150;
    /** Pure decision: does a Show started at @a refPos, @a elapsedMs ago,
     *  have to jump to @a reportedMs? */
    static bool needsSeek(qint64 refPos, qint64 elapsedMs, qint64 reportedMs);

    /** Stop following (the Show stops, the audio tracks get their sound back) */
    void release();

    quint32 showId() const { return m_showId; }
    int corrections() const { return m_corrections; }

private:
    void startAt(Show *show, quint32 timeMs);
    void stopShow();
    QString stateMessage(const QString &state, qint64 timeMs) const;

    Doc *m_doc;
    quint32 m_showId;
    bool m_playing = false;
    bool m_paused = false;
    qint64 m_refPos = 0;
    QElapsedTimer m_clock;
    QList<quint32> m_mutedTracks;
    int m_corrections = 0;
};

#endif
