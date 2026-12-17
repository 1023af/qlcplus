/*
  Q Light Controller Plus
  livetools.cpp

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

#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QSettings>
#include <QDesktopServices>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QDir>
#include <QFile>
#include <QUrl>
#include <QDebug>
#include <algorithm>
#include <cmath>

#include "livetools.h"
#include "scriptlighting.h"
#include "webaccesslive.h"
#include <QJsonDocument>
#include "function.h"
#include "doc.h"
#include "fixture.h"

#ifdef QLC_MUSIC_REACTIVE
#include "musicreactive.h"
#endif

// shared with the QLC+ 4 Scene Assistant dialog
#define SETTINGS_API_KEY  "sceneassistant/apikey"
#define SETTINGS_MODEL    "sceneassistant/model"
#define SETTINGS_ENGINE   "sceneassistant/engine"

#define ENGINE_LOCAL  0
#define ENGINE_CLAUDE 1

LiveTools::LiveTools(Doc *doc, QObject *parent)
    : QObject(parent)
    , m_doc(doc)
    , m_signalTimer(new QTimer(this))
    , m_deviceIndex(-1)
    , m_assistant(doc)
    , m_network(nullptr)
{
    Q_ASSERT(m_doc != nullptr);
    connect(m_doc, &Doc::loaded, this, &LiveTools::slotDocReloaded);
    connect(m_doc, &Doc::cleared, this, &LiveTools::slotDocReloaded);

    // tell the UI when the source stops/starts sending audio
    m_signalTimer->setInterval(400);
    connect(m_signalTimer, &QTimer::timeout, this, [this]()
    {
        m_lastSignal = receivingAudio();
        emit signalChanged();   // also refreshes the diagnostics line
    });

#ifdef QLC_MUSIC_REACTIVE
    MusicReactive *mr = m_doc->musicReactive();
    connect(mr, &MusicReactive::snapshotUpdated, this, &LiveTools::snapshotChanged);
    connect(mr, &MusicReactive::runningChanged, this, [this](bool on)
    {
        if (on)
            m_signalTimer->start();
        else
            m_signalTimer->stop();
        m_lastSignal = false;
        emit signalChanged();

        if (on)
        {
            const int i = m_deviceIndex;
            setMusicStatus(tr("Listening to: %1").arg(
                i >= 0 && i < m_deviceInfo.count() ? m_deviceInfo.at(i).value("name").toString() : QString()));
        }
        else if (m_musicStatus.startsWith(tr("Listening to")))
        {
            setMusicStatus(QString());
        }
        emit runningChanged();
        emit snapshotChanged();
    });
    connect(mr, &MusicReactive::errorOccurred, this, &LiveTools::slotMusicError);
#endif
}

LiveTools::~LiveTools()
{
    if (m_reply)
        m_reply->abort();
}

void LiveTools::slotDocReloaded()
{
    reloadDesign();
    refreshDevices();
    emit settingsChanged();
    emit rulesChanged();
    m_plan = ScenePlan();
    m_notes.clear();
    emit proposalChanged();
}

void LiveTools::setMusicStatus(const QString &status)
{
    if (status == m_musicStatus)
        return;
    m_musicStatus = status;
    emit musicStatusChanged();
}

void LiveTools::slotMusicError(const QString &message)
{
    setMusicStatus(tr("Cannot start: %1").arg(message));
    emit runningChanged();
}

/*****************************************************************************
 * Music Reactive
 *****************************************************************************/

bool LiveTools::musicAvailable() const
{
#ifdef QLC_MUSIC_REACTIVE
    return true;
#else
    return false;
#endif
}

bool LiveTools::running() const
{
#ifdef QLC_MUSIC_REACTIVE
    return m_doc->musicReactive()->isRunning();
#else
    return false;
#endif
}

QVariantList LiveTools::levels() const
{
    QVariantList list;
#ifdef QLC_MUSIC_REACTIVE
    const MusicReactive::Snapshot &s = m_doc->musicReactive()->lastSnapshot();
    list << s.level[0] << s.level[1] << s.level[2] << s.volume;
#else
    list << 0.0 << 0.0 << 0.0 << 0.0;
#endif
    return list;
}

QVariantList LiveTools::hits() const
{
    QVariantList list;
#ifdef QLC_MUSIC_REACTIVE
    const MusicReactive::Snapshot &s = m_doc->musicReactive()->lastSnapshot();
    list << s.hit[0] << s.hit[1] << s.hit[2] << (s.hit[0] || s.hit[1] || s.hit[2]);
#else
    list << false << false << false << false;
#endif
    return list;
}

int LiveTools::bpm() const
{
#ifdef QLC_MUSIC_REACTIVE
    return int(std::lround(m_doc->musicReactive()->lastSnapshot().bpm));
#else
    return 0;
#endif
}

bool LiveTools::beat() const
{
#ifdef QLC_MUSIC_REACTIVE
    return m_doc->musicReactive()->lastSnapshot().beat;
#else
    return false;
#endif
}

void LiveTools::applySettings()
{
#ifdef QLC_MUSIC_REACTIVE
    m_doc->musicReactive()->applySettings();
#endif
    m_doc->setModified();
    emit settingsChanged();
}

double LiveTools::sensitivity() const
{
    return m_doc->musicReactiveConfig().sensitivity;
}

void LiveTools::setSensitivity(double value)
{
    value = qBound(0.1, value, 10.0);
    if (qFuzzyCompare(value, sensitivity()))
        return;
    m_doc->musicReactiveConfig().sensitivity = value;
    applySettings();
}

bool LiveTools::autoGain() const
{
    return m_doc->musicReactiveConfig().autoGain;
}

void LiveTools::setAutoGain(bool enable)
{
    if (enable == autoGain())
        return;
    m_doc->musicReactiveConfig().autoGain = enable;
    applySettings();
}

double LiveTools::threshold() const
{
    return m_doc->musicReactiveConfig().onsetThreshold;
}

void LiveTools::setThreshold(double value)
{
    value = qBound(1.0, value, 5.0);
    if (qFuzzyCompare(value, threshold()))
        return;
    m_doc->musicReactiveConfig().onsetThreshold = value;
    applySettings();
}

bool LiveTools::syncTempo() const
{
    return m_doc->musicReactiveConfig().syncTempo;
}

void LiveTools::setSyncTempo(bool enable)
{
    if (enable == syncTempo())
        return;
    m_doc->musicReactiveConfig().syncTempo = enable;
    applySettings();
}

QVariantList LiveTools::devices() const
{
    return m_devices;
}

void LiveTools::refreshDevices()
{
    m_devices.clear();
    m_deviceInfo.clear();
    m_deviceIndex = -1;

#ifdef QLC_MUSIC_REACTIVE
    const MusicReactiveConfig &cfg = m_doc->musicReactiveConfig();
    const QList<AudioReactiveCapture::Device> list = AudioReactiveCapture::availableDevices();
    for (int i = 0; i < list.count(); i++)
    {
        const AudioReactiveCapture::Device &d = list.at(i);
        const bool loopback = d.kind == AudioReactiveCapture::Loopback;
        m_deviceInfo.append(QVariantMap{ { "id", d.id }, { "name", d.name }, { "loopback", loopback } });
        m_devices.append(QVariantMap{ { "mLabel", d.name }, { "mValue", i } });

        if (loopback == (cfg.sourceKind == MusicReactiveConfig::SystemLoopback) && d.id == cfg.deviceId)
            m_deviceIndex = i;
    }
#endif

    emit devicesChanged();

    // nothing chosen yet: the first entry is the system sound, the most common use
    if (m_deviceIndex < 0 && !m_deviceInfo.isEmpty())
        selectDevice(0);
    else
        emit deviceIndexChanged();
}

void LiveTools::selectDevice(int index)
{
    if (index < 0 || index >= m_deviceInfo.count())
        return;

    const QVariantMap &d = m_deviceInfo.at(index);
    MusicReactiveConfig &cfg = m_doc->musicReactiveConfig();
    const MusicReactiveConfig::SourceKind kind = d.value("loopback").toBool() ?
                MusicReactiveConfig::SystemLoopback : MusicReactiveConfig::InputDevice;

    if (cfg.sourceKind != kind || cfg.deviceId != d.value("id").toString())
    {
        cfg.sourceKind = kind;
        cfg.deviceId = d.value("id").toString();
        cfg.deviceName = d.value("name").toString();
        m_doc->setModified();
    }
    if (m_deviceIndex == index)
        return;
    m_deviceIndex = index;
    emit deviceIndexChanged();
}

void LiveTools::toggleListening()
{
#ifdef QLC_MUSIC_REACTIVE
    MusicReactive *mr = m_doc->musicReactive();
    qDebug() << "[MusicReactive] button pressed, running" << mr->isRunning();
    if (mr->isRunning())
    {
        mr->stop();
        return;
    }
    if (m_deviceInfo.isEmpty())
        refreshDevices();
    setMusicStatus(QString());
    if (!mr->start() && m_musicStatus.isEmpty())
        setMusicStatus(tr("Cannot start: %1").arg(mr->errorString()));
    emit runningChanged();
#else
    setMusicStatus(tr("Music Reactive needs Qt 6"));
#endif
}

bool LiveTools::receivingAudio() const
{
#ifdef QLC_MUSIC_REACTIVE
    return m_doc->musicReactive()->isRunning() && m_doc->musicReactive()->receivingAudio();
#else
    return false;
#endif
}

QString LiveTools::diagnostics() const
{
#ifdef QLC_MUSIC_REACTIVE
    return m_doc->musicReactive()->diagnostics();
#else
    return QString();
#endif
}

void LiveTools::testRule(int index)
{
    const QList<MusicReactiveConfig::Rule> &rules = m_doc->musicReactiveConfig().rules;
    if (index < 0 || index >= rules.count())
        return;

    const quint32 id = rules.at(index).functionId;
    Function *func = m_doc->function(id);
    if (func == nullptr)
    {
        setMusicStatus(tr("Choose a function for this rule first"));
        return;
    }
    if (!func->stopped())
        return;

    func->start(m_doc->masterTimer(), FunctionParent::master());
    const int hold = qMax(400, rules.at(index).holdMs);
    QTimer::singleShot(hold, this, [this, id]()
    {
        Function *f = m_doc->function(id);
        if (f != nullptr && !f->stopped())
            f->stop(FunctionParent::master());
    });
}

QVariantList LiveTools::rules() const
{
    QVariantList list;
    for (const MusicReactiveConfig::Rule &r : m_doc->musicReactiveConfig().rules)
    {
        Function *func = m_doc->function(r.functionId);
        list.append(QVariantMap{
            { "enabled", r.enabled },
            { "trigger", int(r.trigger) },
            { "action", int(r.action) },
            { "functionId", func ? int(r.functionId) : -1 },
            { "functionName", func ? func->name() : QString() },
            { "holdMs", r.holdMs },
            { "minIntensity", int(std::lround(r.minIntensity * 100)) },
            { "maxIntensity", int(std::lround(r.maxIntensity * 100)) } });
    }
    return list;
}

void LiveTools::addRule()
{
    m_doc->musicReactiveConfig().rules.append(MusicReactiveConfig::Rule());
    m_doc->setModified();
    emit rulesChanged();
}

void LiveTools::removeRule(int index)
{
    QList<MusicReactiveConfig::Rule> &rules = m_doc->musicReactiveConfig().rules;
    if (index < 0 || index >= rules.count())
        return;
#ifdef QLC_MUSIC_REACTIVE
    // a function no longer driven by a rule must not stay started/overridden
    m_doc->musicReactive()->releaseAll();
#endif
    rules.removeAt(index);
    m_doc->setModified();
    emit rulesChanged();
}

void LiveTools::setRuleValue(int index, const QString &key, const QVariant &value)
{
    QList<MusicReactiveConfig::Rule> &rules = m_doc->musicReactiveConfig().rules;
    if (index < 0 || index >= rules.count())
        return;

    MusicReactiveConfig::Rule r = rules.at(index);
    if (key == "enabled")
        r.enabled = value.toBool();
    else if (key == "trigger")
        r.trigger = MusicReactiveConfig::Trigger(qBound(0, value.toInt(), int(MusicReactiveConfig::Volume)));
    else if (key == "action")
        r.action = MusicReactiveConfig::Action(qBound(0, value.toInt(), int(MusicReactiveConfig::Intensity)));
    else if (key == "functionId")
        r.functionId = value.toInt() < 0 ? Function::invalidId() : quint32(value.toInt());
    else if (key == "holdMs")
        r.holdMs = qBound(10, value.toInt(), 60000);
    else if (key == "minIntensity")
        r.minIntensity = qBound(0, value.toInt(), 100) / 100.0;
    else if (key == "maxIntensity")
        r.maxIntensity = qBound(0, value.toInt(), 100) / 100.0;
    else
        return;

    if (r == rules.at(index))
        return;

#ifdef QLC_MUSIC_REACTIVE
    // the old function, trigger or action must not keep its state
    m_doc->musicReactive()->releaseAll();
#endif
    rules[index] = r;
    m_doc->setModified();
    emit rulesChanged();
}

QVariantList LiveTools::functionList() const
{
    QList<Function *> funcs = m_doc->functions();
    std::sort(funcs.begin(), funcs.end(), [](const Function *a, const Function *b)
    {
        return a->name().compare(b->name(), Qt::CaseInsensitive) < 0;
    });

    QVariantList list;
    list.append(QVariantMap{ { "mLabel", tr("Choose function...") }, { "mValue", -1 } });
    for (Function *f : std::as_const(funcs))
    {
        if (f->isVisible() == false)
            continue;
        list.append(QVariantMap{
            { "mLabel", QString("%1 (%2)").arg(f->name(), Function::typeToString(f->type())) },
            { "mValue", int(f->id()) } });
    }
    return list;
}

/*****************************************************************************
 * Scene Assistant
 *****************************************************************************/

int LiveTools::assistantEngine() const
{
    return QSettings().value(SETTINGS_ENGINE, ENGINE_LOCAL).toInt() == ENGINE_CLAUDE ? ENGINE_CLAUDE : ENGINE_LOCAL;
}

void LiveTools::setAssistantEngine(int engine)
{
    if (engine == assistantEngine())
        return;
    QSettings().setValue(SETTINGS_ENGINE, engine == ENGINE_CLAUDE ? ENGINE_CLAUDE : ENGINE_LOCAL);
    emit assistantChanged();
}

bool LiveTools::claudeConfigured() const
{
    return !QSettings().value(SETTINGS_API_KEY).toString().isEmpty();
}

QString LiveTools::claudeModel() const
{
    return QSettings().value(SETTINGS_MODEL, ClaudeSceneBackend::defaultModel()).toString();
}

void LiveTools::setClaudeSettings(const QString &apiKey, const QString &model)
{
    QSettings settings;
    // an empty key keeps the one already stored (see removeClaudeKey)
    if (!apiKey.trimmed().isEmpty())
        settings.setValue(SETTINGS_API_KEY, apiKey.trimmed());
    if (!model.trimmed().isEmpty())
        settings.setValue(SETTINGS_MODEL, model.trimmed());
    emit assistantChanged();
}

void LiveTools::removeClaudeKey()
{
    QSettings().remove(SETTINGS_API_KEY);
    emit assistantChanged();
}

QVariantList LiveTools::proposal() const
{
    QVariantList list;
    for (const ProposedFunction &f : m_plan.functions)
    {
        QString kind;
        switch (f.kind)
        {
            case ProposedFunction::SceneKind:      kind = "scene"; break;
            case ProposedFunction::ChaserKind:     kind = "chaser"; break;
            case ProposedFunction::EFXKind:        kind = "efx"; break;
            case ProposedFunction::CollectionKind: kind = "collection"; break;
        }
        list.append(QVariantMap{ { "name", f.name }, { "description", f.description }, { "kind", kind } });
    }
    return list;
}

void LiveTools::showPlan(const ScenePlan &plan)
{
    m_plan = plan;
    QStringList notes = plan.notes;
    notes.removeDuplicates();
    if (plan.isEmpty())
        notes.prepend(tr("Nothing to create: try naming colours, fixture types or groups."));
    m_notes = notes.join("\n");
    emit proposalChanged();
}

void LiveTools::generate(const QString &text)
{
    const QString request = text.trimmed();
    if (request.isEmpty() || assistantBusy())
        return;

    m_plan = ScenePlan();
    if (m_doc->fixtures().isEmpty())
    {
        m_notes = tr("The project has no fixtures yet: add some fixtures first.");
        emit proposalChanged();
        return;
    }

    if (assistantEngine() == ENGINE_LOCAL)
    {
        showPlan(m_assistant.propose(request));
        return;
    }

    if (!claudeConfigured())
    {
        m_notes = tr("Set an Anthropic API key to use Claude. "
                     "Only the fixture list (names, types, capabilities) and your text are sent.");
        emit proposalChanged();
        return;
    }

    if (m_network == nullptr)
        m_network = new QNetworkAccessManager(this);

    QSettings settings;
    QNetworkRequest req{QUrl(ClaudeSceneBackend::endpoint())};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("x-api-key", settings.value(SETTINGS_API_KEY).toString().toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");
    req.setTransferTimeout(60000);

    const QByteArray body = ClaudeSceneBackend::buildRequest(m_assistant.fixtureSummary(), request, claudeModel());

    m_notes = tr("Asking Claude...");
    emit proposalChanged();
    m_reply = m_network->post(req, body);
    connect(m_reply, &QNetworkReply::finished, this, &LiveTools::slotReplyFinished);
    emit assistantChanged();
}

void LiveTools::slotReplyFinished()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (reply == nullptr)
        return;

    const QByteArray body = reply->readAll();
    const bool networkError = reply->error() != QNetworkReply::NoError && body.isEmpty();
    const QString networkMessage = reply->errorString();
    reply->deleteLater();
    m_reply.clear();
    emit assistantChanged();

    if (networkError)
    {
        m_notes = tr("Claude is not reachable: %1. You can use the local engine.").arg(networkMessage);
        emit proposalChanged();
        return;
    }

    QString error;
    const QJsonObject looks = ClaudeSceneBackend::parseResponse(body, &error);
    const QList<LookIntent> intents = looks.isEmpty() ? QList<LookIntent>()
                                                      : m_assistant.intentsFromJson(looks, &error);
    if (intents.isEmpty())
    {
        m_notes = tr("Claude error: %1").arg(error);
        emit proposalChanged();
        return;
    }
    showPlan(m_assistant.plan(intents));
}

void LiveTools::createProposal()
{
    if (m_plan.isEmpty())
        return;

    const QList<quint32> created = m_plan.apply(m_doc);
    m_doc->setModified();
    m_plan = ScenePlan();
    m_notes = tr("%n function(s) created in the Function Manager (not started).", "", int(created.count()));
    emit proposalChanged();
}

/*********************************************************************
 * Script to lights
 *********************************************************************/

namespace
{
const QStringList &designEffectNames()
{
    static const QStringList names = {
        QString::fromUtf8("Sem efeito"), QString::fromUtf8("Strobe"), QString::fromUtf8("Respirar"), QString::fromUtf8("Arco-íris"),
        QString::fromUtf8("Vela"), QString::fromUtf8("Fogo"), QString::fromUtf8("Relâmpago"), QString::fromUtf8("Polícia"),
        QString::fromUtf8("Saltar cores"), QString::fromUtf8("Onda de cor") };
    return names;
}
}

QJsonObject LiveTools::savedScript() const
{
    return QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
}

void LiveTools::saveDesign()
{
    // the same place the Live page keeps it: both see the same scenes
    QJsonObject script = savedScript();
    script["design"] = m_design;
    script["title"] = m_designTitle;
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    m_doc->setModified();
}

void LiveTools::reloadDesign()
{
    const QJsonObject script = savedScript();
    m_design = script.value("design").toArray();
    m_designTitle = script.value("title").toString();
    emit designChanged();
}

QVariantList LiveTools::designScenes() const
{
    QVariantList list;
    for (const QJsonValue &v : m_design)
    {
        const QJsonObject o = v.toObject();
        QVariantMap m;
        m["title"] = o.value("title").toString();
        m["reason"] = o.value("reason").toString();
        m["tech"] = o.value("tech").toString();
        m["color"] = "#" + o.value("color").toString();
        m["alt"] = "#" + o.value("alt").toString(o.value("color").toString());
        QVariantList colors;
        for (const QString &key : WebAccessLive::designZoneKeys())
            colors << QString("#" + o.value(key).toString(o.value("color").toString()));
        m["colors"] = colors;
        m["speed"] = qRound(o.value("speed").toInt(128) / 2.55);
        m["level"] = qRound(o.value("level").toInt(255) / 2.55);
        m["effect"] = o.value("effect").toInt();
        m["fade"] = o.value("fade").toInt(2000) / 1000.0;
        m["cascade"] = o.value("cascade").toDouble();
        m["line"] = o.value("line").toInt(-1);
        list << m;
    }
    return list;
}

bool LiveTools::designBusy() const
{
    return m_designJob != nullptr && m_designJob->busy();
}

QString LiveTools::designTitle() const
{
    return m_designTitle;
}

void LiveTools::setDesignTitle(const QString &title)
{
    QString t = title.simplified().left(40);
    t.replace('/', '-').replace('|', '-');
    if (t == m_designTitle)
        return;
    m_designTitle = t;
    saveDesign();
    emit designChanged();
}

bool LiveTools::scriptAvailable() const
{
    return !savedScript().value("text").toString().trimmed().isEmpty();
}

QVariantList LiveTools::designEffects() const
{
    QVariantList list;
    for (int i = 0; i < designEffectNames().count(); i++)
        list << QVariantMap{ { "mLabel", designEffectNames().at(i) }, { "mValue", i } };
    return list;
}

void LiveTools::designFromText(const QString &text, bool ai)
{
    QString source = text.trimmed();
    if (source.isEmpty())
        source = savedScript().value("text").toString();
    if (source.trimmed().isEmpty())
    {
        m_designStatus = QString::fromUtf8("Escreve um prompt, ou cola o guião na aba Guião da página Live.");
        emit designChanged();
        return;
    }

    if (ai)
    {
        if (m_designJob == nullptr)
        {
            m_designJob = new ScriptDesignJob(this);
            connect(m_designJob, &ScriptDesignJob::finished, this, &LiveTools::slotDesignFinished);
        }
        QString error;
        m_designStatus = m_designJob->start(source, &error) ? QString::fromUtf8("A Claude está a ler o guião…") : error;
        emit designChanged();
        return;
    }

    const QJsonObject result = ScriptLighting::toJson(ScriptLighting::design(source),
                                                      ScriptLighting::isPrompt(source) ? "prompt" : "script");
    m_design = result.value("scenes").toArray();
    if (m_designTitle.isEmpty() && ScriptLighting::isPrompt(source))
        m_designTitle = source.simplified().left(30);
    m_designStatus = QString::fromUtf8("%1 cenas. Ajusta-as e carrega em \"Criar no QLC+\".").arg(m_design.count());
    saveDesign();
    emit designChanged();
}

void LiveTools::slotDesignFinished()
{
    const QJsonObject result = m_designJob->result();
    if (result.contains("error"))
        m_designStatus = result.value("error").toString();
    else
    {
        m_design = result.value("scenes").toArray();
        m_designStatus = QString::fromUtf8("Claude: %1 cenas. Ajusta-as e carrega em \"Criar no QLC+\".").arg(m_design.count());
        saveDesign();
    }
    emit designChanged();
}

void LiveTools::setDesignValue(int index, const QString &key, const QVariant &value)
{
    if (index < 0 || index >= m_design.count())
        return;
    QJsonObject o = m_design.at(index).toObject();
    if (key == "effect")
        o["effect"] = qBound(0, value.toInt(), int(designEffectNames().count()) - 1);
    else if (key == "level")
        o["level"] = qBound(0, qRound(value.toDouble() * 2.55), 255);
    else if (key == "fade")
        o["fade"] = qBound(0, qRound(value.toDouble() * 1000.0), 60000);
    else if (key == "title")
        o["title"] = value.toString().simplified().left(40);
    else if (key == "reason")
        o["reason"] = value.toString().simplified().left(120);
    else if (key == "tech")
        o["tech"] = value.toString().simplified().left(300);
    else if (key == "speed")
        o["speed"] = qBound(0, qRound(value.toDouble() * 2.55), 255);
    else if (key == "cascade")
    {
        const double c = qRound(qBound(-10.0, value.toDouble(), 10.0) * 10) / 10.0;
        if (qAbs(c) < 0.05)
            o.remove("cascade");
        else
            o["cascade"] = c;
    }
    else if (WebAccessLive::designZoneKeys().contains(key))
    {
        const QColor c(value.toString());
        if (!c.isValid())
            return;
        o[key] = c.name().mid(1);
    }
    else
        return;
    m_design[index] = o;
    saveDesign();
    emit designChanged();
}

void LiveTools::removeDesignScene(int index)
{
    if (index < 0 || index >= m_design.count())
        return;
    m_design.removeAt(index);
    saveDesign();
    emit designChanged();
}

void LiveTools::moveDesignScene(int index, int delta)
{
    const int to = index + delta;
    if (index < 0 || index >= m_design.count() || to < 0 || to >= m_design.count())
        return;
    const QJsonValue v = m_design.at(index);
    m_design.removeAt(index);
    m_design.insert(to, v);
    saveDesign();
    emit designChanged();
}

void LiveTools::duplicateDesignScene(int index)
{
    if (index < 0 || index >= m_design.count())
        return;
    QJsonObject o = m_design.at(index).toObject();
    o["title"] = (o.value("title").toString() + QString::fromUtf8(" (cópia)")).left(40);
    o.remove("line");
    m_design.insert(index + 1, o);
    saveDesign();
    emit designChanged();
}

void LiveTools::insertDesignScene(int index)
{
    QJsonObject o;
    if (index >= 0 && index < m_design.count())
        o = m_design.at(index).toObject();
    else
        o = QJsonObject{ { "color", "ff9900" }, { "alt", "ff0000" }, { "level", 255 }, { "effect", 0 },
                         { "speed", 128 }, { "fade", 2000 } };
    o["title"] = QString::fromUtf8("Nova cue");
    o["reason"] = QString();
    o.remove("line");
    m_design.insert(qBound(0, index + 1, int(m_design.count())), o);
    saveDesign();
    emit designChanged();
}

void LiveTools::captureDesignScene(int index)
{
    if (index < 0 || index >= m_design.count())
        return;
    QJsonObject o = m_design.at(index).toObject();
    const QJsonObject look = WebAccessLive::captureDesignLook(m_doc, savedScript());
    for (auto it = look.constBegin(); it != look.constEnd(); ++it)
        o[it.key()] = it.value();
    m_design[index] = o;
    m_designStatus = QString::fromUtf8("Cue %1 gravada com o que está no palco. Carrega em \"Criar no QLC+\" para atualizar as funções.")
                         .arg(index + 1);
    saveDesign();
    emit designChanged();
}

QJsonObject LiveTools::scriptWithZones() const
{
    QJsonObject script = savedScript();
    if (!script.value("zones").toArray().isEmpty())
        return script;
    // the old rule, every other fixture, as two zones the user can change
    QList<Fixture *> fixtures = m_doc->fixtures();
    std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    const QList<int> map = WebAccessLive::designZoneMap(fixtures, script);
    QJsonArray first, second;
    for (int k = 0; k < fixtures.count(); k++)
        if (map.at(k) == 0)
            first.append(int(fixtures.at(k)->id()));
        else if (map.at(k) == 1)
            second.append(int(fixtures.at(k)->id()));
    script["zones"] = QJsonArray{ QJsonObject{ { "name", "Zona 1" }, { "fixtures", first } },
                                  QJsonObject{ { "name", "Zona 2" }, { "fixtures", second } } };
    return script;
}

void LiveTools::saveScript(const QJsonObject &script)
{
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    m_doc->setModified();
    emit designChanged();
}

QVariantList LiveTools::designZones() const
{
    QVariantList list;
    for (const QJsonValue &z : scriptWithZones().value("zones").toArray())
    {
        list << QVariantMap{ { "name", z.toObject().value("name").toString() } };
        if (list.count() == 4)
            break;
    }
    return list;
}

QVariantList LiveTools::designFixtures() const
{
    QList<Fixture *> fixtures = m_doc->fixtures();
    std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    const QList<int> map = WebAccessLive::designZoneMap(fixtures, scriptWithZones());
    QVariantList list;
    for (int k = 0; k < fixtures.count(); k++)
        list << QVariantMap{ { "id", fixtures.at(k)->id() }, { "name", fixtures.at(k)->name() },
                             { "zone", map.at(k) } };
    return list;
}

void LiveTools::setDesignZoneCount(int count)
{
    QJsonObject script = scriptWithZones();
    QJsonArray zones = script.value("zones").toArray();
    count = qBound(1, count, 4);
    while (zones.count() < count)
        zones.append(QJsonObject{ { "name", QString("Zona %1").arg(zones.count() + 1) }, { "fixtures", QJsonArray() } });
    while (zones.count() > count)
    {
        // the fixtures of a zone that goes away go back to zone 1
        QJsonArray moved = zones.last().toObject().value("fixtures").toArray();
        zones.removeLast();
        QJsonObject z1 = zones.at(0).toObject();
        QJsonArray f1 = z1.value("fixtures").toArray();
        for (const QJsonValue &v : moved)
            f1.append(v);
        z1["fixtures"] = f1;
        zones[0] = z1;
    }
    script["zones"] = zones;
    saveScript(script);
}

void LiveTools::setDesignZoneName(int zone, const QString &name)
{
    QJsonObject script = scriptWithZones();
    QJsonArray zones = script.value("zones").toArray();
    if (zone < 0 || zone >= zones.count())
        return;
    QJsonObject z = zones.at(zone).toObject();
    z["name"] = name.simplified().left(30);
    zones[zone] = z;
    script["zones"] = zones;
    saveScript(script);
}

void LiveTools::setDesignFixtureZone(quint32 fixtureId, int zone)
{
    QJsonObject script = scriptWithZones();
    QJsonArray zones = script.value("zones").toArray();
    // out of every zone and out of "out" first
    for (int z = 0; z < zones.count(); z++)
    {
        QJsonObject o = zones.at(z).toObject();
        QJsonArray kept;
        for (const QJsonValue &v : o.value("fixtures").toArray())
            if (quint32(v.toInt(-1)) != fixtureId)
                kept.append(v);
        if (z == zone)
            kept.append(int(fixtureId));
        o["fixtures"] = kept;
        zones[z] = o;
    }
    QJsonArray out;
    for (const QJsonValue &v : script.value("out").toArray())
        if (quint32(v.toInt(-1)) != fixtureId)
            out.append(v);
    if (zone < 0)
        out.append(int(fixtureId));
    script["zones"] = zones;
    script["out"] = out;
    saveScript(script);
}

void LiveTools::clearDesign()
{
    m_design = QJsonArray();
    m_designStatus.clear();
    saveDesign();
    emit designChanged();
}

void LiveTools::printCueSheet()
{
    QString name = m_designTitle.simplified();
    name.replace('/', '-');
    if (name.isEmpty())
        name = QString::fromUtf8("Peça");
    quint32 fid = Function::invalidId();
    for (const Function *f : m_doc->functions())
        if (f->type() == Function::ChaserType && f->name() == QString::fromUtf8("🎬 ") + name)
            fid = f->id();
    if (fid == Function::invalidId())
    {
        m_designStatus = QString::fromUtf8("Primeiro carrega em Criar no QLC+: a folha sai da cue list \"🎬 %1\".").arg(name);
        emit designChanged();
        return;
    }

    QString dir = m_doc->workspacePath();
    if (dir.isEmpty() || !QDir(dir).exists())
        dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    QString fileName = name;
    fileName.remove(QRegularExpression("[\\\\:*?\"<>|]"));
    const QString path = QDir(dir).filePath(fileName + QString::fromUtf8(" - folha de cues.html"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
    {
        m_designStatus = QString::fromUtf8("Não consegui gravar a folha em %1").arg(QDir::toNativeSeparators(path));
        emit designChanged();
        return;
    }
    file.write(WebAccessLive::cueSheetHtml(m_doc, fid).toUtf8());
    file.close();
    QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    m_designStatus = QString::fromUtf8("Folha de cues gravada em %1 e aberta no browser: imprime ou guarda em PDF.")
                         .arg(QDir::toNativeSeparators(path));
    emit designChanged();
}

void LiveTools::createDesignFunctions()
{
    if (m_designTitle.isEmpty())
        m_designTitle = QString::fromUtf8("Peça");
    int created = 0;
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, m_design, m_designTitle, &created, savedScript());
    if (id == Function::invalidId())
        m_designStatus = QString::fromUtf8("Nada criado: não há cenas ou não há luzes no projeto.");
    else
        m_designStatus = QString::fromUtf8("Criadas %1 funções na pasta \"Guião/%2\" e a cue list \"🎬 %2\". "
                                             "Edita-as nas Funções, põe a cue list na Virtual Console, ou GO na página Live.")
                             .arg(created).arg(m_designTitle);
    saveDesign();
    emit designChanged();
}
