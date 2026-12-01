/*
  Q Light Controller Plus
  webaccesslive.h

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

#ifndef WEBACCESSLIVE_H
#define WEBACCESSLIVE_H

#include <QSharedPointer>
#include <QElapsedTimer>
#include <QColor>
#include <QStringList>
#include <QMutex>
#include <QMap>
#include <QSet>

#include "dmxsource.h"

class GenericFader;
class QLCChannel;
class Fixture;
class Doc;

/**
 * Engine behind the web "Live" page (DJ, Theatre and Test modes).
 *
 * Live overrides (strobe, blinder, fixture highlight, test channels) are
 * written through their own fader with Flashing priority, so they sit on
 * top of running scenes and chasers and disappear cleanly on release.
 *
 * Commands arrive over the web socket as
 *   QLC+LIVE|<command>|<args...>
 * and handleCommand() returns the reply to send back (may be empty).
 */
class WebAccessLive final : public DMXSource
{
public:
    explicit WebAccessLive(Doc *doc);
    ~WebAccessLive() override;

    /** Process one command (without the "QLC+LIVE" prefix) */
    QString handleCommand(const QStringList &args);

    /** Current state: "LIVE|state|blackout|gm|bpm|strobe|speed|blinder" */
    QString stateMessage() const;

    /** @reimp */
    void writeDMX(MasterTimer *timer, QList<Universe*> universes) override;

    /*********************************************************************
     * Override computation (public for unit tests)
     *********************************************************************/
public:
    /** DMX value for a shutter channel to strobe at @a speed (0 = slowest,
     *  255 = fastest). Returns -1 if the channel cannot strobe */
    static int strobeValue(const QLCChannel *ch, uchar speed);

    /** DMX value that opens a shutter channel, -1 if unknown */
    static int shutterOpenValue(const QLCChannel *ch);

    /** DMX value that selects the colour wheel slot closest to @a color,
     *  -1 if the channel has no colour slots */
    static int wheelValue(const QLCChannel *ch, const QColor &color);

    /** Add to @a values the colour mixing / wheel channels of @a fxi
     *  needed to show @a color. Returns false if the fixture cannot */
    static bool colorValues(const Fixture *fxi, const QColor &color,
                            QMap<QPair<quint32, quint32>, uchar> &values);

    /** Recompute the override map from the current live state */
    QMap<QPair<quint32, quint32>, uchar> computeValues() const;

    /** Intensity channels of fixtures with no strobe channel: while the
     *  strobe is on, they are flashed by software instead */
    QList<QPair<quint32, quint32> > computeSoftStrobeKeys() const;

    /** Software strobe frequency (Hz) for a strobe speed 0-255 */
    static double softStrobeHz(uchar speed);

    /** Is the software strobe lit @a ms after it started? */
    static bool softStrobeLit(qint64 ms, uchar speed);

    bool strobe() const { return m_strobe; }
    bool blinder() const { return m_blinder; }
    bool colorActive() const { return m_colorOn; }

private:
    void setStrobe(bool on, int speed);
    void setBlinder(bool on);
    void setColor(const QString &hex);
    void setHighlight(quint32 fxi, bool on);
    void setTestChannel(quint32 fxi, quint32 ch, int value);
    void releaseAll();
    void applyFullOn(QMap<QPair<quint32, quint32>, uchar> &values, const Fixture *fxi) const;
    void rebuild();

    QString functionsMessage() const;
    QString fixturesMessage() const;
    QString fixtureChannelsMessage(quint32 fxi) const;
    QString chaserStep(quint32 fid, bool forward);

private:
    Doc *m_doc;

    bool m_strobe;
    uchar m_strobeSpeed;
    bool m_blinder;
    bool m_colorOn;
    QColor m_color;
    QSet<quint32> m_highlight;
    QMap<QPair<quint32, quint32>, uchar> m_testChannels;

    /** Protects m_values and m_dirty (main thread vs MasterTimer thread) */
    mutable QMutex m_mutex;
    QMap<QPair<quint32, quint32>, uchar> m_values;
    bool m_dirty;
    QList<QPair<quint32, quint32> > m_softStrobeKeys;
    uchar m_softStrobeSpeed;
    QElapsedTimer m_softStrobeClock;
    QMap<quint32, QSharedPointer<GenericFader> > m_faders;
};

#endif
