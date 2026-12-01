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

void TheatreCueEngine::startTransition(int target, qint64 nowMs, int inMs, int outMs)
{
    m_from = m_last;
    m_to = trackedState(target);
    m_current = target;
    m_startMs = nowMs;
    m_inMs = qMax(0, inMs);
    m_outMs = qMax(0, outMs);
}

int TheatreCueEngine::transitionLength() const
{
    return qMax(m_inMs, m_outMs);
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
    return true;
}

bool TheatreCueEngine::gotoCue(int index, qint64 nowMs)
{
    if (index < 0 || index >= m_cues.count())
        return false;
    startTransition(index, nowMs, m_cues[index].fadeInMs, m_cues[index].fadeOutMs);
    return true;
}

void TheatreCueEngine::release()
{
    m_current = -1;
    m_from.clear();
    m_to.clear();
    m_last.clear();
}

int TheatreCueEngine::progress(qint64 nowMs) const
{
    if (m_current < 0)
        return 0;
    int length = transitionLength();
    if (length <= 0)
        return 100;
    return int(qBound(qint64(0), (nowMs - m_startMs) * 100 / length, qint64(100)));
}

TheatreCueEngine::Values TheatreCueEngine::tick(qint64 nowMs)
{
    if (m_current < 0)
        return Values();

    const qint64 elapsed = nowMs - m_startMs;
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
        int value = to;
        if (time > 0 && elapsed < time)
            value = from + int((to - from) * double(qMax<qint64>(0, elapsed)) / double(time));

        // a channel that left the state is released once it reached 0
        if (!inTarget && value == 0 && elapsed >= time)
            continue;
        out[key] = uchar(qBound(0, value, 255));
    }
    m_last = out;

    // follow: fire the next cue by itself
    const Cue &cue = m_cues[m_current];
    if (cue.followMs >= 0 && m_current + 1 < m_cues.count() &&
        elapsed >= qint64(transitionLength()) + cue.followMs)
    {
        go(nowMs);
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
    return clean(cue.number) + '|' + clean(cue.label) + '|' + clean(cue.notes);
}

void TheatreCueEngine::unpackNote(const QString &note, int index, Cue &cue)
{
    QStringList parts = note.split('|');
    if (parts.count() >= 3)
    {
        cue.number = parts.at(0).trimmed();
        cue.label = parts.at(1);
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
