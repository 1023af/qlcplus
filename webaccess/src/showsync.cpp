/*
  Q Light Controller Plus
  showsync.cpp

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

#include "showsync.h"
#include "showfunction.h"
#include "function.h"
#include "track.h"
#include "show.h"
#include "doc.h"

ShowSync::ShowSync(Doc *doc)
    : m_doc(doc)
    , m_showId(Function::invalidId())
{
}

ShowSync::~ShowSync()
{
}

bool ShowSync::needsSeek(qint64 refPos, qint64 elapsedMs, qint64 reportedMs)
{
    return qAbs(reportedMs - (refPos + elapsedMs)) > kMaxDriftMs;
}

QString ShowSync::showsMessage() const
{
    QStringList parts;
    parts << "LIVE" << "syncshows";
    for (Function *f : m_doc->functions())
    {
        Show *show = qobject_cast<Show *>(f);
        if (show == nullptr)
            continue;
        // the name of its music, to pick the same file on the sound PC
        QString audio;
        for (Track *t : show->tracks())
            for (ShowFunction *sf : t->showFunctions())
            {
                Function *af = m_doc->function(sf->functionID());
                if (af != nullptr && af->type() == Function::AudioType && audio.isEmpty())
                    audio = af->name();
            }
        QString name = show->name();
        name.replace('|', '/');
        audio.replace('|', '/');
        parts << QString::number(show->id()) << name << QString::number(show->totalDuration()) << audio;
    }
    return parts.join('|');
}

QString ShowSync::stateMessage(const QString &state, qint64 timeMs) const
{
    return QString("LIVE|syncstate|%1|%2|%3|%4")
        .arg(m_showId == Function::invalidId() ? QString("-") : QString::number(m_showId))
        .arg(state).arg(timeMs).arg(m_corrections);
}

void ShowSync::startAt(Show *show, quint32 timeMs)
{
    if (m_playing || m_paused)
    {
        show->stop(FunctionParent::master());
        show->stopAndWait();
    }
    show->start(m_doc->masterTimer(), FunctionParent::master(), timeMs);
    m_playing = true;
    m_paused = false;
    m_refPos = timeMs;
    m_clock.restart();
}

void ShowSync::stopShow()
{
    Show *show = qobject_cast<Show *>(m_doc->function(m_showId));
    if (show != nullptr && (m_playing || m_paused))
    {
        show->stop(FunctionParent::master());
        show->stopAndWait();
    }
    m_playing = false;
    m_paused = false;
}

void ShowSync::release()
{
    stopShow();
    // the audio tracks of the Show get their sound back
    Show *show = qobject_cast<Show *>(m_doc->function(m_showId));
    if (show != nullptr)
        for (quint32 id : std::as_const(m_mutedTracks))
            if (Track *t = show->track(id))
                t->setMute(false);
    m_mutedTracks.clear();
    m_showId = Function::invalidId();
    m_corrections = 0;
}

QString ShowSync::handle(const QStringList &args)
{
    // args: sync, showId, state, timeMs
    bool ok = false;
    const quint32 id = args.value(1).toUInt(&ok);
    const QString state = args.value(2);
    const qint64 time = qMax(qint64(0), args.value(3).toLongLong());
    Show *show = ok ? qobject_cast<Show *>(m_doc->function(id)) : nullptr;
    if (show == nullptr)
        return "LIVE|syncerror|" + QObject::tr("Esse Show não existe no projeto das luzes");

    // only "play" takes a Show over: a late pause or stop of a Show this PC
    // is not following changes nothing
    if (id != m_showId && state != "play")
        return stateMessage(state == "pause" ? "pause" : "stop", time);

    // another Show: let go of the previous one
    if (id != m_showId)
    {
        release();
        m_showId = id;
        // this PC plays only the lights: mute the audio of the Show
        for (Track *t : show->tracks())
        {
            bool hasAudio = false;
            for (ShowFunction *sf : t->showFunctions())
            {
                Function *f = m_doc->function(sf->functionID());
                if (f != nullptr && f->type() == Function::AudioType)
                    hasAudio = true;
            }
            if (hasAudio && !t->isMute())
            {
                t->setMute(true);
                m_mutedTracks << t->id();
            }
        }
    }

    if (state == "play")
    {
        if (!m_playing)
        {
            if (m_paused && qAbs(time - m_refPos) <= kMaxDriftMs)
            {
                // resume where it paused
                show->setPause(false);
                m_playing = true;
                m_paused = false;
                m_refPos = time;
                m_clock.restart();
            }
            else
                startAt(show, quint32(time));
        }
        else if (needsSeek(m_refPos, m_clock.elapsed(), time))
        {
            // a jump in the music, or the clocks went apart
            m_corrections++;
            startAt(show, quint32(time));
        }
        return stateMessage("play", time);
    }
    if (state == "pause")
    {
        if (m_playing)
        {
            show->setPause(true);
            m_playing = false;
            m_paused = true;
            m_refPos = time;
        }
        return stateMessage("pause", time);
    }
    if (state == "stop")
    {
        release();
        return stateMessage("stop", 0);
    }
    return QString();
}
