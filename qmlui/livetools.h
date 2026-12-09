/*
  Q Light Controller Plus
  livetools.h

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

#ifndef LIVETOOLS_H
#define LIVETOOLS_H

#include <QObject>
#include <QPointer>
#include <QJsonArray>
#include <QJsonObject>
#include <QVariant>
#include <QTimer>

#include "sceneassistant.h"

class QNetworkAccessManager;
class QNetworkReply;
class ScriptDesignJob;
class Doc;

/**
 * QML front end of the Music Reactive engine and of the Scene Assistant
 * (QLC+ 5). Both engines live in the engine library and are shared with
 * the QLC+ 4 windows: the project settings and the API key are the same.
 */
class LiveTools final : public QObject
{
    Q_OBJECT

    /* Music Reactive */
    Q_PROPERTY(bool musicAvailable READ musicAvailable CONSTANT)
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(QString musicStatus READ musicStatus NOTIFY musicStatusChanged)
    Q_PROPERTY(QVariantList levels READ levels NOTIFY snapshotChanged)
    Q_PROPERTY(QVariantList hits READ hits NOTIFY snapshotChanged)
    Q_PROPERTY(int bpm READ bpm NOTIFY snapshotChanged)
    Q_PROPERTY(bool beat READ beat NOTIFY snapshotChanged)
    Q_PROPERTY(double sensitivity READ sensitivity WRITE setSensitivity NOTIFY settingsChanged)
    Q_PROPERTY(bool autoGain READ autoGain WRITE setAutoGain NOTIFY settingsChanged)
    Q_PROPERTY(double threshold READ threshold WRITE setThreshold NOTIFY settingsChanged)
    Q_PROPERTY(bool syncTempo READ syncTempo WRITE setSyncTempo NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList devices READ devices NOTIFY devicesChanged)
    Q_PROPERTY(int deviceIndex READ deviceIndex NOTIFY deviceIndexChanged)
    Q_PROPERTY(bool receivingAudio READ receivingAudio NOTIFY signalChanged)
    Q_PROPERTY(QString diagnostics READ diagnostics NOTIFY signalChanged)
    Q_PROPERTY(QVariantList rules READ rules NOTIFY rulesChanged)

    /* Scene Assistant */
    Q_PROPERTY(int assistantEngine READ assistantEngine WRITE setAssistantEngine NOTIFY assistantChanged)
    Q_PROPERTY(bool claudeConfigured READ claudeConfigured NOTIFY assistantChanged)
    Q_PROPERTY(QString claudeModel READ claudeModel NOTIFY assistantChanged)
    Q_PROPERTY(bool assistantBusy READ assistantBusy NOTIFY assistantChanged)
    Q_PROPERTY(QString assistantNotes READ assistantNotes NOTIFY proposalChanged)
    Q_PROPERTY(QVariantList proposal READ proposal NOTIFY proposalChanged)
    Q_PROPERTY(bool canCreate READ canCreate NOTIFY proposalChanged)

    /* Script to lights (Guião -> Luzes) */
    Q_PROPERTY(QVariantList designScenes READ designScenes NOTIFY designChanged)
    Q_PROPERTY(QString designStatus READ designStatus NOTIFY designChanged)
    Q_PROPERTY(bool designBusy READ designBusy NOTIFY designChanged)
    Q_PROPERTY(QString designTitle READ designTitle WRITE setDesignTitle NOTIFY designChanged)
    Q_PROPERTY(bool scriptAvailable READ scriptAvailable NOTIFY designChanged)
    /* [{name}] one per zone (1 to 4) and [{id, name, zone}] per fixture (-1 = out of the play) */
    Q_PROPERTY(QVariantList designZones READ designZones NOTIFY designChanged)
    Q_PROPERTY(QVariantList designFixtures READ designFixtures NOTIFY designChanged)

public:
    explicit LiveTools(Doc *doc, QObject *parent = nullptr);
    ~LiveTools() override;

    /*********************************************************************
     * Music Reactive
     *********************************************************************/
    bool musicAvailable() const;
    bool running() const;
    QString musicStatus() const { return m_musicStatus; }
    QVariantList levels() const;
    QVariantList hits() const;
    int bpm() const;
    bool beat() const;

    double sensitivity() const;
    void setSensitivity(double value);
    bool autoGain() const;
    void setAutoGain(bool enable);
    double threshold() const;
    void setThreshold(double value);
    bool syncTempo() const;
    void setSyncTempo(bool enable);

    /** [{ mLabel, mValue }] for a CustomComboBox */
    QVariantList devices() const;
    int deviceIndex() const { return m_deviceIndex; }
    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void selectDevice(int index);

    Q_INVOKABLE void toggleListening();

    /** True when the audio source is sending samples */
    bool receivingAudio() const;
    QString diagnostics() const;

    /** Fire the function of rule @a index for a moment, to check the lights
     *  without music */
    Q_INVOKABLE void testRule(int index);

    /** [{ enabled, trigger, action, functionId, functionName, holdMs, minIntensity, maxIntensity }]
     *  intensities in percent */
    QVariantList rules() const;
    Q_INVOKABLE void addRule();
    Q_INVOKABLE void removeRule(int index);
    Q_INVOKABLE void setRuleValue(int index, const QString &key, const QVariant &value);

    /** All the project functions as [{ mLabel, mValue }], first entry "none" (-1) */
    Q_INVOKABLE QVariantList functionList() const;

    /*********************************************************************
     * Scene Assistant
     *********************************************************************/
    int assistantEngine() const;
    void setAssistantEngine(int engine);
    bool claudeConfigured() const;
    QString claudeModel() const;
    bool assistantBusy() const { return !m_reply.isNull(); }
    QString assistantNotes() const { return m_notes; }
    QVariantList proposal() const;
    bool canCreate() const { return !m_plan.isEmpty(); }

    /** Store the Anthropic API key (empty keeps the current one) and the model */
    Q_INVOKABLE void setClaudeSettings(const QString &apiKey, const QString &model);
    Q_INVOKABLE void removeClaudeKey();
    Q_INVOKABLE void generate(const QString &text);
    Q_INVOKABLE void createProposal();

    /*********************************************************************
     * Script to lights (shares the script and the scenes with the Live page)
     *********************************************************************/
    QVariantList designScenes() const;
    QString designStatus() const { return m_designStatus; }
    bool designBusy() const;
    QString designTitle() const;
    void setDesignTitle(const QString &title);
    bool scriptAvailable() const;

    /** Scenes from @a text (a prompt or a script; empty = the script of the
     *  Live page), with the local rules or with Claude */
    Q_INVOKABLE void designFromText(const QString &text, bool ai);
    /** key: effect (index), level (0-100), fade (seconds), title */
    Q_INVOKABLE void setDesignValue(int index, const QString &key, const QVariant &value);
    Q_INVOKABLE void removeDesignScene(int index);
    /** Move a cue up (-1) or down (+1) */
    Q_INVOKABLE void moveDesignScene(int index, int delta);
    /** A copy of the cue right after it */
    Q_INVOKABLE void duplicateDesignScene(int index);
    /** A new cue after @a index (-1 = at the start), with that cue's look */
    Q_INVOKABLE void insertDesignScene(int index);
    /** What the stage shows now becomes the look of the cue */
    Q_INVOKABLE void captureDesignScene(int index);

    QVariantList designZones() const;
    QVariantList designFixtures() const;
    Q_INVOKABLE void setDesignZoneCount(int count);
    Q_INVOKABLE void setDesignZoneName(int zone, const QString &name);
    /** @a zone 0..3, -1 = the play leaves this fixture alone */
    Q_INVOKABLE void setDesignFixtureZone(quint32 fixtureId, int zone);
    Q_INVOKABLE void clearDesign();
    /** The scenes as QLC+ functions + a cue list in the folder Guião/<title> */
    Q_INVOKABLE void createDesignFunctions();
    /** Printable cue sheet of the play (HTML next to the project, opened in the browser) */
    Q_INVOKABLE void printCueSheet();
    Q_INVOKABLE QVariantList designEffects() const;
    Q_INVOKABLE void reloadDesign();

signals:
    void runningChanged();
    void musicStatusChanged();
    void snapshotChanged();
    void settingsChanged();
    void devicesChanged();
    void deviceIndexChanged();
    void signalChanged();
    void rulesChanged();
    void assistantChanged();
    void proposalChanged();
    void designChanged();

private slots:
    void slotDocReloaded();
    void slotReplyFinished();
    void slotMusicError(const QString &message);
    void slotDesignFinished();

private:
    void setMusicStatus(const QString &status);
    void applySettings();
    void showPlan(const ScenePlan &plan);
    QJsonObject savedScript() const;
    void saveDesign();
    /** The saved script with its zones written out (the old every-other-fixture
     *  rule turned into two zones), ready to be changed */
    QJsonObject scriptWithZones() const;
    void saveScript(const QJsonObject &script);

private:
    Doc *m_doc;
    QString m_musicStatus;
    QTimer *m_signalTimer;
    bool m_lastSignal = false;
    QVariantList m_devices;
    QList<QVariantMap> m_deviceInfo;
    int m_deviceIndex;

    SceneAssistant m_assistant;
    ScenePlan m_plan;
    QString m_notes;
    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;

    QJsonArray m_design;
    QString m_designTitle;
    QString m_designStatus;
    ScriptDesignJob *m_designJob = nullptr;
};

#endif // LIVETOOLS_H
