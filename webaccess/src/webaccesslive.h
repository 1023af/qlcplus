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
#include <QPointF>
#include <QStringList>
#include <QMutex>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>

#include "dmxsource.h"
#include "theatrecueengine.h"

class GenericFader;
class QTimer;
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
class LiveCommandLine;

class ScriptDesignJob;
class ShowSync;

class WebAccessLive final : public DMXSource
{
    friend class LiveCommandLine;

public:
    explicit WebAccessLive(Doc *doc);
    ~WebAccessLive() override;

    /** Process one command (without the "QLC+LIVE" prefix) */
    QString handleCommand(const QStringList &args);

    /** "Script to lights" scenes ({title, color, alt, level, effect, speed,
     *  fade, reason}) as real QLC+ functions in the folder "Guião/@a title":
     *  a Scene per still look, a looping Sequence per effect and a cue list
     *  Chaser (manual GO, one step per scene). An earlier run with the same
     *  title is replaced. Returns the cue list id, invalid if nothing made */
    static quint32 createDesignFunctions(Doc *doc, const QJsonArray &scenes, const QString &title,
                                         int *created = nullptr, const QJsonObject &layout = QJsonObject());

    /*********************************************************************
     * Zones of the script lights
     *
     * @a layout is the saved script ("live.script"): "zones" lists up to 4
     * zones {name, fixtures:[ids]} and "out" the fixtures the play leaves
     * alone. A cue gives every zone its colour: "color" (zone 1), "alt"
     * (zone 2), "color3", "color4". A fixture in no zone plays in zone 1,
     * so a light added to the project works at once. Without "zones" the
     * old rule stays: every other fixture takes the second colour
     *********************************************************************/
    static const QStringList &designZoneKeys();
    /** Zone index (0..3) of every fixture of @a fixtures, -1 = left out */
    static QList<int> designZoneMap(const QList<Fixture *> &fixtures, const QJsonObject &layout);
    /** What the stage shows now, as a cue look: a colour per zone (scaled
     *  by its brightness) and the level of the brightest zone */
    static QJsonObject captureDesignLook(Doc *doc, const QJsonObject &layout);
    /** The colour and brightness (0..1) a fixture shows in @a dmx */
    static QColor fixtureOutputColor(const Fixture *fxi, const QByteArray &dmx, double *brightness);

    /** Current state: "LIVE|state|blackout|gm|bpm|strobe|speed|blinder|color|pos|move|dimfx|sel|emergency|allLevel|fxSync|held|auto|bars|style|build" */
    QString stateMessage() const;
    /** "" when every universe with lights has a working output, else a short text */
    QString outputProblem() const;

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

    /** "No function" value of a colour macro / program channel, -1 = none */
    static int macroOffValue(const QLCChannel *ch);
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

    /*********************************************************************
     * Moving heads and dimmer effects (generated every MasterTimer tick)
     *********************************************************************/
    enum MoveMode { MoveNone, MoveCircle, MoveEight, MoveWave };
    enum DimFxMode { DimFxNone, DimFxChase, DimFxWave, DimFxRandom, DimFxPulse,
                     DimFxBounce, DimFxAlternate, DimFxBuild, DimFxSparkle, DimFxSaw };

    /** Pan/tilt (0.0-1.0) of the movement @a mode at @a cycles (1.0 = one
     *  full movement) around @a centerPan/@a centerTilt with @a size 0-1 */
    static QPointF movePoint(int mode, double cycles, double centerPan,
                             double centerTilt, double size);

    /** Dimmer level 0.0-1.0 of fixture @a index (of @a count) for the
     *  effect @a mode at @a beats (1.0 = one beat) */
    static double dimFxLevel(int mode, double beats, int index, int count);

    /** Named positions: centro, cima, baixo, esquerda, direita, leque */
    static bool positionPreset(const QString &name, QPointF &point);

    /** Pan/tilt channels of @a fxi with their 16-bit value @a point
     *  (fine channels included) */
    static void panTiltValues(const Fixture *fxi, const QPointF &point,
                              QMap<QPair<quint32, quint32>, uchar> &values);

    /** Values generated at @a ms by the running movement/dimmer effect */
    QMap<QPair<quint32, quint32>, uchar> dynamicValues(qint64 ms) const;

    /** Software strobe frequency (Hz) for a strobe speed 0-255 */
    static double softStrobeHz(uchar speed);

    /** Is the software strobe lit @a ms after it started? */
    static bool softStrobeLit(qint64 ms, uchar speed);

    bool strobe() const { return m_strobe; }
    bool blinder() const { return m_blinder; }
    bool colorActive() const { return !m_colors.isEmpty(); }
    bool workLight() const { return m_workLight; }
    QSet<quint32> selection() const { return m_selection; }

    /** A movement or dimmer effect needs per-tick output */
    bool dynamicActive() const;

    /*********************************************************************
     * Autopilot and build/drop (improvising without touching anything)
     *********************************************************************/
    /** One look of the autopilot: two colours (even/odd fixtures) and a
     *  dimmer effect. @a prevColor is the colour index of the previous look,
     *  so two looks in a row never share the main colour */
    struct AutoLook
    {
        QColor a, b;
        int colorIndex = 0;
        int dimFx = DimFxNone;
    };
    /** Palette of the autopilot: the QLC+ colours of the Live page */
    static const QStringList &autoPalette();
    /** Look number @a step for @a style ("festa", "calmo", "mix") */
    static AutoLook autoLook(quint32 seed, int step, const QString &style, int prevColor);
    /** Length of one autopilot look in ms: @a bars bars of 4 beats at @a bpm */
    static int autoPeriodMs(int bpm, int bars);
    /** Strobe speed of the build @a ms after it started (rises over 8 beats) */
    static int buildStrobeSpeed(qint64 ms, int bpm);

    bool autoActive() const { return m_autoOn; }
    int autoStep() const { return m_autoStep; }
    bool buildActive() const { return m_buildOn; }
    /** Next autopilot look now (also used by the timer and the drop) */
    void autoNext();

private:
    void setAuto(bool on, int bars, const QString &style, const QString &targets = QString());
    void rememberCue(quint32 fid, int index);
    void setBuild(bool on);
    void stopAutoAndBuild();

    bool m_autoOn = false;
    int m_autoBars = 4;
    QString m_autoStyle = "festa";
    int m_autoStep = 0;
    int m_autoPrevColor = -1;
    quint32 m_autoSeed = 1;
    QList<quint32> m_autoTargets;     ///< sorted; set when the autopilot starts
    QTimer *m_autoTimer = nullptr;
    bool m_buildOn = false;
    QElapsedTimer m_buildClock;
    QTimer *m_buildTimer = nullptr;
    QTimer *m_dropTimer = nullptr;

public:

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
    QString groupsMessage() const;
    QString diagnosticsMessage() const;
    QString dmxMessage(quint32 universe) const;
    QString colorState() const;

    /*********************************************************************
     * Theatre cue stack (stored in the project as a Chaser)
     *********************************************************************/
public:
    /** Cues of chaser @a fid, read from its steps (empty if not a chaser) */
    QVector<TheatreCueEngine::Cue> loadCues(quint32 fid) const;
    /** Per cue of @a fid: the function it plays when it is not a still look
     *  (a looping Sequence, an EFX...), invalid for Scene cues */
    QVector<quint32> cueFunctions(quint32 fid) const;
    /** Start the function of the current cue, stop the one of the cue left */
    void syncCueFunction();
    bool currentCueIsFunction() const;   // m_mutex held

    /** Tracking record: store the current Live programmer as cue @a number
     *  of chaser @a fid. Only channels that differ from the tracked state
     *  of the previous cue are stored. Returns the cue index, -1 on error */
    int recordCue(quint32 fid, const QString &number, const QString &label,
                  int inMs, int outMs, int followMs, const QString &notes,
                  int delayMs = 0);

    /** Playback state, for tests */
    int cueIndex() const;
    /** "LIVE|cueresume|fid|index|number|label|minutes ago", index -1 when
     *  there is nothing to resume on the cue list @a fid */
    QString resumeMessage(quint32 fid) const;

    /** Printable cue sheet of cue list @a fid (HTML page): cue, name, cue
     *  line, colour per zone, effect, fade, rehearsal times and notes.
     *  Uses the Guião of the project when the list was made from it */
    static QString cueSheetHtml(Doc *doc, quint32 fid);

    /** Rehearsal mode: real time of every cue between GOs, quick notes
     *  per cue, optional instant fades. Stored in the project */
    QString rehearsalCommand(const QStringList &args);
    QString rehearsalMessage(quint32 fid);
    /** Notes the cue change since the last call (main thread) */
    void trackRehearsal();

    /** What the lights show now and what the next cue of @a fid will show,
     *  light by light (colour + brightness), for the stage preview */
    QString cuePreviewMessage(quint32 fid);
    /** Pre-show check of cue list @a fid: output, cues that change nothing,
     *  repeated numbers, cue lines missing, Guião out of date, open notes... */
    QString showCheckMessage(quint32 fid);

    /** Show log: every cue change of a performance (time, GO/BACK/jump,
     *  intervals), kept in the project for the last 10 performances */
    void trackShow();
    QString showLogMessage(quint32 fid);
    static QString showLogHtml(Doc *doc, quint32 fid, int which);

    /** Read-only cue view for the sound operator (/deixas): where the play
     *  is, the cue line of the next cues, clocks */
    QString cueViewMessage();

    /** Audio Lab (/audiolab), the lights are never touched:
     *  audio|frame|json (RTA + feedback candidates from the page that has
     *  the microphone, sent to every page), audio|stop, audio|get,
     *  audio|hist[|add|f|dB|Q / cut|f|0-1 / del|f / clear] on the active
     *  profile, audio|prof|new|name[|copy] / use|id / ren|id|name /
     *  note|id|text / del|id (profiles per mic/room, kept on this PC in
     *  QSettings "audiolab/profiles"), audio|advice|f|Q|count.
     *  hist, prof and curve answer "LIVE|audio|hist|{active, profiles, hist, curves}";
     *  audio|curve|add|{name, sp} / del|id (RTA curves of the active profile),
     *  audio|ring[|set|json] (ring-out assistant state shared by every page),
     *  audio|gen[|set|json] (pink noise / tone generator state, any page can ask it to stop) */
    QString audioCommand(const QStringList &args);

    /** Interval / countdown timer: @a secs to go, optional work light */
    QString intervalCommand(const QStringList &args);
    /** Seconds left (negative: overtime), or INT_MIN when not running */
    int intervalLeft() const;

private:
    QJsonObject rehearsalData() const;
    void setRehearsalData(const QJsonObject &data);

    bool m_rehOn = false;
    quint32 m_rehList = 0xFFFFFFFF;
    qint64 m_rehRunStart = 0;
    int m_rehIndex = -1;
    qint64 m_rehCueStart = 0;
    int m_rehAdvanced = 0;

    // show log
    quint32 m_showList = 0xFFFFFFFF;
    int m_showIndex = -1;
    qint64 m_showStartMs = -1;     //! engine clock of the first cue
    int m_showSlot = -1;           //! index in the stored list of this list
    QJsonObject m_show;

    // interval timer
    qint64 m_intEndMs = 0;         //! epoch ms; 0 = not running
    int m_intTotal = 0;
    bool m_intLight = false;
    bool m_intPrevWorkLight = false;
    qint64 m_intStartMs = 0;       //! epoch ms

    // sneak: the phone's own looks fade back to the show instead of snapping
    QMap<QPair<quint32, quint32>, uchar> m_sneakFrom;
    qint64 m_sneakStart = 0;
    int m_sneakMs = 0;

    // gentle panic: grand master fades to black, then blackout
    QTimer *m_panicTimer = nullptr;
    int m_panicFromGm = 255;
    qint64 m_panicStart = 0;
    int m_panicMs = 0;
    void stopPanic(bool toBlack);

    // "Começar peça": work light fades out, a wait, then cue 1
    QTimer *m_startTimer = nullptr;
    qint64 m_startGoAt = 0;        //! engine clock of the GO; 0 = not counting
    quint32 m_startList = 0xFFFFFFFF;

    // pre-show look (audience coming in): a colour on the lights of the play,
    // switched on by hand, off by hand / by "Começar peça" / by a GO
    QMap<QPair<quint32, quint32>, uchar> m_preValues;
    QString m_preColor = "#1a3cff";
    int m_preLevel = 100;
    bool m_preTarget = false;       //! on (fading in / on) or off (fading out / off)
    double m_preFrom = 0;           //! alpha when the last change started
    qint64 m_preT0 = 0;
    int m_preFadeMs = 0;
    double preshowAlpha(qint64 now) const;
    void setPreshow(bool on, const QString &color, int level, int fadeMs);
public:
    QString preshowMessage();
    /** Scene pads (Dança, Calmo, Onda, Tudo preto...): one tap, all the lights
     *  of the play; the recipes can be changed and are kept in the project */
    QString padCommand(const QStringList &args);
    QString padsMessage() const;
private:
    QString m_audioFrame;           //! last Audio Lab frame (JSON), shared with every page
    qint64 m_audioAt = 0;           //! when it came (ms), 0 = nobody is measuring
    QString m_audioRing;            //! ring-out assistant state (JSON), shared by every page
    QString m_audioGen;             //! test signal generator state (JSON), shared by every page
    QString m_pad;                  //! active pad id, empty = none
    QSet<quint32> m_padTargets;     //! lights a pad rules (dimmers too, not merged)
    QSet<quint32> m_padOverride;    //! copy for the MasterTimer thread
    QList<const Fixture *> orderedFixtures() const;   //! left to right on the stage plot

private:
    QString cueCommand(const QString &cmd, const QStringList &args);
    QString cuesMessage(quint32 fid) const;
    QString cueStateMessage() const;
    QString cueInfoMessage(quint32 fid, int index) const;
    void reloadCues();

    quint32 m_cueChaser;
    QVector<quint32> m_cueFunctions;            //! guarded by m_mutex
    quint32 m_cueFunctionRunning = 0xFFFFFFFF;  //! main thread only
    TheatreCueEngine m_cueEngine;      //! guarded by m_mutex
    QSet<QPair<quint32, quint32> > m_lastCueKeys;
    qint64 m_lastGoMs = -100000;   //! double GO protection
    bool m_workLight = false;      //! safety: everything full white
    bool m_workLightActive = false;   //! copy for the MasterTimer thread
    QElapsedTimer m_cueClock;
    QString fixturesMessage() const;
    QString looksMessage() const;
    /** What is on stage now: every patched fixture channel as it leaves the
     *  universes (show, Virtual Console, Simple Desk, Live), before the grand master */
    QMap<QPair<quint32, quint32>, uchar> stageValues() const;
    void applyLevel(const Fixture *fxi, uchar level, QMap<QPair<quint32, quint32>, uchar> &values) const;
    QString fixtureChannelsMessage(quint32 fxi) const;
    QString chaserStep(quint32 fid, bool forward);

private:
    Doc *m_doc;

    bool m_strobe;
    uchar m_strobeSpeed;
    bool m_blinder;
    /** Live colour per fixture: pressing a colour sets it on the current
     *  selection only, so groups can show different colours */
    QMap<quint32, QColor> m_colors;
    QMap<quint32, uchar> m_levels;   ///< per fixture intensity set from the Lights tab

public:
    /** Per fixture effects of the Lights tab */
    enum FxEffect { FxNone = 0, FxStrobe, FxBreathe, FxRainbow, FxCandle, FxFire, FxLightning, FxPolice, FxColorJump, FxColorWave, FxEffectCount };
    /** A fixture of the Lights tab as the MasterTimer thread animates it */
    struct FxLook
    {
        QColor color;             ///< invalid = no colour set (white for dimmer-less)
        int level = -1;           ///< -1 = not set
        int effect = FxNone;
        int speed = 128;
        int index = 0;            ///< position among the fixtures with the same effect
        int count = 1;
        QColor fromColor;         ///< transition start
        int fromLevel = -1;
        qint64 fadeStart = 0;
        int fadeMs = 0;
        double beatHz = 0.0;      ///< > 0: strobe/breathe/rainbow/police follow the BPM
    };
    /** Values of one fixture at @a seconds (effects and transitions) */
    static void fxLookValues(const Fixture *fxi, const FxLook &look, double seconds,
                             QMap<QPair<quint32, quint32>, uchar> &values);
    /** Dimmer or scaled colour for @a level, the colour itself if @a hasColor */
    static void applyLook(const Fixture *fxi, const QColor &color, bool hasColor, int level,
                          QMap<QPair<quint32, quint32>, uchar> &values);

private:
    QMap<quint32, QPair<int, int> > m_effects;   ///< fixture -> effect, speed
    QMap<quint32, FxLook> m_fades;              ///< transitions in progress
    QSharedPointer<LiveCommandLine> m_cmdline;  ///< console style command line

    /* emergency: every fixture full white, above everything else */
    /* "all fixtures" fader: -1 = not used (the show controls the levels) */
    int m_allLevel = -1;
    bool m_fxSync = false;
    int m_heldCount = 0;
    ScriptDesignJob *m_designJob = nullptr;
    ShowSync *m_sync = nullptr;     // a Show following the music of the sound PC (/player)   // "script to lights" with Claude    // fixtures the phone holds right now  // per fixture effects follow the BPM (TAP)
    bool m_emergency = false;
    uchar m_preEmergencyGm = 255;
    bool m_preEmergencyBlackout = false;

    /* executors (playback faders of the Live page). The layout is project
       data ("live.exec"); this is what runs now, per "page:slot" */
    struct Executor
    {
        QString type;            ///< "function", "memory", "cuelist"
        quint32 ref = 0;         ///< function id, memory index or cue list id
        int level = 0;           ///< fader 0..255
        bool flash = false;
        int overrideId = -1;     ///< function intensity override
    };
    QMap<QString, Executor> m_executors;
    QString executorStateMessage() const;
    void setExecutorLevel(const QString &key, Executor &ex, int level);
    /** memory executors: colour and level per fixture, under the Live programmer */
    void executorValues(QMap<QPair<quint32, quint32>, uchar> &values) const;
    int m_fxFadeMs = 0;                          ///< transition time of the Lights tab
    QElapsedTimer m_fxClock;
    QSet<quint32> m_highlight;

    /** Fixtures the next effect goes to (empty = all). Each effect keeps
     *  the selection it was started with, so different groups can run
     *  different colours / movements at the same time */
    QSet<quint32> m_selection;
    QSet<quint32> m_strobeTargets, m_blinderTargets;
    QSet<quint32> m_posTargets, m_moveTargets, m_dimTargets;

    QString m_position;          //! empty = pan/tilt left to the show
    QPointF m_positionPoint;
    int m_moveMode;
    double m_moveSize;           //! 0-1
    int m_moveSpeed;             //! 0-255
    bool m_moveSpread;           //! fan the movement phase across fixtures
    int m_dimFxMode;
    int m_dimFxSpeed;            //! 0-255, used when not synced to the BPM
    bool m_dimFxBpm;
    QMap<QPair<quint32, quint32>, uchar> m_testChannels;

    /** Protects m_values and m_dirty (main thread vs MasterTimer thread) */
    mutable QMutex m_mutex;
    QMap<QPair<quint32, quint32>, uchar> m_values;
    QSet<QPair<quint32, quint32> > m_ownedKeys;   //! channels written at the last rebuild
    bool m_dirty;
    QList<QPair<quint32, quint32> > m_softStrobeKeys;
    uchar m_softStrobeSpeed;
    QElapsedTimer m_softStrobeClock;
    /** Snapshot of the effect settings, read by the MasterTimer thread */
    struct DynParams
    {
        int move = MoveNone;
        double size = 0.5;
        double moveHz = 0.2;
        bool spread = false;
        bool fan = false;
        QPointF center = QPointF(0.5, 0.5);
        int dimFx = DimFxNone;
        double beatsPerSecond = 2.0;
        QMap<quint32, QColor> colors;   //! missing = full white for dimmer-less fixtures
        QSet<quint32> moveTargets;   //! empty = all
        QSet<quint32> dimTargets;    //! empty = all
        QSet<quint32> dimBlocked;    //! under strobe/blinder: no dimmer effect
        bool dimBlockAll = false;
        QMap<quint32, FxLook> looks;   //! Lights tab effects and transitions
        QList<quint32> order;          //! fixtures left to right on the stage plot
    } m_dyn;
    bool m_dynamic;              //! a movement or dimmer effect is running
    QElapsedTimer m_dynamicClock;
    QMap<quint32, QSharedPointer<GenericFader> > m_faders;
};

#endif
