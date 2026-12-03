/*
  Q Light Controller Plus
  showmanager.cpp

  Copyright (c) Massimo Callegari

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

#include <QQmlContext>
#include <QtMath>
#include <QVector>
#include <algorithm>

#include <QThread>
#include <memory>

#include "waveformimageprovider.h"
#include "musicanalysis.h"
#include "audioplugincache.h"
#include "audio.h"
#include "webaccesslive.h"
#include "showmanager.h"
#include "sequence.h"
#include "tardis.h"
#include "chaser.h"
#include "scene.h"
#include "track.h"
#include "show.h"
#include "doc.h"
#include "app.h"

ShowManager::ShowManager(QQuickView *view, Doc *doc, QObject *parent)
    : PreviewContext(view, doc, "SHOWMGR", parent)
    , m_cursorMovedDuringPause(false)
    , m_isPlaying(false)
    , m_isPaused(false)
    , m_currentShow(nullptr)
    , m_stretchFunctions(false)
    , m_gridEnabled(true)
    , m_snapGuideX(-1.0)
    , m_timeScale(5.0)
    , m_currentTime(0)
    , m_selectedTrackId(-1)
    , m_itemsColor(Qt::gray)
    , m_multipleSelection(false)
{
    view->rootContext()->setContextProperty("showManager", this);
    qmlRegisterUncreatableType<Show>("org.qlcplus.classes", 1, 0, "Show", "Can't create a Show");
    qmlRegisterType<Track>("org.qlcplus.classes", 1, 0, "Track");
    qmlRegisterUncreatableType<ShowFunction>("org.qlcplus.classes", 1, 0, "ShowFunction", "Can't create a ShowFunction");

    /* Create and register a Waveform image provider */
    m_waveformProvider = new WaveformImageProvider(doc);
    view->engine()->addImageProvider(QLatin1String("waveform"), m_waveformProvider);
    view->rootContext()->setContextProperty("waveformProvider", m_waveformProvider);

    /* Relay Function changes to the UI, so Show Items can update
       their preview lines when the referenced Function is edited */
    connect(m_doc, SIGNAL(functionChanged(quint32)),
            this, SIGNAL(functionChanged(quint32)));

    setContextResource("qrc:/ShowManager.qml");
    setContextTitle(tr("Show Manager"));
}

void ShowManager::initialize()
{
    App *app = qobject_cast<App *>(m_view);
    m_tickSize = app->pixelDensity() * 18;

    if (m_waveformProvider)
        m_waveformProvider->setPixelDensity(app->pixelDensity());

    siComponent = new QQmlComponent(m_view->engine(), QUrl("qrc:/ShowItem.qml"));
    if (siComponent->isError())
        qDebug() << siComponent->errors();
}

int ShowManager::currentShowID() const
{
    if (m_currentShow == nullptr)
        return Function::invalidId();

    return m_currentShow->id();
}

Show *ShowManager::currentShow() const
{
    return m_currentShow;
}

bool ShowManager::isEditing() const
{
    return m_currentShow == nullptr ? false : true;
}

void ShowManager::setCurrentShowID(int currentShowID)
{
    if (m_currentShow != nullptr)
    {
        if (m_currentShow->id() == (quint32)currentShowID)
            return;
        setRecording(false);
        disconnect(m_currentShow, SIGNAL(timeChanged(quint32)), this, SLOT(slotTimeChanged(quint32)));
        disconnect(m_currentShow, SIGNAL(showFinished()), this, SLOT(slotShowFinished()));
        disconnect(m_currentShow, SIGNAL(stopped(quint32)), this, SLOT(slotShowStopped()));
    }

    m_currentShow = qobject_cast<Show*>(m_doc->function(currentShowID));
    m_cursorMovedDuringPause = false;
    emit currentShowIDChanged(currentShowID);
    emit isEditingChanged();

    if (m_currentShow != nullptr)
    {
        connect(m_currentShow, SIGNAL(timeChanged(quint32)), this, SLOT(slotTimeChanged(quint32)));
        connect(m_currentShow, SIGNAL(showFinished()), this, SLOT(slotShowFinished()));
        connect(m_currentShow, SIGNAL(stopped(quint32)), this, SLOT(slotShowStopped()));
        emit showDurationChanged(m_currentShow->totalDuration());
        emit showNameChanged(m_currentShow->name());
    }
    else
    {
        emit showDurationChanged(0);
        emit showNameChanged("");
    }

    /* Emit time/beat change in case the new Show differs */
    emit timeDivisionChanged(timeDivision());
    emit beatsDivisionChanged(beatsDivision());
    m_timeScale = 0.0; // force setTimeScale() to recompute and notify
    setTimeScale(timeDivision() == Show::Time ? 5.0 : 1.0);

    emit tracksChanged();
    m_loopEnabled = false;
    emit loopChanged();
    emit beatGridChanged();
    emit markersChanged();
    m_analysisStatus.clear();
    emit analysisChanged();
    setPlaybackState(m_currentShow != nullptr ? m_currentShow->isRunning() : false,
                     m_currentShow != nullptr ? m_currentShow->isPaused() : false);
}

QString ShowManager::showName() const
{
    if (m_currentShow == nullptr)
        return QString();

    return m_currentShow->name();
}

void ShowManager::setShowName(QString showName)
{
    if (m_currentShow == nullptr || m_currentShow->name() == showName)
        return;

    Tardis::instance()->enqueueAction(Tardis::FunctionSetName, m_currentShow->id(), m_currentShow->name(), showName);

    m_currentShow->setName(showName);
    emit showNameChanged(showName);
}

bool ShowManager::stretchFunctions() const
{
    return m_stretchFunctions;
}

void ShowManager::setStretchFunctions(bool stretchFunctions)
{
    if (m_stretchFunctions == stretchFunctions)
        return;

    m_stretchFunctions = stretchFunctions;
    emit stretchFunctionsChanged(stretchFunctions);
}

bool ShowManager::gridEnabled() const
{
    return m_gridEnabled;
}

void ShowManager::setGridEnabled(bool gridEnabled)
{
    if (m_gridEnabled == gridEnabled)
        return;

    m_gridEnabled = gridEnabled;
    emit gridEnabledChanged(m_gridEnabled);
}

double ShowManager::snapGuideX() const
{
    return m_snapGuideX;
}

void ShowManager::setSnapGuideX(double snapGuideX)
{
    if (qFuzzyCompare(m_snapGuideX, snapGuideX))
        return;

    m_snapGuideX = snapGuideX;
    emit snapGuideXChanged();
}

QVariantList ShowManager::getSnapEdges(quint32 excludeFuncId,
                                       double viewportLeft, double viewportRight) const
{
    QVariantList edges;

    if (m_currentShow == nullptr)
        return edges;

    int beatsDivision = m_currentShow->beatsDivision();

    for (Track *track : m_currentShow->tracks())
    {
        for (ShowFunction *sf : track->showFunctions())
        {
            if (sf->functionID() == excludeFuncId)
                continue;

            double startX, endX;
            quint32 endTime = sf->startTime() + sf->duration();

            if (timeDivision() == Show::Time)
            {
                startX = ((double)sf->startTime() * m_tickSize) / (m_timeScale * 1000.0);
                endX = ((double)endTime * m_tickSize) / (m_timeScale * 1000.0);
            }
            else
            {
                startX = (m_tickSize / beatsDivision) * ((double)sf->startTime() / 1000.0);
                endX = (m_tickSize / beatsDivision) * ((double)endTime / 1000.0);
            }

            // filter: skip items entirely outside the visible viewport
            if (viewportLeft >= 0 && viewportRight >= 0)
            {
                if (endX < viewportLeft || startX > viewportRight)
                    continue;
            }

            edges.append(startX);
            edges.append(endX);
        }
    }

    // the beats of the music (QLC+ Ultimate)
    if (m_beatSnap && hasBeatGrid() && timeDivision() == Show::Time && viewportLeft >= 0 && viewportRight > viewportLeft)
    {
        for (const QVariant &v : gridLines(viewportLeft, viewportRight))
            edges.append(v.toMap().value("x"));
    }

    return edges;
}

/*********************************************************************
 * Time
 ********************************************************************/

Show::TimeDivision ShowManager::timeDivision() const
{
    if (m_currentShow == nullptr)
        return Show::Time;

    return m_currentShow->timeDivisionType();
}

bool ShowManager::hasBeatBasedItems() const
{
    if (m_currentShow == nullptr)
        return false;

    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            Function *func = m_doc->function(sf->functionID());
            if (func != nullptr && func->tempoType() == Function::Beats)
                return true;
        }
    }

    return false;
}

void ShowManager::setTimeDivision(Show::TimeDivision division)
{
    if (m_currentShow == nullptr)
        return;

    if (division == m_currentShow->timeDivisionType())
        return;

    Tardis::instance()->enqueueAction(Tardis::ShowManagerSetTimeDivision, m_currentShow->id(),
                                      int(m_currentShow->timeDivisionType()), int(division));

    /* A beat tempo Function's items are always positioned in "beats as ms"
       (1000 units per beat) regardless of the Show's own timeline
       division, and are not affected by this switch. However, since they
       can be freely dragged/resized in pixels while the Show is showing a
       Time-based ruler, they may end up sitting at an arbitrary fractional
       beat position instead of on a beat. When the user switches to a BPM
       ruler, tidy those up by snapping them to the nearest whole beat (the
       user is warned about this beforehand, see hasBeatBasedItems()) */
    if (division != Show::Time && m_currentShow->timeDivisionType() == Show::Time)
    {
        foreach (Track *track, m_currentShow->tracks())
        {
            foreach (ShowFunction *sf, track->showFunctions())
            {
                Function *func = m_doc->function(sf->functionID());
                if (func == nullptr || func->tempoType() != Function::Beats)
                    continue;

                quint32 startBeats = qRound((double)sf->startTime() / 1000.0);
                quint32 durationBeats = qRound((double)sf->duration() / 1000.0);
                if (durationBeats == 0)
                    durationBeats = 1;

                sf->setStartTime(startBeats * 1000);
                sf->setDuration(durationBeats * 1000);
            }
        }
    }

    /* Set the division type first: setTimeScale needs it to
       calculate the tick size against the new time division */
    m_currentShow->setTimeDivisionType(division);

    /* Notify the new beats division before any geometry-related signal.
       setTimeScale emits tickSizeChanged/timeScaleChanged, which make the
       UI recalculate the items geometry right away. If the beats division
       is still the previous one, beat sizes are computed with a stale
       (possibly zero) divider, messing up the whole timeline preview */
    if (division != Show::Time)
        emit beatsDivisionChanged(m_currentShow->beatsDivision());

    if (division == Show::Time)
    {
        m_currentShow->setTempoType(Function::Time);
        setTimeScale(5.0);
    }
    else
    {
        m_currentShow->setTempoType(Function::Beats);
        setTimeScale(1.0);
    }
    emit timeDivisionChanged(division);
}

int ShowManager::beatsDivision() const
{
    if (m_currentShow == nullptr)
        return 0;

    return m_currentShow->beatsDivision();
}

float ShowManager::timeScale() const
{
    return m_timeScale;
}

void ShowManager::setTimeScale(float timeScale)
{
    if (m_timeScale == timeScale)
        return;

    m_timeScale = timeScale;
    float tickScale = timeDivision() == Show::Time ? 1.0 : timeScale;

    if (m_detached)
    {
        m_tickSize = pixelDensity() * (18 * tickScale);
    }
    else
    {
        App *app = qobject_cast<App *>(m_view);
        m_tickSize = app->pixelDensity() * (18 * tickScale);
    }

    emit tickSizeChanged(m_tickSize);
    emit timeScaleChanged(timeScale);
}

float ShowManager::tickSize() const
{
    return m_tickSize;
}

int ShowManager::currentTime() const
{
    return m_currentTime;
}

void ShowManager::setCurrentTime(int currentTime)
{
    if (m_currentTime == currentTime)
        return;

    if (m_currentShow != nullptr && m_currentShow->isPaused())
        m_cursorMovedDuringPause = true;

    m_currentTime = currentTime;
    emit currentTimeChanged(currentTime);
}

/*********************************************************************
 * Tracks
 ********************************************************************/

QVariant ShowManager::tracks() const
{
    if (m_currentShow)
        return QVariant::fromValue(m_currentShow->tracks());

    return QVariant();
}

int ShowManager::selectedTrackId() const
{
    return m_selectedTrackId;
}

void ShowManager::setSelectedTrackId(int id)
{
    if (m_selectedTrackId == id)
        return;

    m_selectedTrackId = id;
    emit selectedTrackIdChanged(id);
    emit itemClicked(App::TrackDragItem);
}

void ShowManager::setTrackSolo(int trackId, bool solo)
{
    if (m_currentShow == nullptr || m_currentShow->track(trackId) == nullptr)
        return;

    for (Track *track : m_currentShow->tracks())
        setTrackMute(track->id(), int(track->id()) == trackId ? false : solo);
}

void ShowManager::setTrackMute(int trackId, bool mute)
{
    Track *track = m_currentShow ? m_currentShow->track(trackId) : nullptr;

    if (track == nullptr || track->isMute() == mute)
        return;

    Tardis::instance()->enqueueAction(Tardis::ShowManagerTrackSetMute, m_currentShow->id(),
                                      QVariant::fromValue(UIntPair(trackId, track->isMute())),
                                      QVariant::fromValue(UIntPair(trackId, mute)));
    track->setMute(mute);
}

void ShowManager::moveTrack(int index, int direction)
{
    QList<Track*> tracks = m_currentShow->tracks();

    if (index < 0 || index >= tracks.count())
        return;

    // moving a Track swaps its ID with the neighbour one
    Track *track = tracks.at(index);
    quint32 trackId = track->id();

    m_currentShow->moveTrack(track, direction);

    if (track->id() != trackId)
        Tardis::instance()->enqueueAction(Tardis::ShowManagerMoveTrack, m_currentShow->id(),
                                          QVariant::fromValue(UIntPair(track->id(), uint(-direction))),
                                          QVariant::fromValue(UIntPair(trackId, uint(direction))));
    m_doc->setModified();

    emit tracksChanged();
}

void ShowManager::deleteSelectedTrack()
{
    if (m_currentShow == nullptr)
        return;

    Track *track = m_currentShow->track(selectedTrackId());
    if (track == nullptr)
        return;

    qDebug() << "Deleting track" << track->id();

    // serialize the track (and its Functions) before removing it, as
    // the undo action needs to restore it from its XML representation
    Tardis::instance()->enqueueAction(
        Tardis::ShowManagerDeleteTrack, m_currentShow->id(),
        Tardis::instance()->actionToByteArray(Tardis::ShowManagerDeleteTrack, m_currentShow->id(), track->id()),
        QVariant());

    // removeTrack() destroys the track ShowFunctions too, so drop every
    // reference to them (items, selection, clipboard) beforehand
    QList <ShowFunction *> sfList = track->showFunctions();
    for (ShowFunction *sf : sfList)
        deleteShowItem(sf);

    m_currentShow->removeTrack(selectedTrackId());
    m_doc->setModified();

    QQuickItem *itemsArea = qobject_cast<QQuickItem*>(m_view->rootObject()->findChild<QObject *>("showItemsArea"));
    renderView(itemsArea);

    emit tracksChanged();
}

/*********************************************************************
  * Show Items
  ********************************************************************/

void ShowManager::addItems(QQuickItem *parent, int trackIdx, int startTime, QVariantList idsList,
                           ShowFunction *sourceFunc)
{
    if (idsList.count() == 0)
        return;

    // if no show is selected, then create a new one
    if (m_currentShow == nullptr)
    {
        QString defaultName = QString("%1 %2").arg(tr("New Show")).arg(m_doc->nextFunctionID());
        m_currentShow = new Show(m_doc);
        m_currentShow->setName(defaultName);
        Function *f = qobject_cast<Function*>(m_currentShow);
        if (m_doc->addFunction(f) == false)
        {
            qDebug() << "Error in creating a new Show!";
            m_currentShow = nullptr;
            return;
        }

        Tardis::instance()->enqueueAction(Tardis::FunctionCreate, m_currentShow->id(), QVariant(),
                                          Tardis::instance()->actionToByteArray(Tardis::FunctionCreate, m_currentShow->id()));

        connect(m_currentShow, SIGNAL(timeChanged(quint32)), this, SLOT(slotTimeChanged(quint32)));
        connect(m_currentShow, SIGNAL(showFinished()), this, SLOT(slotShowFinished()));
        connect(m_currentShow, SIGNAL(stopped(quint32)), this, SLOT(slotShowStopped()));
        emit currentShowIDChanged(m_currentShow->id());
        emit showNameChanged(m_currentShow->name());
        emit isEditingChanged();
        setPlaybackState(false, false);
    }

    Track *selectedTrack = nullptr;

    // if no Track index is provided, then add a new one
    if (trackIdx == -1)
    {
        selectedTrack = new Track(Function::invalidId(), m_currentShow);
        selectedTrack->setName(tr("Track %1").arg(m_currentShow->tracks().count() + 1));
        m_currentShow->addTrack(selectedTrack);

        Tardis::instance()->enqueueAction(
            Tardis::ShowManagerAddTrack, m_currentShow->id(), QVariant(),
            Tardis::instance()->actionToByteArray(Tardis::ShowManagerAddTrack, m_currentShow->id(), selectedTrack->id()));

        trackIdx = m_currentShow->tracks().count() - 1;
        emit tracksChanged();
    }
    else
    {
        if (trackIdx >= m_currentShow->tracks().count())
        {
            qDebug() << "Track index out of bounds!" << trackIdx;
            return;
        }
        selectedTrack = m_currentShow->tracks().at(trackIdx);
    }

    for (QVariant &vID : idsList) // C++11
    {
        quint32 functionID = vID.toUInt();

        // and now create the actual ShowFunction and the QML item.
        // Forbid self-containment, either direct or through other Functions
        Function *func = m_doc->function(functionID);
        if (func == nullptr || func->contains(m_currentShow->id()))
            continue;

        ShowFunction *showFunc = selectedTrack->createShowFunction(functionID);

        /* A Function keeps its own tempo type when dropped on a track: a
           Show can freely mix time-based and beat-based items regardless
           of its own timeline division, so dropping a Function here must
           not silently override a tempo type the user already chose for
           it in its own editor */
        if (func->tempoType() == Function::Time)
        {
            showFunc->setDuration(func->totalDuration() ? func->totalDuration() : 5000);
        }
        else
        {
            if (func->type() == Function::AudioType || func->type() == Function::VideoType)
                func->setTotalDuration(func->duration());
            showFunc->setDuration(func->totalDuration() ? func->totalDuration() : 4000);
        }

        /* startTime is the drop position translated by the caller using
           the Show's own ruler (Time or BPM), i.e. it is only guaranteed
           to be in the dropped Function's own unit when that Function's
           tempo type matches the Show's current division. Since a
           Function keeps its own tempo type regardless of the Show's
           division, convert it to that Function's unit when they differ,
           using the live BPM */
        quint32 itemStartTime = (quint32)startTime;
        bool showIsBeats = timeDivision() != Show::Time;
        bool funcIsBeats = func->tempoType() == Function::Beats;

        if (showIsBeats != funcIsBeats)
        {
            int bpm = m_doc->inputOutputMap()->bpmNumber();
            int beatDuration = bpm > 0 ? (60000 / bpm) : 500;

            itemStartTime = showIsBeats
                    ? Function::beatsToTime(itemStartTime, beatDuration)  // Show is BPM, Function is Time
                    : Function::timeToBeats(itemStartTime, beatDuration); // Show is Time, Function is Beats
        }

        showFunc->setStartTime(itemStartTime);
        // the colour of the light it makes (QLC+ Ultimate), else the default
        const QColor lightColor = functionColor(m_doc, func);
        showFunc->setColor(lightColor.isValid() ? lightColor : ShowFunction::defaultColor(func->type()));

        // when pasting, inherit the customized properties of the source item
        if (sourceFunc != nullptr)
        {
            /* sourceFunc->duration() is expressed in the unit of ITS OWN
               Function (which may not even be the same Function as the one
               being pasted here, in a mixed selection), so it needs the
               same unit conversion as startTime above, relative to the
               Function this ShowFunction actually wraps */
            quint32 pastedDuration = sourceFunc->duration();
            Function *sourceOwnerFunc = m_doc->function(sourceFunc->functionID());
            bool sourceIsBeats = (sourceOwnerFunc != nullptr) ?
                        (sourceOwnerFunc->tempoType() == Function::Beats) : funcIsBeats;

            if (sourceIsBeats != funcIsBeats)
            {
                int bpm = m_doc->inputOutputMap()->bpmNumber();
                int beatDuration = bpm > 0 ? (60000 / bpm) : 500;

                pastedDuration = funcIsBeats
                        ? Function::timeToBeats(pastedDuration, beatDuration)
                        : Function::beatsToTime(pastedDuration, beatDuration);
            }

            showFunc->setDuration(pastedDuration);
            showFunc->setColor(sourceFunc->color());
            showFunc->setLocked(sourceFunc->isLocked());
        }

        Tardis::instance()->enqueueAction(
            Tardis::ShowManagerAddFunction, m_currentShow->id(), QVariant(),
            Tardis::instance()->actionToByteArray(Tardis::ShowManagerAddFunction, m_currentShow->id(), showFunc->id()));

        QQuickItem *newItem = qobject_cast<QQuickItem*>(siComponent->create());

        newItem->setParentItem(parent);
        newItem->setProperty("trackIndex", trackIdx);
        newItem->setProperty("sfRef", QVariant::fromValue(showFunc));
        newItem->setProperty("funcRef", QVariant::fromValue(func));

        m_itemsMap[showFunc->id()] = newItem;
        startTime += showFunc->duration();
    }

    emit showDurationChanged(m_currentShow->totalDuration());
}

void ShowManager::addShowItem(ShowFunction *sf, quint32 trackId)
{
    if (m_currentShow == nullptr || sf == nullptr)
        return;

    // items are parented to the same item used by renderView()
    QQuickItem *parent = contextItem();
    if (parent == nullptr)
        return;

    Function *func = m_doc->function(sf->functionID());
    if (func == nullptr)
        return;

    // ShowItem places itself vertically by track *index*, not by track ID
    int trackIndex = m_currentShow->tracks().indexOf(m_currentShow->track(trackId));
    if (trackIndex < 0)
        return;

    QQuickItem *newItem = qobject_cast<QQuickItem*>(siComponent->create());

    newItem->setParentItem(parent);
    newItem->setProperty("trackIndex", trackIndex);
    newItem->setProperty("sfRef", QVariant::fromValue(sf));
    newItem->setProperty("funcRef", QVariant::fromValue(func));
    m_itemsMap[sf->id()] = newItem;
}

void ShowManager::deleteShowItems(QVariantList data)
{
    Q_UNUSED(data);

    if (m_currentShow == nullptr)
        return;

    int clipboardCount = m_clipboard.count();

    foreach (SelectedShowItem ssi, m_selectedItems)
    {
        quint32 trackIndex = ssi.m_trackIndex;
        qDebug() << "Selected item has track index:" << trackIndex;

        ShowFunction *showFunc = ssi.m_showFunc.data();
        if (showFunc == nullptr)
            continue;

        // drop any clipboard reference to the item being deleted to
        // avoid dangling pointers when pasting later
        for (int i = m_clipboard.count() - 1; i >= 0; i--)
        {
            if (m_clipboard.at(i).m_showFunc == showFunc)
                m_clipboard.removeAt(i);
        }

        if (trackIndex >= quint32(m_currentShow->tracks().count()))
            continue;

        Track *track = m_currentShow->tracks().at(trackIndex);
        quint32 sfId = showFunc->id();

        // serialize the item before removing it, as the undo action
        // needs to restore it from its XML representation
        Tardis::instance()->enqueueAction(
            Tardis::ShowManagerDeleteFunction, m_currentShow->id(),
            Tardis::instance()->actionToByteArray(Tardis::ShowManagerDeleteFunction, m_currentShow->id(), sfId),
            QVariant());

        track->removeShowFunction(showFunc, true);
        m_itemsMap.remove(sfId);
        if (ssi.m_item != nullptr)
            delete ssi.m_item.data();
    }

    m_selectedItems.clear();
    emit selectedItemsCountChanged(0);

    if (m_clipboard.count() != clipboardCount)
        emit clipboardItemsCountChanged(m_clipboard.count());
}

void ShowManager::refreshView()
{
    if (contextItem() != nullptr)
        renderView(contextItem());

    emit tracksChanged();
    if (m_currentShow != nullptr)
        emit showDurationChanged(m_currentShow->totalDuration());
}

void ShowManager::deleteShowItem(ShowFunction *sf)
{
    if (sf == nullptr)
        return;

    // the caller deletes the ShowFunction right after this, so drop
    // every reference to it before it becomes dangling
    int selectedCount = m_selectedItems.count();
    for (int i = m_selectedItems.count() - 1; i >= 0; i--)
    {
        if (m_selectedItems.at(i).m_showFunc == sf)
            m_selectedItems.removeAt(i);
    }
    if (m_selectedItems.count() != selectedCount)
        emit selectedItemsCountChanged(m_selectedItems.count());

    int clipboardCount = m_clipboard.count();
    for (int i = m_clipboard.count() - 1; i >= 0; i--)
    {
        if (m_clipboard.at(i).m_showFunc == sf)
            m_clipboard.removeAt(i);
    }
    if (m_clipboard.count() != clipboardCount)
        emit clipboardItemsCountChanged(m_clipboard.count());

    quint32 sfId = sf->id();
    delete m_itemsMap.take(sfId).data();
}

bool ShowManager::checkAndMoveItem(ShowFunction *sf, int originalTrackIdx, int newTrackIdx, int newStartTime)
{
    if (m_currentShow == nullptr || sf == nullptr)
        return false;

    //qDebug() << Q_FUNC_INFO << "origIdx:" << originalTrackIdx << "newIdx:" << newTrackIdx << "time:" << newStartTime;

    Track *dstTrack = nullptr;

    // check if it's moving on a new track or an existing one
    if (newTrackIdx >= m_currentShow->tracks().count())
    {
        // create a new track here
        dstTrack = new Track(Function::invalidId(), m_currentShow);
        dstTrack->setName(tr("Track %1").arg(m_currentShow->tracks().count() + 1));
        m_currentShow->addTrack(dstTrack);

        Tardis::instance()->enqueueAction(
            Tardis::ShowManagerAddTrack, m_currentShow->id(), QVariant(),
            Tardis::instance()->actionToByteArray(Tardis::ShowManagerAddTrack, m_currentShow->id(), dstTrack->id()));

        // the item is going to be moved on the newly created Track
        newTrackIdx = m_currentShow->tracks().count() - 1;
        emit tracksChanged();
    }
    else
    {
        dstTrack = m_currentShow->tracks().at(newTrackIdx);

        bool overlapping = checkOverlapping(dstTrack, sf, newStartTime, sf->duration());
        if (overlapping == true)
            return false;
    }

    Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetStartTime, sf->id(), sf->startTime(), newStartTime);
    sf->setStartTime(newStartTime);

    // check if we need to move the ShowFunction to a different Track
    if (newTrackIdx != originalTrackIdx)
    {
        Track *srcTrack = m_currentShow->tracks().at(originalTrackIdx);
        srcTrack->removeShowFunction(sf, false);
        dstTrack->addShowFunction(sf);

        Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetTrack, sf->id(),
                                          originalTrackIdx, newTrackIdx);
    }

    m_doc->setModified();

    return true;
}

bool ShowManager::moveShowItemToTrack(ShowFunction *sf, int trackIdx)
{
    if (m_currentShow == nullptr || sf == nullptr)
        return false;

    if (trackIdx < 0 || trackIdx >= m_currentShow->tracks().count())
        return false;

    Track *dstTrack = m_currentShow->tracks().at(trackIdx);
    Track *srcTrack = m_currentShow->getTrackFromShowFunctionID(sf->id());

    if (dstTrack == nullptr || srcTrack == dstTrack)
        return false;

    if (srcTrack != nullptr)
        srcTrack->removeShowFunction(sf, false);

    dstTrack->addShowFunction(sf);

    m_doc->setModified();

    // the item didn't move through the UI, so the view has to be rebuilt
    refreshView();

    return true;
}

bool ShowManager::setShowItemStartTime(ShowFunction *sf, int startTime)
{
    if (sf == nullptr)
        return false;

    Track *track = m_currentShow->getTrackFromShowFunctionID(sf->id());
    if (track == nullptr)
        return false;

    bool overlapping = checkOverlapping(track, sf, startTime, sf->duration());
    if (overlapping)
        return false;

    Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetStartTime, sf->id(), sf->startTime(), startTime);
    sf->setStartTime(startTime);

    return true;
}

bool ShowManager::setShowItemDuration(ShowFunction *sf, int duration)
{
    if (sf == nullptr)
        return false;

    Track *track = m_currentShow->getTrackFromShowFunctionID(sf->id());
    if (track == nullptr)
        return false;

    bool overlapping = checkOverlapping(track, sf, sf->startTime(), duration);
    if (overlapping)
        return false;

    Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetDuration, sf->id(), sf->duration(), duration);
    sf->setDuration(duration);

    return true;
}

int ShowManager::minimumTimelineDuration(Show::TimeDivision division) const
{
    return division == Show::Time ? 1 : 125;
}

quint32 ShowManager::itemRelativeTimeFromCursor(const ShowFunction *sf, int cursorTime) const
{
    if (sf == nullptr)
        return 0;

    const quint32 currentTimeValue = quint32(qMax(0, cursorTime));
    if (currentTimeValue <= sf->startTime())
        return 0;

    return qMin(sf->duration(), currentTimeValue - sf->startTime());
}

quint32 ShowManager::mapCursorToChaserTime(const ShowFunction *sf, Chaser *chaser, int cursorTime) const
{
    if (sf == nullptr || chaser == nullptr)
        return 0;

    quint32 itemRelativeTime = itemRelativeTimeFromCursor(sf, cursorTime);
    quint32 chaserRelativeTime = itemRelativeTime;
    quint32 chaserTotal = chaser->totalDuration();
    if (sf->duration() > 0 && chaserTotal > 0)
    {
        chaserRelativeTime = quint32(qRound((double(itemRelativeTime) * double(chaserTotal))
                                            / double(sf->duration())));
    }

    return chaserRelativeTime;
}

quint32 ShowManager::chaserStepDuration(Chaser *chaser, int index) const
{
    if (chaser == nullptr || index < 0 || index >= chaser->stepsCount())
        return 0;

    if (chaser->durationMode() == Chaser::Common)
        return chaser->duration();

    ChaserStep *step = chaser->stepAt(index);
    return step ? step->duration : 0;
}

int ShowManager::chaserStepIndexFromTime(Chaser *chaser, quint32 timeValue) const
{
    if (chaser == nullptr || chaser->stepsCount() == 0)
        return -1;

    quint32 elapsed = 0;
    for (int i = 0; i < chaser->stepsCount(); ++i)
    {
        quint32 stepDuration = chaserStepDuration(chaser, i);
        if (stepDuration == 0)
            stepDuration = 1;

        if (timeValue < elapsed + stepDuration)
            return i;

        elapsed += stepDuration;
    }

    return chaser->stepsCount() - 1;
}

bool ShowManager::setChaserStepDurationWithUndo(Chaser *chaser, int stepIndex, quint32 newDuration)
{
    if (chaser == nullptr || stepIndex < 0 || stepIndex >= chaser->stepsCount())
        return false;

    ChaserStep *stepRef = chaser->stepAt(stepIndex);
    if (stepRef == nullptr)
        return false;

    ChaserStep step = *stepRef;
    newDuration = qMax(quint32(1), newDuration);
    if (step.duration == newDuration)
        return true;

    UIntPair oldDuration(stepIndex, step.duration);
    UIntPair oldHold(stepIndex, step.hold);

    step.duration = newDuration;
    step.hold = Function::speedSubtract(step.duration, step.fadeIn);

    Tardis::instance()->enqueueAction(Tardis::ChaserSetStepDuration, chaser->id(),
                                      QVariant::fromValue(oldDuration),
                                      QVariant::fromValue(UIntPair(stepIndex, step.duration)));
    Tardis::instance()->enqueueAction(Tardis::ChaserSetStepHold, chaser->id(),
                                      QVariant::fromValue(oldHold),
                                      QVariant::fromValue(UIntPair(stepIndex, step.hold)));
    chaser->replaceStep(step, stepIndex);
    return true;
}

void ShowManager::convertChaserCommonToPerStep(Chaser *chaser)
{
    if (chaser == nullptr || chaser->durationMode() != Chaser::Common)
        return;

    quint32 commonDuration = qMax(quint32(1), chaser->duration());
    chaser->setDurationMode(Chaser::PerStep);
    for (int i = 0; i < chaser->stepsCount(); ++i)
    {
        ChaserStep *stepRef = chaser->stepAt(i);
        if (stepRef == nullptr)
            continue;

        setChaserStepDurationWithUndo(chaser, i, commonDuration);
    }
}

void ShowManager::setShowItemDurationWithUndo(ShowFunction *sf, int newDuration)
{
    if (sf == nullptr)
        return;

    Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetDuration, sf->id(), sf->duration(), newDuration);
    sf->setDuration(newDuration);
}

bool ShowManager::moveAllItemsAfterCursor(int cursorTime, int delta)
{
    if (m_currentShow == nullptr || delta == 0)
        return true;

    QList<ShowFunction *> itemsToMove;
    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            if (sf == nullptr)
                continue;

            if (int(sf->startTime()) <= cursorTime)
                continue;

            itemsToMove.append(sf);
        }
    }

    std::sort(itemsToMove.begin(), itemsToMove.end(),
              [delta](ShowFunction *a, ShowFunction *b)
              {
                  if (delta > 0)
                      return a->startTime() > b->startTime();
                  return a->startTime() < b->startTime();
              });

    for (ShowFunction *sf : itemsToMove)
    {
        int newStart = int(sf->startTime()) + delta;
        if (newStart < 0)
            newStart = 0;

        if (setShowItemStartTime(sf, newStart) == false)
            return false;
    }

    return true;
}

bool ShowManager::insertShowItemTime(ShowFunction *sf, int length)
{
    return insertShowItemTimeAt(sf, length, m_currentTime);
}

bool ShowManager::insertShowItemTimeAt(ShowFunction *sf, int length, int cursorTime)
{
    if (m_currentShow == nullptr || sf == nullptr || length <= 0)
        return false;

    Function *func = m_doc->function(sf->functionID());
    if (func == nullptr)
        return false;

    Track *track = m_currentShow->getTrackFromShowFunctionID(sf->id());
    if (track == nullptr)
        return false;

    int minDuration = minimumTimelineDuration(timeDivision());

    switch (func->type())
    {
        case Function::AudioType:
        case Function::VideoType:
        {
            if (func->runOrder() != Function::Loop)
                return false;
        }
        Q_FALLTHROUGH();
        case Function::SceneType:
        case Function::CollectionType:
        case Function::EFXType:
        case Function::RGBMatrixType:
        {
            int newDuration = sf->duration() + length;
            if (newDuration < minDuration)
                newDuration = minDuration;

            if (checkOverlapping(track, sf, sf->startTime(), newDuration))
                return false;

            setShowItemDurationWithUndo(sf, newDuration);
            m_doc->setModified();
            return true;
        }
        case Function::ChaserType:
        case Function::SequenceType:
        {
            Chaser *chaser = qobject_cast<Chaser *>(func);
            if (chaser == nullptr)
                return false;

            int stepsCount = chaser->stepsCount();
            if (stepsCount == 0 && func->type() != Function::SequenceType)
                return false;

            int newItemDuration = int(sf->duration()) + length;
            if (newItemDuration < minDuration)
                newItemDuration = minDuration;
            if (checkOverlapping(track, sf, sf->startTime(), newItemDuration))
                return false;

            quint32 chaserRelativeTime = mapCursorToChaserTime(sf, chaser, cursorTime);

            int insertIndex = chaserStepIndexFromTime(chaser, chaserRelativeTime);
            if (insertIndex < 0)
                return false;

            // In Common mode, all steps share one duration: switch to PerStep first
            // so we can stretch only the step covering the cursor.
            convertChaserCommonToPerStep(chaser);

            ChaserStep *targetStepRef = chaser->stepAt(insertIndex);
            if (targetStepRef == nullptr)
                return false;

            quint32 targetDuration = targetStepRef->duration + quint32(length);
            if (setChaserStepDurationWithUndo(chaser, insertIndex, targetDuration) == false)
                return false;

            setShowItemDurationWithUndo(sf, newItemDuration);
            m_doc->setModified();
            return true;
        }
        default:
        break;
    }

    return false;
}

bool ShowManager::cutShowItemTime(ShowFunction *sf, int length)
{
    return cutShowItemTimeAt(sf, length, m_currentTime);
}

bool ShowManager::cutShowItemTimeAt(ShowFunction *sf, int length, int cursorTime)
{
    if (m_currentShow == nullptr || sf == nullptr || length <= 0)
        return false;

    Function *func = m_doc->function(sf->functionID());
    if (func == nullptr)
        return false;

    int minDuration = minimumTimelineDuration(timeDivision());
    int maxCutDuration = int(sf->duration()) - minDuration;
    if (maxCutDuration <= 0)
        return false;

    int targetCutDuration = qMin(length, maxCutDuration);

    switch (func->type())
    {
        case Function::AudioType:
        case Function::VideoType:
        {
            if (func->runOrder() != Function::Loop)
                return false;
        }
        Q_FALLTHROUGH();
        case Function::SceneType:
        case Function::CollectionType:
        case Function::EFXType:
        case Function::RGBMatrixType:
        {
            int newDuration = int(sf->duration()) - targetCutDuration;
            if (newDuration < minDuration)
                newDuration = minDuration;

            setShowItemDurationWithUndo(sf, newDuration);
            m_doc->setModified();
            return true;
        }
        case Function::ChaserType:
        case Function::SequenceType:
        {
            Chaser *chaser = qobject_cast<Chaser *>(func);
            if (chaser == nullptr || chaser->stepsCount() == 0)
                return false;

            convertChaserCommonToPerStep(chaser);

            quint32 chaserRelativeTime = mapCursorToChaserTime(sf, chaser, cursorTime);

            int cutStartIndex = chaserStepIndexFromTime(chaser, chaserRelativeTime);
            if (cutStartIndex < 0)
                return false;

            quint32 stepStartTime = 0;
            for (int i = 0; i < cutStartIndex; ++i)
                stepStartTime += qMax(quint32(1), chaserStepDuration(chaser, i));

            int cutRemaining = targetCutDuration;
            int cutDuration = 0;
            int stepIndex = cutStartIndex;
            quint32 cursorOffset = chaserRelativeTime > stepStartTime ? (chaserRelativeTime - stepStartTime) : 0;

            while (cutRemaining > 0 && stepIndex < chaser->stepsCount())
            {
                ChaserStep *stepRef = chaser->stepAt(stepIndex);
                if (stepRef == nullptr)
                    break;

                ChaserStep step = *stepRef;
                quint32 stepDuration = qMax(quint32(1), step.duration);
                quint32 offset = qMin(cursorOffset, stepDuration);
                int removable = (stepIndex == cutStartIndex) ? int(stepDuration - offset) : int(stepDuration);
                if (removable <= 0)
                {
                    cursorOffset = 0;
                    stepIndex++;
                    continue;
                }

                int consume = qMin(cutRemaining, removable);

                if (stepIndex == cutStartIndex && offset > 0)
                {
                    quint32 newStepDuration = stepDuration;
                    if (consume < removable)
                        newStepDuration = qMax(quint32(1), quint32(int(stepDuration) - consume));
                    else
                        newStepDuration = qMax(quint32(1), quint32(offset));
                    setChaserStepDurationWithUndo(chaser, stepIndex, newStepDuration);

                    cutDuration += consume;
                    cutRemaining -= consume;
                    cursorOffset = 0;
                    if (consume < removable)
                        break;
                    stepIndex++;
                    continue;
                }

                if (consume < removable)
                {
                    quint32 newStepDuration = qMax(quint32(1), quint32(int(stepDuration) - consume));
                    setChaserStepDurationWithUndo(chaser, stepIndex, newStepDuration);

                    cutDuration += consume;
                    cutRemaining = 0;
                    break;
                }

                if (chaser->stepsCount() <= 1)
                {
                    quint32 newStepDuration = 1;
                    int actualConsume = int(stepDuration - newStepDuration);
                    if (actualConsume <= 0)
                        break;

                    setChaserStepDurationWithUndo(chaser, stepIndex, newStepDuration);

                    cutDuration += actualConsume;
                    cutRemaining -= actualConsume;
                    break;
                }

                Tardis::instance()->enqueueAction(Tardis::ChaserRemoveStep, chaser->id(),
                                                  Tardis::instance()->actionToByteArray(Tardis::ChaserRemoveStep,
                                                                                        chaser->id(), stepIndex),
                                                  QVariant());
                if (chaser->removeStep(stepIndex) == false)
                    break;

                cutDuration += consume;
                cutRemaining -= consume;
            }

            if (cutDuration <= 0)
                return false;

            int newDuration = int(sf->duration()) - cutDuration;
            if (newDuration < minDuration)
                newDuration = minDuration;

            setShowItemDurationWithUndo(sf, newDuration);
            m_doc->setModified();
            return true;
        }
        default:
        break;
    }

    return false;
}

bool ShowManager::insertTimeAtCursor(int length, int cursorTime)
{
    if (m_currentShow == nullptr || length <= 0)
        return false;

    bool hasTarget = false;
    bool hasItemsAfterCursor = false;
    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            if (sf == nullptr || sf->isLocked())
                continue;

            int startTime = int(sf->startTime());
            if (startTime > cursorTime)
                hasItemsAfterCursor = true;

            int endTime = startTime + int(sf->duration());
            if (cursorTime < startTime || cursorTime > endTime)
                continue;

            hasTarget = true;
            if (hasItemsAfterCursor)
                break;
        }

        if (hasTarget && hasItemsAfterCursor)
            break;
    }

    if (!hasTarget && !hasItemsAfterCursor)
        return false;

    if (moveAllItemsAfterCursor(cursorTime, length) == false)
        return false;

    bool changed = false;
    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            if (sf == nullptr || sf->isLocked())
                continue;

            int startTime = int(sf->startTime());
            int endTime = startTime + int(sf->duration());
            if (cursorTime < startTime || cursorTime > endTime)
                continue;

            changed |= insertShowItemTimeAt(sf, length, cursorTime);
        }
    }

    if (hasTarget && !hasItemsAfterCursor && !changed)
        moveAllItemsAfterCursor(cursorTime, -length);

    return changed || hasItemsAfterCursor;
}

bool ShowManager::cutTimeAtCursor(int length, int cursorTime)
{
    if (m_currentShow == nullptr || length <= 0)
        return false;

    bool changed = false;
    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            if (sf == nullptr || sf->isLocked())
                continue;

            int startTime = int(sf->startTime());
            int endTime = startTime + int(sf->duration());
            if (cursorTime < startTime || cursorTime > endTime)
                continue;

            changed |= cutShowItemTimeAt(sf, length, cursorTime);
        }
    }

    if (!changed)
        return false;

    moveAllItemsAfterCursor(cursorTime, -length);

    return changed;
}

void ShowManager::resetContents()
{
    resetView();
    m_currentTime = 0;
    emit currentTimeChanged(m_currentTime);

    m_selectedTrackId = -1;
    m_cursorMovedDuringPause = false;

    if (m_currentShow != nullptr)
    {
        disconnect(m_currentShow, SIGNAL(timeChanged(quint32)), this, SLOT(slotTimeChanged(quint32)));
        disconnect(m_currentShow, SIGNAL(showFinished()), this, SLOT(slotShowFinished()));
        disconnect(m_currentShow, SIGNAL(stopped(quint32)), this, SLOT(slotShowStopped()));
    }

    closeRecording(m_currentTime);
    m_recording = false;
    m_currentShow = nullptr;
    emit recordChanged();

    // the clipboard holds ShowFunction pointers belonging to the show
    // being closed, so drop them to avoid dangling references
    // (the selection is already cleared by resetView() above)
    if (m_clipboard.isEmpty() == false)
    {
        m_clipboard.clear();
        emit clipboardItemsCountChanged(0);
    }

    emit tracksChanged();
    emit isEditingChanged();
    setPlaybackState(false, false);
}

void ShowManager::resetView()
{
    // the selection references the items about to be destroyed,
    // so clear it before deleting anything
    if (m_selectedItems.isEmpty() == false)
    {
        m_selectedItems.clear();
        emit selectedItemsCountChanged(0);
    }

    QMapIterator<quint32, QPointer<QQuickItem>> it(m_itemsMap);
    while (it.hasNext())
    {
        it.next();
        delete it.value().data();
    }
    m_itemsMap.clear();
}

void ShowManager::renderView(QQuickItem *parent)
{
    resetView();

    if (m_currentShow == nullptr)
        return;

    setContextItem(parent);

    int trkIdx = 0;

    foreach (Track *track, m_currentShow->tracks())
    {
        foreach (ShowFunction *sf, track->showFunctions())
        {
            Function *func = m_doc->function(sf->functionID());
            if (func == nullptr)
                continue;

            QQuickItem *newItem = qobject_cast<QQuickItem*>(siComponent->create());

            newItem->setParentItem(parent);
            newItem->setProperty("trackIndex", trkIdx);
            newItem->setProperty("sfRef", QVariant::fromValue(sf));
            newItem->setProperty("funcRef", QVariant::fromValue(func));

            m_itemsMap[sf->id()] = newItem;
        }

        trkIdx++;
    }
}

void ShowManager::enableFlicking(bool enable)
{
    QQuickItem *flickable = qobject_cast<QQuickItem*>(m_view->rootObject()->findChild<QObject *>("showItemsArea"));
    flickable->setProperty("interactive", enable);
}

int ShowManager::showDuration() const
{
    if (m_currentShow == nullptr)
        return 0;

    return m_currentShow->totalDuration();
}

void ShowManager::playShow()
{
    if (m_currentShow == nullptr)
        return;

    if (m_currentShow->isRunning() == false)
    {
        m_cursorMovedDuringPause = false;
        m_currentShow->start(m_doc->masterTimer(), FunctionParent::master(), m_currentTime);
        setPlaybackState(true, false);
        return;
    }

    if (m_currentShow->isPaused())
    {
        if (m_cursorMovedDuringPause)
        {
            m_currentShow->stop(FunctionParent::master());
            m_currentShow->stopAndWait();
            m_cursorMovedDuringPause = false;
            m_currentShow->start(m_doc->masterTimer(), FunctionParent::master(), m_currentTime);
        }
        else
        {
            m_currentShow->setPause(false);
        }

        setPlaybackState(true, false);
        return;
    }

    m_currentShow->setPause(true);
    setPlaybackState(true, true);
}

void ShowManager::stopShow()
{
    if (m_recOpen)
        closeRecording(m_currentTime);
    if (m_currentShow != nullptr && m_currentShow->isRunning())
    {
        m_cursorMovedDuringPause = false;
        m_currentShow->stop(FunctionParent::master());
        setPlaybackState(false, false);
        return;
    }

    setPlaybackState(false, false);

    if (m_currentTime != 0)
    {
        m_currentTime = 0;
        emit currentTimeChanged(m_currentTime);
    }
}

bool ShowManager::isPlaying() const
{
    return m_isPlaying;
}

bool ShowManager::isPaused() const
{
    return m_isPaused;
}

QColor ShowManager::itemsColor() const
{
    return m_itemsColor;
}

void ShowManager::setItemsColor(QColor itemsColor)
{
    if (m_itemsColor == itemsColor)
        return;

    m_itemsColor = itemsColor;
    emit itemsColorChanged(itemsColor);
}

int ShowManager::selectedItemsCount() const
{
    return m_selectedItems.count();
}

int ShowManager::clipboardItemsCount() const
{
    return m_clipboard.count();
}

bool ShowManager::multipleSelection() const
{
    return m_multipleSelection;
}

void ShowManager::setMultipleSelection(bool multipleSelection)
{
    if (m_multipleSelection == multipleSelection)
        return;

    m_multipleSelection = multipleSelection;
    emit multipleSelectionChanged();
}

void ShowManager::setItemSelection(int trackIdx, ShowFunction *sf, QQuickItem *item, bool selected, int keyModifiers)
{
    bool allowMulti = m_multipleSelection
            || (keyModifiers & Qt::ControlModifier)
            || (keyModifiers & Qt::ShiftModifier);
    bool changed = false;

    if (selected == true)
    {
        if (!allowMulti)
        {
            for (int i = m_selectedItems.count() - 1; i >= 0; --i)
            {
                SelectedShowItem si = m_selectedItems.at(i);
                if (si.m_showFunc == sf)
                    continue;
                if (si.m_item != nullptr)
                    si.m_item->setProperty("isSelected", false);
                m_selectedItems.removeAt(i);
                changed = true;
            }
        }

        bool alreadySelected = false;
        foreach (SelectedShowItem si, m_selectedItems)
        {
            if (si.m_showFunc == sf)
            {
                alreadySelected = true;
                break;
            }
        }

        if (!alreadySelected)
        {
            SelectedShowItem selection;
            selection.m_trackIndex = trackIdx;
            selection.m_showFunc = sf;
            selection.m_item = item;
            m_selectedItems.append(selection);
            changed = true;
        }
    }
    else
    {
        for (int i = 0; i < m_selectedItems.count(); i++)
        {
            SelectedShowItem si = m_selectedItems.at(i);
            if (si.m_showFunc == sf)
            {
                m_selectedItems.removeAt(i);
                changed = true;
                break;
            }
        }
    }
    if (changed)
        emit selectedItemsCountChanged(m_selectedItems.count());
    emit itemClicked(App::ShowDragItem);
}

void ShowManager::resetItemsSelection()
{
    foreach (SelectedShowItem ssi, m_selectedItems)
    {
        if (ssi.m_item != nullptr)
            ssi.m_item->setProperty("isSelected", false);
    }
    m_selectedItems.clear();
    emit selectedItemsCountChanged(m_selectedItems.count());
}

QVariantList ShowManager::selectedItemRefs() const
{
    QVariantList list;
    foreach (SelectedShowItem si, m_selectedItems)
    {
        if (si.m_showFunc != nullptr)
            list.append(QVariant::fromValue(si.m_showFunc.data()));
    }
    return list;
}

QStringList ShowManager::selectedItemNames() const
{
    QStringList names;
    foreach (SelectedShowItem si, m_selectedItems)
    {
        if (si.m_showFunc == nullptr)
            continue;

        Function *func = m_doc->function(si.m_showFunc->functionID());
        if (func != nullptr)
            names.append(func->name());
    }

    return names;
}

bool ShowManager::selectedItemsLocked() const
{
    foreach (SelectedShowItem si, m_selectedItems)
    {
        if (si.m_showFunc != nullptr && si.m_showFunc->isLocked())
            return true;
    }
    return false;
}

void ShowManager::setSelectedItemsLock(bool lock)
{
    foreach (SelectedShowItem si, m_selectedItems)
    {
        if (si.m_showFunc != nullptr && si.m_showFunc->isLocked() != lock)
        {
            Tardis::instance()->enqueueAction(Tardis::ShowManagerItemSetLock, si.m_showFunc->id(),
                                              si.m_showFunc->isLocked(), lock);
            si.m_showFunc->setLocked(lock);
        }
    }
}

void ShowManager::slotTimeChanged(quint32 msec_time)
{
    m_currentTime = (int)msec_time;
    emit currentTimeChanged(m_currentTime);

    // the item being recorded grows with the music
    if (m_recOpen && m_currentTime > int(m_recOpen->startTime()))
        m_recOpen->setDuration(quint32(m_currentTime) - m_recOpen->startTime());

    // loop: back to the start of the part when its end is reached
    if (m_loopEnabled && !m_looping && m_currentShow != nullptr && m_isPlaying && !m_isPaused &&
        m_loopEnd > m_loopStart && m_currentTime >= m_loopEnd)
    {
        m_looping = true;
        m_currentShow->stop(FunctionParent::master());
        m_currentShow->stopAndWait();
        m_currentTime = m_loopStart;
        m_currentShow->start(m_doc->masterTimer(), FunctionParent::master(), quint32(m_loopStart));
        setPlaybackState(true, false);
        emit currentTimeChanged(m_currentTime);
        m_looping = false;
    }
}

/*********************************************************************
 * Beat grid, markers and loop (QLC+ Ultimate)
 *********************************************************************/

double ShowManager::gridBpm() const
{
    return m_currentShow ? m_currentShow->beatGridBpm() : 0;
}

int ShowManager::gridOffset() const
{
    return m_currentShow ? int(m_currentShow->beatGridOffset()) : 0;
}

bool ShowManager::hasBeatGrid() const
{
    return m_currentShow != nullptr && m_currentShow->hasBeatGrid();
}

void ShowManager::setBeatSnap(bool on)
{
    if (m_beatSnap == on)
        return;
    m_beatSnap = on;
    emit beatGridChanged();
}

double ShowManager::timeToX(double ms) const
{
    return ms * m_tickSize / (m_timeScale * 1000.0);
}

QColor ShowManager::functionColor(const Doc *doc, Function *func)
{
    // the RGB the function puts on the fixtures, brightest first
    QList<SceneValue> values;
    if (Scene *scene = qobject_cast<Scene *>(func))
        values = scene->values();
    else if (Chaser *chaser = qobject_cast<Chaser *>(func))
    {
        if (chaser->stepsCount() > 0)
        {
            values = chaser->stepAt(0)->values;
            if (values.isEmpty())
                if (Scene *first = qobject_cast<Scene *>(doc->function(chaser->stepAt(0)->fid)))
                    values = first->values();
        }
    }
    if (values.isEmpty())
        return QColor();

    double r = 0, g = 0, b = 0;
    int n = 0;
    QMap<quint32, QVector<int>> perFixture;   // fixture -> r, g, b, w
    for (const SceneValue &sv : values)
    {
        Fixture *fxi = doc->fixture(sv.fxi);
        const QLCChannel *ch = fxi ? fxi->channel(sv.channel) : nullptr;
        if (ch == nullptr || ch->group() != QLCChannel::Intensity)
            continue;
        QVector<int> &c = perFixture[sv.fxi];
        if (c.isEmpty())
            c = QVector<int>(4, -1);
        switch (ch->colour())
        {
            case QLCChannel::Red:   c[0] = sv.value; break;
            case QLCChannel::Green: c[1] = sv.value; break;
            case QLCChannel::Blue:  c[2] = sv.value; break;
            case QLCChannel::White: c[3] = sv.value; break;
            default: break;
        }
    }
    for (const QVector<int> &c : std::as_const(perFixture))
    {
        if (c[0] < 0 && c[1] < 0 && c[2] < 0 && c[3] < 0)
            continue;
        const int w = qMax(0, c[3]);
        r += qMin(255, qMax(0, c[0]) + w);
        g += qMin(255, qMax(0, c[1]) + w);
        b += qMin(255, qMax(0, c[2]) + w);
        n++;
    }
    if (n == 0)
        return QColor();
    QColor c(int(r / n), int(g / n), int(b / n));
    if (c.value() < 40)
        return QColor();   // black: the default colour is more readable
    // full brightness, a bit darker so the item text stays readable
    return QColor::fromHsvF(c.hsvHueF() < 0 ? 0 : c.hsvHueF(), c.hsvSaturationF(), 0.75);
}

void ShowManager::analyzeMusic()
{
    if (m_currentShow == nullptr || m_analysing)
        return;

    Audio *audio = nullptr;
    quint32 audioStart = 0;
    for (Track *track : m_currentShow->tracks())
    {
        for (ShowFunction *sf : track->showFunctions())
        {
            Audio *a = qobject_cast<Audio *>(m_doc->function(sf->functionID()));
            if (a != nullptr && (audio == nullptr || sf->startTime() < audioStart))
            {
                audio = a;
                audioStart = sf->startTime();
            }
        }
    }
    if (audio == nullptr || audio->getSourceFileName().isEmpty())
    {
        m_analysisStatus = QString::fromUtf8("Põe primeiro a música (um Audio) numa faixa do Show.");
        emit analysisChanged();
        return;
    }

    m_analysing = true;
    m_analysisStatus = QString::fromUtf8("A ouvir a música…");
    emit analysisChanged();

    const QString path = audio->getSourceFileName();
    AudioPluginCache *cache = m_doc->audioPluginCache();
    // decoded and analysed in its own thread: the UI keeps running
    auto result = std::make_shared<MusicAnalysis::Result>();
    QThread *thread = QThread::create([cache, path, result]() { *result = MusicAnalysis::analyzeFile(cache, path); });
    connect(thread, &QThread::finished, thread, &QObject::deleteLater);
    connect(thread, &QThread::finished, this, [this, result, audioStart]()
    {
        const MusicAnalysis::Result r = *result;
        m_analysing = false;
        if (!r.ok || m_currentShow == nullptr)
        {
            m_generateStyle = -1;
            m_analysisStatus = r.error.isEmpty() ? QString::fromUtf8("Não consegui analisar a música.") : r.error;
            emit analysisChanged();
            return;
        }

        m_currentShow->setBeatGrid(r.bpm, audioStart + quint32(qRound(r.firstBeatMs)));
        m_analysis = r;
        m_analysisShowId = m_currentShow->id();
        m_analysisAudioStart = audioStart;

        // a marker at the start of every part of the song
        static const QMap<QString, QString> colors = {
            { "intro", "#6aa0ff" }, { "verse", "#9aa4b0" }, { "build", "#ffb020" }, { "chorus", "#ff4fb0" },
            { "drop", "#ff3030" }, { "break", "#30c0c0" }, { "outro", "#8080ff" } };
        m_currentShow->clearMarkers();
        QMap<QString, int> count;
        for (const MusicAnalysis::Section &sec : r.sections)
        {
            const int n = ++count[sec.kind];
            const QString name = MusicAnalysis::kindLabel(sec.kind) + (n > 1 ? QString(" %1").arg(n) : QString());
            m_currentShow->addMarker(audioStart + quint32(qMax(0.0, sec.startMs)), name, QColor(colors.value(sec.kind, "#c0c0c0")));
        }
        m_doc->setModified();

        m_analysisStatus = QString::fromUtf8("%1 BPM · %2 partes").arg(r.bpm, 0, 'f', 2).arg(r.sections.count());
        emit analysisChanged();
        emit beatGridChanged();
        emit markersChanged();

        if (m_generateStyle >= 0)
        {
            const int style = m_generateStyle;
            m_generateStyle = -1;
            createLightsTrack(style);
        }
    });
    thread->start(QThread::LowPriority);
}

/*********************************************************************
 * Lights from the music
 *********************************************************************/

bool ShowManager::canGenerateLights() const
{
    return m_currentShow != nullptr && !m_analysing;
}

void ShowManager::generateLights(int style)
{
    if (m_currentShow == nullptr || m_analysing)
        return;
    if (m_doc->fixtures().isEmpty())
    {
        m_analysisStatus = QString::fromUtf8("Não há luzes no projeto.");
        emit analysisChanged();
        return;
    }
    // the parts of the song are needed: analyse first if they are not known
    if (m_analysisShowId != m_currentShow->id() || !m_analysis.ok)
    {
        m_generateStyle = style;
        analyzeMusic();
        return;
    }
    createLightsTrack(style);
}

namespace
{
using LightValues = QMap<QPair<quint32, quint32>, uchar>;

struct LightStep
{
    LightValues values;
    uint ms = 0;
    uint fade = 0;
};

/* the values of a look (colour, level) on every fixture, every other one
   with the second colour */
LightValues lookOn(const QList<Fixture *> &fixtures, const QColor &a, const QColor &b, int level,
                   const QList<int> &levels = QList<int>())
{
    LightValues values;
    for (int k = 0; k < fixtures.count(); k++)
        WebAccessLive::applyLook(fixtures.at(k), k % 2 ? b : a, true,
                                 levels.isEmpty() ? level : levels.value(k, level), values);
    return values;
}

/* beat k of a part, in ms from its start, without drift */
uint beatLen(double beatMs, int k, double fraction = 1.0)
{
    return uint(qRound(double(k + 1) * beatMs * fraction) - qRound(double(k) * beatMs * fraction));
}
}

void ShowManager::createLightsTrack(int style)
{
    if (m_currentShow == nullptr || !m_analysis.ok)
        return;

    QList<Fixture *> fixtures = m_doc->fixtures();
    std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    const int n = int(fixtures.count());
    const QString trackName = QString::fromUtf8("💡 Luzes da música");
    QString folderName = m_currentShow->name();
    folderName.replace('/', '-');
    const QString folder = QString::fromUtf8("Música/") + folderName;

    // a new run replaces the previous one
    for (Track *t : m_currentShow->tracks())
        if (t->name() == trackName)
        {
            m_currentShow->removeTrack(t->id());
            break;
        }
    QList<quint32> old;
    for (const Function *f : m_doc->functions())
        if (f->path(true) == folder)
            old << f->id();
    for (quint32 id : std::as_const(old))
        m_doc->deleteFunction(id);

    Track *track = new Track(Function::invalidId(), m_currentShow);
    track->setName(trackName);
    m_currentShow->addTrack(track);

    const bool party = style == 0;
    const double beatMs = m_analysis.beatMs();
    static const QRgb pal[] = { 0xFF0000, 0xFF9900, 0xFFFF00, 0x00FF00, 0x00FFFF, 0x0000FF, 0x9900FF, 0xFF00FF };
    // colour pairs for the strong parts, changing every time they come back
    static const QPair<QRgb, QRgb> strong[] = { { 0xFF00FF, 0x00FFFF }, { 0xFF0000, 0xFF9900 }, { 0x0000FF, 0xFF00FF },
                                                 { 0x00FF00, 0x00FFFF }, { 0xFF9900, 0x9900FF } };
    static const QPair<QRgb, QRgb> calm[] = { { 0x0000FF, 0x9900FF }, { 0x00FFFF, 0x0000FF }, { 0x9900FF, 0xFF00FF } };
    int strongIdx = 0, calmIdx = 0;
    int made = 0;

    auto addFunction = [this, &folder, &made](Function *f, const QString &name) -> bool
    {
        f->setName(name);
        if (!m_doc->addFunction(f))
        {
            delete f;
            return false;
        }
        f->setPath(folder);
        made++;
        return true;
    };
    // a looping Sequence of steps on all fixtures
    auto makeSequence = [&](const QString &name, const QList<LightStep> &steps, bool loop) -> quint32
    {
        QSet<QPair<quint32, quint32>> keys;
        for (const LightStep &st : steps)
            for (auto it = st.values.cbegin(); it != st.values.cend(); ++it)
                keys.insert(it.key());
        QList<QPair<quint32, quint32>> sorted = keys.values();
        std::sort(sorted.begin(), sorted.end());

        Scene *base = new Scene(m_doc);
        for (const Fixture *fxi : std::as_const(fixtures))
            base->addFixture(fxi->id());
        for (const auto &key : std::as_const(sorted))
            base->setValue(key.first, key.second, 0);
        if (!addFunction(base, name + QString::fromUtf8(" (base)")))
            return Function::invalidId();

        Sequence *seq = new Sequence(m_doc);
        seq->setBoundSceneID(base->id());
        seq->setRunOrder(loop ? Function::Loop : Function::SingleShot);
        seq->setFadeInMode(Chaser::PerStep);
        seq->setFadeOutMode(Chaser::PerStep);
        seq->setDurationMode(Chaser::PerStep);
        for (const LightStep &st : steps)
        {
            ChaserStep cs(base->id());
            cs.fadeIn = qMin(st.fade, st.ms);
            cs.hold = st.ms - cs.fadeIn;
            cs.duration = st.ms;
            cs.fadeOut = 0;
            for (const auto &key : std::as_const(sorted))
                cs.values << SceneValue(key.first, key.second, st.values.value(key, 0));
            seq->addStep(cs);
        }
        return addFunction(seq, name) ? seq->id() : Function::invalidId();
    };
    auto makeScene = [&](const QString &name, const LightValues &values, uint fadeIn) -> quint32
    {
        Scene *scene = new Scene(m_doc);
        for (const Fixture *fxi : std::as_const(fixtures))
            scene->addFixture(fxi->id());
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            scene->setValue(it.key().first, it.key().second, it.value());
        scene->setFadeInSpeed(fadeIn);
        scene->setFadeOutSpeed(qMin(fadeIn, 1500u));
        return addFunction(scene, name) ? scene->id() : Function::invalidId();
    };

    QMap<QString, int> count;
    for (const MusicAnalysis::Section &sec : std::as_const(m_analysis.sections))
    {
        const int number = ++count[sec.kind];
        const QString name = MusicAnalysis::kindLabel(sec.kind) + (number > 1 ? QString(" %1").arg(number) : QString());
        const double start = qMax(0.0, sec.startMs);
        const double length = sec.endMs - start;
        if (length < beatMs)
            continue;
        const bool isStrong = sec.kind == "chorus" || sec.kind == "drop";
        const QPair<QRgb, QRgb> colours = isStrong ? strong[strongIdx++ % 5] : calm[calmIdx++ % 3];
        const QColor a(colours.first), b(colours.second);
        quint32 fid = Function::invalidId();

        if (sec.kind == "intro" || sec.kind == "outro" || sec.kind == "break" || (!party && sec.kind == "verse"))
        {
            // calm: one look, slow fade
            const int level = sec.kind == "break" ? 70 : (sec.kind == "verse" ? 150 : 100);
            fid = makeScene(name, lookOn(fixtures, a, b, level), uint(qMin(4.0 * beatMs, length / 2)));
        }
        else if (sec.kind == "verse")
        {
            // the two colours swap every bar with a crossfade
            QList<LightStep> steps;
            for (int bar = 0; bar < 2; bar++)
            {
                LightStep st;
                st.values = lookOn(fixtures, bar ? b : a, bar ? a : b, 170);
                st.ms = uint(qRound(4 * beatMs));
                st.fade = st.ms / 2;
                steps << st;
            }
            fid = makeSequence(name, steps, true);
        }
        else if (sec.kind == "build")
        {
            // a chase on every beat getting brighter, the last bar on eighth notes
            QList<LightStep> steps;
            const int beats = qMax(4, int(std::floor(length / beatMs)));
            for (int k = 0; k < beats; k++)
            {
                const double rise = double(k) / double(qMax(1, beats - 1));
                const bool lastBar = k >= beats - 4;
                for (int half = 0; half < (lastBar ? 2 : 1); half++)
                {
                    QList<int> levels;
                    for (int f = 0; f < n; f++)
                        levels << (lastBar ? (half == 0 ? 255 : 0) : ((k % qMax(1, n)) == f ? 255 : int(30 + 60 * rise)));
                    LightStep st;
                    st.values = lookOn(fixtures, a, b, 255, levels);
                    st.ms = lastBar ? beatLen(beatMs, k * 2 + half, 0.5) : beatLen(beatMs, k);
                    steps << st;
                }
            }
            fid = makeSequence(name, steps, false);
        }
        else if (sec.kind == "drop" && party)
        {
            // the drop: a white hit, then a new colour on every beat, each
            // fixture one colour ahead
            QList<LightStep> steps;
            LightStep hit;
            hit.values = lookOn(fixtures, Qt::white, Qt::white, 255);
            hit.ms = uint(qRound(beatMs / 2));
            steps << hit;
            for (int k = 0; k < 8; k++)
            {
                LightValues v;
                for (int f = 0; f < n; f++)
                    WebAccessLive::applyLook(fixtures.at(f), QColor(pal[(k + f * 3) % 8]), true, 255, v);
                LightStep on;
                on.values = v;
                on.ms = k == 0 ? uint(qRound(beatMs / 2)) : uint(qRound(beatMs * 0.6));
                steps << on;
                if (k > 0)
                {
                    LightStep decay = on;
                    for (auto it = decay.values.begin(); it != decay.values.end(); ++it)
                    {
                        const QLCChannel *ch = m_doc->fixture(it.key().first)->channel(it.key().second);
                        if (ch && ch->group() == QLCChannel::Intensity && ch->colour() == QLCChannel::NoColour)
                            it.value() = uchar(it.value() * 0.35);
                    }
                    decay.ms = beatLen(beatMs, k) - on.ms;
                    decay.fade = decay.ms;
                    steps << decay;
                }
            }
            fid = makeSequence(name, steps, true);
        }
        else
        {
            // chorus (and a soft drop): a pulse on every beat, the colours
            // swapping every bar
            QList<LightStep> steps;
            const double pulseLow = party ? 0.45 : 0.7;
            for (int bar = 0; bar < 2; bar++)
            {
                for (int k = 0; k < 4; k++)
                {
                    LightStep on;
                    on.values = lookOn(fixtures, bar ? b : a, bar ? a : b, 255);
                    on.ms = uint(qRound(beatMs * 0.25));
                    LightStep off;
                    off.values = lookOn(fixtures, bar ? b : a, bar ? a : b, int(255 * pulseLow));
                    off.ms = beatLen(beatMs, bar * 4 + k) - on.ms;
                    off.fade = off.ms;
                    steps << on << off;
                }
            }
            fid = makeSequence(name, steps, true);
        }

        if (fid == Function::invalidId())
            continue;
        ShowFunction *sf = track->createShowFunction(fid);
        sf->setStartTime(m_analysisAudioStart + quint32(qRound(start)));
        sf->setDuration(quint32(qRound(length)));
        sf->setColor(isStrong ? a : QColor(a).darker(130));
    }

    m_doc->setModified();
    m_analysisStatus = QString::fromUtf8("Criei %1 funções na faixa \"%2\" (pasta %3).").arg(made).arg(trackName, folder);
    emit analysisChanged();
    emit tracksChanged();
    emit showDurationChanged(m_currentShow->totalDuration());
    emit lightsGenerated();
}

/*********************************************************************
 * Live recording
 *********************************************************************/

void ShowManager::setRecording(bool on)
{
    if (on == m_recording)
        return;
    if (on && m_currentShow == nullptr)
        return;
    m_recording = on;
    if (on)
    {
        // the pads: every function that makes light, Scenes first
        m_recFunctions.clear();
        QList<Function *> list;
        for (Function *f : m_doc->functions())
        {
            const Function::Type t = f->type();
            if (t == Function::ShowType || t == Function::AudioType || t == Function::VideoType ||
                f->name().endsWith(QString::fromUtf8(" (base)")))
                continue;
            list << f;
        }
        std::sort(list.begin(), list.end(), [](const Function *a, const Function *b)
        {
            if ((a->type() == Function::SceneType) != (b->type() == Function::SceneType))
                return a->type() == Function::SceneType;
            return a->name().localeAwareCompare(b->name()) < 0;
        });
        for (const Function *f : std::as_const(list))
            m_recFunctions << f->id();
        m_recPage = 0;
        m_recTrackId = Track::invalidId();
    }
    else
    {
        closeRecording(m_currentTime);
        m_recTrackId = Track::invalidId();
    }
    emit recordChanged();
}

int ShowManager::recordPages() const
{
    return qMax(1, int((m_recFunctions.count() + 9) / 10));
}

void ShowManager::setRecordPage(int page)
{
    m_recPage = qBound(0, page, recordPages() - 1);
    emit recordChanged();
}

QVariantList ShowManager::recordPads() const
{
    QVariantList pads;
    for (int i = 0; i < 10; i++)
    {
        const int idx = m_recPage * 10 + i;
        if (idx >= m_recFunctions.count())
            break;
        Function *f = m_doc->function(m_recFunctions.at(idx));
        if (f == nullptr)
            continue;
        const QColor c = functionColor(m_doc, f);
        QVariantMap pad;
        pad["index"] = i;
        pad["id"] = f->id();
        pad["name"] = f->name();
        pad["key"] = i == 9 ? 0 : i + 1;
        pad["color"] = c.isValid() ? c : ShowFunction::defaultColor(f->type());
        pad["active"] = f->id() == m_recRunning;
        pads << pad;
    }
    return pads;
}

void ShowManager::closeRecording(int timeMs)
{
    if (m_recOpen)
    {
        int end = timeMs;
        if (m_beatSnap && hasBeatGrid())
            end = int(m_currentShow->nearestBeat(quint32(qMax(0, end))));
        if (end > int(m_recOpen->startTime()))
            m_recOpen->setDuration(quint32(end) - m_recOpen->startTime());
        m_recOpen.clear();
        m_doc->setModified();
    }
    if (Function *f = m_doc->function(m_recRunning))
        if (f->isRunning())
            f->stop(FunctionParent::master());
    m_recRunning = Function::invalidId();
}

void ShowManager::recordStop()
{
    closeRecording(m_currentTime);
    emit recordChanged();
}

void ShowManager::recordPad(int index)
{
    if (!m_recording || m_currentShow == nullptr)
        return;
    const int idx = m_recPage * 10 + index;
    if (index < 0 || index > 9 || idx >= m_recFunctions.count())
        return;
    const quint32 fid = m_recFunctions.at(idx);
    Function *func = m_doc->function(fid);
    if (func == nullptr)
        return;

    // the same pad again: that light ends
    const bool same = fid == m_recRunning;
    closeRecording(m_currentTime);
    if (same)
    {
        emit recordChanged();
        return;
    }

    // the recording track of this take
    Track *track = m_currentShow->track(m_recTrackId);
    if (track == nullptr)
    {
        int take = 1;
        for (Track *t : m_currentShow->tracks())
            if (t->name().startsWith(QString::fromUtf8("⏺ Gravação")))
                take++;
        track = new Track(Function::invalidId(), m_currentShow);
        track->setName(QString::fromUtf8("⏺ Gravação %1").arg(take));
        m_currentShow->addTrack(track);
        m_recTrackId = track->id();
        emit tracksChanged();
    }

    int start = m_currentTime;
    if (m_beatSnap && hasBeatGrid())
        start = int(m_currentShow->nearestBeat(quint32(qMax(0, start))));

    ShowFunction *sf = track->createShowFunction(fid);
    sf->setStartTime(quint32(qMax(0, start)));
    sf->setDuration(hasBeatGrid() ? quint32(qRound(60000.0 / m_currentShow->beatGridBpm())) : 500);
    const QColor c = functionColor(m_doc, func);
    sf->setColor(c.isValid() ? c : ShowFunction::defaultColor(func->type()));
    addShowItem(sf, track->id());
    m_recOpen = sf;
    m_doc->setModified();

    // the music starts if it was not playing (first: starting a Show stops
    // the functions it uses), then the light comes on
    if (!m_isPlaying)
        playShow();
    func->start(m_doc->masterTimer(), FunctionParent::master());
    m_recRunning = fid;
    emit recordChanged();
}

void ShowManager::setBeatGrid(double bpm, int offsetMs)
{
    if (m_currentShow == nullptr)
        return;
    m_currentShow->setBeatGrid(bpm, quint32(qMax(0, offsetMs)));
    m_doc->setModified();
    emit beatGridChanged();
}

void ShowManager::nudgeBeatGrid(int ms)
{
    if (!hasBeatGrid())
        return;
    const double period = 60000.0 / m_currentShow->beatGridBpm();
    double offset = double(m_currentShow->beatGridOffset()) + ms;
    while (offset < 0)
        offset += period * m_currentShow->beatGridBeatsPerBar();
    setBeatGrid(m_currentShow->beatGridBpm(), qRound(offset));
}

void ShowManager::scaleBeatGrid(double factor)
{
    if (!hasBeatGrid() || factor <= 0)
        return;
    setBeatGrid(m_currentShow->beatGridBpm() * factor, int(m_currentShow->beatGridOffset()));
}

void ShowManager::clearBeatGrid()
{
    if (m_currentShow == nullptr)
        return;
    m_currentShow->setBeatGrid(0, 0);
    m_doc->setModified();
    emit beatGridChanged();
}

int ShowManager::snapToBeat(int timeMs) const
{
    if (!hasBeatGrid() || !m_beatSnap)
        return timeMs;
    return int(m_currentShow->nearestBeat(quint32(qMax(0, timeMs))));
}

QVariantList ShowManager::gridLines(double fromX, double toX) const
{
    QVariantList lines;
    if (!hasBeatGrid() || m_tickSize <= 0 || toX <= fromX)
        return lines;

    const double period = 60000.0 / m_currentShow->beatGridBpm();
    const int perBar = m_currentShow->beatGridBeatsPerBar();
    const double beatPx = timeToX(period);
    // too dense: bars only, or every 4th / 16th bar
    int every = 1;
    if (beatPx < 6)
    {
        every = perBar;
        while (beatPx * every < 8)
            every *= 4;
    }
    const double offset = m_currentShow->beatGridOffset();
    const double msPerPx = (m_timeScale * 1000.0) / m_tickSize;
    qint64 first = qint64(std::floor((fromX * msPerPx - offset) / period));
    const qint64 last = qint64(std::ceil((toX * msPerPx - offset) / period));
    if (last - first > 4000)
        return lines;
    // start on a multiple of every, counted from bar 1
    while (((first % every) + every) % every != 0)
        first++;
    for (qint64 i = first; i <= last; i += every)
    {
        const double t = offset + double(i) * period;
        if (t < 0)
            continue;
        QVariantMap m;
        m["x"] = timeToX(t);
        m["bar"] = int(std::floor(double(i) / perBar)) + 1;
        m["beat"] = int(((i % perBar) + perBar) % perBar);
        lines.append(m);
    }
    return lines;
}

QVariantList ShowManager::markers() const
{
    QVariantList list;
    if (m_currentShow == nullptr)
        return list;
    const QList<Show::Marker> ms = m_currentShow->markers();
    for (int i = 0; i < ms.count(); i++)
    {
        QVariantMap m;
        m["index"] = i;
        m["time"] = ms.at(i).time;
        m["name"] = ms.at(i).name;
        m["color"] = ms.at(i).color.isValid() ? ms.at(i).color : QColor("#ffcc33");
        list.append(m);
    }
    return list;
}

void ShowManager::addMarker(int timeMs, const QString &name)
{
    if (m_currentShow == nullptr)
        return;
    const QString n = name.trimmed().isEmpty()
                      ? QString::fromUtf8("Marcador %1").arg(m_currentShow->markers().count() + 1) : name.trimmed();
    m_currentShow->addMarker(quint32(qMax(0, timeMs)), n.left(40), QColor("#ffcc33"));
    m_doc->setModified();
    emit markersChanged();
}

void ShowManager::renameMarker(int index, const QString &name)
{
    if (m_currentShow == nullptr || name.trimmed().isEmpty())
        return;
    m_currentShow->setMarkerName(index, name.trimmed().left(40));
    m_doc->setModified();
    emit markersChanged();
}

void ShowManager::moveMarker(int index, int timeMs)
{
    if (m_currentShow == nullptr)
        return;
    m_currentShow->setMarkerTime(index, quint32(qMax(0, timeMs)));
    m_doc->setModified();
    emit markersChanged();
}

void ShowManager::removeMarker(int index)
{
    if (m_currentShow == nullptr)
        return;
    m_currentShow->removeMarker(index);
    m_doc->setModified();
    emit markersChanged();
}

void ShowManager::jumpToMarker(int direction)
{
    if (m_currentShow == nullptr)
        return;
    const QList<Show::Marker> ms = m_currentShow->markers();
    int target = direction < 0 ? 0 : -1;
    for (const Show::Marker &m : ms)
    {
        if (direction > 0 && int(m.time) > m_currentTime + 10)
        {
            target = int(m.time);
            break;
        }
        // going back: a little slack so a double press goes one further
        if (direction < 0 && int(m.time) < m_currentTime - 300)
            target = int(m.time);
    }
    if (target < 0)
        return;
    setCurrentTime(target);
}

void ShowManager::setLoopEnabled(bool on)
{
    if (on && m_currentShow != nullptr)
    {
        // the part around the cursor: between the markers before and after it
        int start = 0;
        int end = showDuration();
        for (const Show::Marker &m : m_currentShow->markers())
        {
            if (int(m.time) <= m_currentTime)
                start = int(m.time);
            else
            {
                end = int(m.time);
                break;
            }
        }
        // no markers but a beat grid: 8 bars from the bar of the cursor
        if (m_currentShow->markers().isEmpty() && hasBeatGrid())
        {
            const double bar = 4 * 60000.0 / m_currentShow->beatGridBpm();
            const double off = m_currentShow->beatGridOffset();
            start = int(qMax(0.0, off + std::floor((m_currentTime - off) / bar) * bar));
            end = int(start + 8 * bar);
        }
        if (end <= start)
            on = false;
        m_loopStart = start;
        m_loopEnd = end;
    }
    if (m_loopEnabled == on)
    {
        emit loopChanged();
        return;
    }
    m_loopEnabled = on;
    emit loopChanged();
}

void ShowManager::slotShowFinished()
{
    stopShow();
}

void ShowManager::slotShowStopped()
{
    /* The stopped signal is emitted by the MasterTimer thread and so arrives
       queued. Ignore it if the Show has been started again in the meantime,
       like when resuming playback after moving the cursor during a pause */
    if (m_currentShow != nullptr && m_currentShow->stopped() == false)
        return;

    setPlaybackState(false, false);
}

void ShowManager::setPlaybackState(bool playing, bool paused)
{
    if (playing == false)
        paused = false;

    if (m_isPlaying != playing)
    {
        m_isPlaying = playing;
        emit isPlayingChanged(m_isPlaying);
    }

    if (m_isPaused != paused)
    {
        m_isPaused = paused;
        emit isPausedChanged(m_isPaused);
    }
}

bool ShowManager::checkOverlapping(Track *track, ShowFunction *sourceFunc,
                                   quint32 startTime, quint32 duration) const
{
    if (track == nullptr)
        return false;

    foreach (ShowFunction *sf, track->showFunctions())
    {
        if (sf == sourceFunc)
            continue;

        Function *func = m_doc->function(sf->functionID());
        if (func != nullptr)
        {
            quint32 fst = sf->startTime();
            if ((startTime >= fst && startTime <= fst + sf->duration()) ||
                (fst >= startTime && fst <= startTime + duration))
            {
                return true;
            }
        }
    }

    return false;
}

QVariantList ShowManager::previewData(Function *f) const
{
    QVariantList data;
    if (f == nullptr)
        return data;

    switch (f->type())
    {
        case Function::ChaserType:
        case Function::SequenceType:
        {
            Chaser *chaser = qobject_cast<Chaser *>(f);
            quint32 stepsTimeCounter = 0;

            foreach (ChaserStep step, chaser->steps())
            {
                uint stepFadeIn = step.fadeIn;
                uint stepFadeOut = step.fadeOut;
                uint stepDuration = step.duration;
                if (chaser->fadeInMode() == Chaser::Common)
                    stepFadeIn = chaser->fadeInSpeed();
                if (chaser->fadeOutMode() == Chaser::Common)
                    stepFadeOut = chaser->fadeOutSpeed();
                if (chaser->durationMode() == Chaser::Common)
                    stepDuration = chaser->duration();

                stepsTimeCounter += stepDuration;

                if (stepFadeIn > 0)
                {
                    data.append(FadeIn);
                    data.append(stepFadeIn);
                }
                data.append(StepDivider);
                data.append(stepsTimeCounter);

                if (stepFadeOut > 0)
                {
                    data.append(FadeOut);
                    data.append(stepFadeOut);
                }
            }
        }
        break;

        /* All the other Function types */
        case Function::AudioType:
        case Function::VideoType:
        {
            data.append(RepeatingDuration);
            data.append(f->totalDuration());
            data.append(FadeIn);
            data.append(f->fadeInSpeed());
            data.append(FadeOut);
            data.append(f->fadeOutSpeed());
        }
        break;
        default:
        {
            data.append(RepeatingDuration);
            data.append(f->totalDuration());
        }
        break;
    }

    return data;
}

void ShowManager::copyToClipboard()
{
    m_clipboard.clear();

    for (SelectedShowItem item : m_selectedItems)
        m_clipboard.append(item);

    emit clipboardItemsCountChanged(m_clipboard.count());
}

bool ShowManager::pasteFromClipboard()
{
    if (m_currentShow == nullptr)
        return false;

    quint32 lowerTime = UINT_MAX;
    quint32 lowerTrack = UINT_MAX;

    // pre-parse copied items to find the ones with the
    // lowest start time and the topmost track
    for (SelectedShowItem item : m_clipboard)
    {
        if (item.m_showFunc == nullptr)
            continue;

        if (item.m_showFunc->startTime() < lowerTime)
            lowerTime = item.m_showFunc->startTime();

        if (item.m_trackIndex < lowerTrack)
            lowerTrack = item.m_trackIndex;
    }

    QList<Track*> trackList = m_currentShow->tracks();

    // paste on the currently selected track, if any. Items copied from
    // multiple tracks keep their relative track offset, just like they
    // keep their relative start time
    int targetTrack = trackList.indexOf(m_currentShow->track(selectedTrackId()));
    if (targetTrack < 0)
        targetTrack = int(lowerTrack);

    bool overlapping = false;
    int pasted = 0;

    // now add the ShowFunctions on the proper tracks
    // while keeping the delta time of the original items
    for (SelectedShowItem item : m_clipboard)
    {
        if (item.m_showFunc == nullptr)
            continue;

        int trackIdx = targetTrack + (int(item.m_trackIndex) - int(lowerTrack));

        // don't paste outside the existing tracks
        if (trackIdx < 0 || trackIdx >= trackList.count())
            continue;

        Track *track = trackList.at(trackIdx);

        if (checkOverlapping(track, item.m_showFunc, m_currentTime, item.m_showFunc->duration()))
        {
            overlapping = true;
            continue;
        }

        Function *func = m_doc->function(item.m_showFunc->functionID());
        if (func == nullptr)
            continue;

        if (func->type() == Function::SequenceType)
        {
            Sequence *sequence = qobject_cast<Sequence*>(func);
            Scene *scene = qobject_cast<Scene*>(m_doc->function(sequence->boundSceneID()));
            if (scene == nullptr)
                continue;

            sequence->setBoundSceneID(scene->id());
        }

        addItems(contextItem(), trackIdx,
                 m_currentTime + item.m_showFunc->startTime() - lowerTime,
                 QVariantList() << func->id(), item.m_showFunc.data());
        pasted++;
    }

    // signal a failure only if overlapping prevented
    // every single item from being pasted
    return pasted > 0 || overlapping == false;
}
