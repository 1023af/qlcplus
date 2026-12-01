/*
  Q Light Controller Plus
  musicreactiveconfig.h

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

#ifndef MUSICREACTIVECONFIG_H
#define MUSICREACTIVECONFIG_H

#include <QString>
#include <QList>

class QXmlStreamReader;
class QXmlStreamWriter;

/** @addtogroup engine Engine
 * @{
 */

#define KXMLQLCMusicReactive QStringLiteral("MusicReactive")

/**
 * Project-level settings of the Music Reactive engine: which audio source
 * to listen to, the analyzer tuning and the list of rules that link the
 * music (bass/mid/treble/beat) to functions. Saved in the workspace file.
 */
class MusicReactiveConfig
{
public:
    /** Kind of audio source */
    enum SourceKind
    {
        InputDevice = 0,   ///< microphone, line-in, or a PulseAudio/PipeWire ".monitor"
        SystemLoopback     ///< what the computer is playing (WASAPI loopback on Windows)
    };

    /** What a rule listens to */
    enum Trigger
    {
        Bass = 0,
        Mid,
        Treble,
        Beat,
        Volume
    };

    /** What a rule does */
    enum Action
    {
        Flash = 0,      ///< start the function on every hit, stop it after holdMs
        Toggle,         ///< start/stop the function on every hit
        Intensity       ///< keep the function running, intensity follows the level
    };

    struct Rule
    {
        bool enabled = true;
        Trigger trigger = Bass;
        Action action = Flash;
        quint32 functionId = 0xFFFFFFFF;
        int holdMs = 150;               ///< Flash duration
        double minIntensity = 0.0;      ///< Intensity mapping [0..1]
        double maxIntensity = 1.0;

        bool operator==(const Rule &o) const
        {
            return enabled == o.enabled && trigger == o.trigger && action == o.action &&
                   functionId == o.functionId && holdMs == o.holdMs &&
                   qFuzzyCompare(1.0 + minIntensity, 1.0 + o.minIntensity) &&
                   qFuzzyCompare(1.0 + maxIntensity, 1.0 + o.maxIntensity);
        }
    };

public:
    MusicReactiveConfig();

    void reset();

    /** Selected source. An empty device id means "system default". */
    SourceKind sourceKind = InputDevice;
    QString deviceId;
    QString deviceName;

    double sensitivity = 1.0;       ///< 0.1 .. 10
    bool autoGain = true;
    double onsetThreshold = 1.6;    ///< hit threshold ratio
    bool syncTempo = false;         ///< drive the QLC+ beat/BPM from the detected tempo

    QList<Rule> rules;

    bool isDefault() const;

    static QString triggerToString(Trigger t);
    static Trigger stringToTrigger(const QString &s);
    static QString actionToString(Action a);
    static Action stringToAction(const QString &s);

    bool loadXML(QXmlStreamReader &root);
    bool saveXML(QXmlStreamWriter *doc) const;
};

/** @} */

#endif // MUSICREACTIVECONFIG_H
