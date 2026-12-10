/*
  Q Light Controller Plus
  theatrecueengine.cpp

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

#include <QStringList>
#include <QtGlobal>

#include "theatrecueengine.h"

void TheatreCueEngine::setCues(const QVector<Cue> &cues)
{
    m_cues = cues;
    if (m_current >= m_cues.count())
        m_current = m_cues.count() - 1;
}

TheatreCueEngine::Values TheatreCueEngine::trackedState(int index) const
{
    Values state;
    for (int i = 0; i <= index && i < m_cues.count(); i++)
    {
        for (auto it = m_cues[i].values.cbegin(); it != m_cues[i].values.cend(); ++it)
            state[it.key()] = it.value();
    }
    return state;
}

qint64 TheatreCueEngine::elapsedAt(qint64 nowMs) const
{
    return (m_paused ? m_pausedAt : nowMs) - m_startMs;
}

void TheatreCueEngine::pause(qint64 nowMs)
{
    if (m_paused || m_current < 0)
        return;
    m_paused = true;
    m_pausedAt = nowMs;
}

void TheatreCueEngine::resume(qint64 nowMs)
{
    if (!m_paused)
        return;
    m_startMs += nowMs - m_pausedAt;   // the frozen time does not count
    m_paused = false;
}

void TheatreCueEngine::setManualLevel(int level, qint64 nowMs)
{
    if (!m_manual)
        return;   // no transition waiting for the fader
    m_manualLevel = qBound(0, level, 100);
    if (m_manualLevel >= 100)
    {
        // completed: from now on the cue just sits there, so pulling the
        // fader back does not undo it. Follow timers start counting now
        m_last = m_to;
        m_manual = false;
        m_paused = false;
        m_startMs = nowMs - transitionLength();
    }
}

void TheatreCueEngine::startTransition(int target, qint64 nowMs, int inMs, int outMs, bool allowManual)
{
    m_paused = false;
    m_manual = allowManual && m_manualMode;
    m_manualLevel = 0;
    m_delayMs = (target >= 0 && target < m_cues.count()) ? qMax(0, m_cues[target].delayMs) : 0;
    m_from = m_last;
    m_to = trackedState(target);
    m_current = target;
    m_startMs = nowMs;
    m_inMs = m_quick ? 0 : qMax(0, inMs);
    m_outMs = m_quick ? 0 : qMax(0, outMs);
    if (m_quick)
        m_delayMs = 0;
    m_fxDelay = (!m_quick && target >= 0 && target < m_cues.count()) ? m_cues[target].fixtureDelayMs
                                                                    : QHash<quint32, int>();
    m_fxDelayMax = 0;
    for (int d : std::as_const(m_fxDelay))
        m_fxDelayMax = qMax(m_fxDelayMax, d);
}

int TheatreCueEngine::transitionLength() const
{
    return m_delayMs + m_fxDelayMax + qMax(m_inMs, m_outMs);
}

bool TheatreCueEngine::go(qint64 nowMs)
{
    int next = m_current + 1;
    if (next >= m_cues.count())
        return false;
    startTransition(next, nowMs, m_cues[next].fadeInMs, m_cues[next].fadeOutMs);
    return true;
}

bool TheatreCueEngine::back(qint64 nowMs, int backFadeMs)
{
    if (m_current <= 0)
        return false;
    startTransition(m_current - 1, nowMs, backFadeMs, backFadeMs);
    m_delayMs = 0;   // going back is never delayed
    m_fxDelay.clear();
    m_fxDelayMax = 0;
    return true;
}

bool TheatreCueEngine::gotoCue(int index, qint64 nowMs, int fadeMs)
{
    if (index < 0 || index >= m_cues.count())
        return false;
    startTransition(index, nowMs, fadeMs >= 0 ? fadeMs : m_cues[index].fadeInMs,
                    fadeMs >= 0 ? fadeMs : m_cues[index].fadeOutMs);
    if (fadeMs >= 0)
        m_delayMs = 0;
    return true;
}

void TheatreCueEngine::release()
{
    m_current = -1;
    m_paused = false;
    m_manual = false;
    m_from.clear();
    m_to.clear();
    m_last.clear();
}

int TheatreCueEngine::progress(qint64 nowMs) const
{
    if (m_current < 0)
        return 0;
    if (m_manual)
        return m_manualLevel;
    int length = transitionLength();
    if (length <= 0)
        return 100;
    return int(qBound(qint64(0), elapsedAt(nowMs) * 100 / length, qint64(100)));
}

TheatreCueEngine::Values TheatreCueEngine::tick(qint64 nowMs)
{
    if (m_current < 0)
        return Values();

    const qint64 cueElapsed = elapsedAt(nowMs);
    Values out;

    // every channel of the target state, plus channels that must fade out
    QList<Key> keys = m_to.keys();
    for (auto it = m_from.cbegin(); it != m_from.cend(); ++it)
        if (!m_to.contains(it.key()))
            keys.append(it.key());

    for (const Key &key : keys)
    {
        const int from = m_from.value(key, 0);
        const bool inTarget = m_to.contains(key);
        const int to = inTarget ? m_to.value(key) : 0;

        const int time = to >= from ? m_inMs : m_outMs;
        // the delay holds the previous look, then the fade runs; a cascade
        // adds a wait of its own to every light
        const qint64 elapsed = cueElapsed - m_fxDelay.value(key.first, 0);
        const qint64 fadeElapsed = qMax(qint64(0), elapsed - m_delayMs);
        int value = to;
        bool done;
        if (m_manual)
        {
            value = from + int((to - from) * double(m_manualLevel) / 100.0);
            done = m_manualLevel >= 100;
        }
        else
        {
            if (elapsed < m_delayMs)
                value = from;
            else if (time > 0 && fadeElapsed < time)
                value = from + int((to - from) * double(fadeElapsed) / double(time));
            done = elapsed >= m_delayMs + time;
        }

        // a channel that left the state is released once it reached 0
        if (!inTarget && value == 0 && done)
            continue;
        out[key] = uchar(qBound(0, value, 255));
    }
    m_last = out;

    // follow: fire the next cue by itself
    const Cue &cue = m_cues[m_current];
    if (cue.followMs >= 0 && m_current + 1 < m_cues.count() && !m_paused &&
        !m_manual && cueElapsed >= qint64(transitionLength()) + cue.followMs)
    {
        // follow cues always run on their own times, even in manual mode
        int next = m_current + 1;
        startTransition(next, nowMs, m_cues[next].fadeInMs, m_cues[next].fadeOutMs, false);
    }

    return out;
}

/*********************************************************************
 * Cue numbers
 *********************************************************************/

bool TheatreCueEngine::numberLess(const QString &a, const QString &b)
{
    bool okA = false, okB = false;
    double da = a.toDouble(&okA), db = b.toDouble(&okB);
    if (okA && okB)
        return da < db;
    if (okA != okB)
        return okA;   // numbers before text
    return QString::localeAwareCompare(a, b) < 0;
}

int TheatreCueEngine::insertIndex(const QString &number) const
{
    int i = 0;
    while (i < m_cues.count() && !numberLess(number, m_cues[i].number))
        i++;
    return i;
}

int TheatreCueEngine::indexOf(const QString &number) const
{
    for (int i = 0; i < m_cues.count(); i++)
        if (m_cues[i].number == number)
            return i;
    return -1;
}

QString TheatreCueEngine::packNote(const Cue &cue)
{
    auto clean = [](QString s) { return s.replace('\t', ' ').replace('|', '/'); };
    QString note = clean(cue.number) + '|' + clean(cue.label) + '|' + clean(cue.notes);
    if (cue.delayMs > 0)
        note += QString("|delay=%1").arg(cue.delayMs);
    if (!cue.fixtureDelayMs.isEmpty())
    {
        QList<quint32> ids = cue.fixtureDelayMs.keys();
        std::sort(ids.begin(), ids.end());
        QStringList parts;
        for (quint32 id : ids)
            parts << QString("%1:%2").arg(id).arg(cue.fixtureDelayMs.value(id));
        note += "|cascade=" + parts.join(',');
    }
    return note;
}

void TheatreCueEngine::unpackNote(const QString &note, int index, Cue &cue)
{
    QStringList parts = note.split('|');
    if (parts.count() >= 3)
    {
        cue.number = parts.at(0).trimmed();
        cue.label = parts.at(1);
        // optional "key=value" fields after the notes
        while (parts.count() > 3 && (parts.last().startsWith("delay=") || parts.last().startsWith("cascade=")))
        {
            const QString field = parts.takeLast();
            if (field.startsWith("delay="))
                cue.delayMs = qMax(0, field.mid(6).toInt());
            else
                for (const QString &p : field.mid(8).split(',', Qt::SkipEmptyParts))
                    if (p.contains(':'))
                        cue.fixtureDelayMs.insert(p.section(':', 0, 0).toUInt(), qMax(0, p.section(':', 1).toInt()));
        }
        cue.notes = parts.mid(2).join('/');
    }
    else
    {
        // a normal chaser step: number by position, its note as label
        cue.number = QString::number(index + 1);
        cue.label = note;
    }
    if (cue.number.isEmpty())
        cue.number = QString::number(index + 1);
}
