/*
  Q Light Controller Plus
  musicreactiveconfig.cpp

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

#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <QDebug>

#include "musicreactiveconfig.h"

#define KXMLSource          QStringLiteral("Source")
#define KXMLSourceKind      QStringLiteral("Kind")
#define KXMLSourceId        QStringLiteral("ID")
#define KXMLSourceName      QStringLiteral("Name")
#define KXMLAnalyzer        QStringLiteral("Analyzer")
#define KXMLSensitivity     QStringLiteral("Sensitivity")
#define KXMLAutoGain        QStringLiteral("AutoGain")
#define KXMLOnsetThreshold  QStringLiteral("OnsetThreshold")
#define KXMLSyncTempo       QStringLiteral("SyncTempo")
#define KXMLRule            QStringLiteral("Rule")
#define KXMLRuleEnabled     QStringLiteral("Enabled")
#define KXMLRuleTrigger     QStringLiteral("Trigger")
#define KXMLRuleAction      QStringLiteral("Action")
#define KXMLRuleFunction    QStringLiteral("Function")
#define KXMLRuleHold        QStringLiteral("Hold")
#define KXMLRuleMin         QStringLiteral("Min")
#define KXMLRuleMax         QStringLiteral("Max")

MusicReactiveConfig::MusicReactiveConfig()
{
}

void MusicReactiveConfig::reset()
{
    *this = MusicReactiveConfig();
}

bool MusicReactiveConfig::isDefault() const
{
    const MusicReactiveConfig def;
    return sourceKind == def.sourceKind && deviceId == def.deviceId &&
           qFuzzyCompare(sensitivity, def.sensitivity) && autoGain == def.autoGain &&
           qFuzzyCompare(onsetThreshold, def.onsetThreshold) && syncTempo == def.syncTempo &&
           rules.isEmpty();
}

QString MusicReactiveConfig::triggerToString(Trigger t)
{
    switch (t)
    {
        case Bass:   return QStringLiteral("Bass");
        case Mid:    return QStringLiteral("Mid");
        case Treble: return QStringLiteral("Treble");
        case Beat:   return QStringLiteral("Beat");
        case Volume: return QStringLiteral("Volume");
    }
    return QStringLiteral("Bass");
}

MusicReactiveConfig::Trigger MusicReactiveConfig::stringToTrigger(const QString &s)
{
    if (s == QLatin1String("Mid")) return Mid;
    if (s == QLatin1String("Treble")) return Treble;
    if (s == QLatin1String("Beat")) return Beat;
    if (s == QLatin1String("Volume")) return Volume;
    return Bass;
}

QString MusicReactiveConfig::actionToString(Action a)
{
    switch (a)
    {
        case Flash:     return QStringLiteral("Flash");
        case Toggle:    return QStringLiteral("Toggle");
        case Intensity: return QStringLiteral("Intensity");
    }
    return QStringLiteral("Flash");
}

MusicReactiveConfig::Action MusicReactiveConfig::stringToAction(const QString &s)
{
    if (s == QLatin1String("Toggle")) return Toggle;
    if (s == QLatin1String("Intensity")) return Intensity;
    return Flash;
}

bool MusicReactiveConfig::loadXML(QXmlStreamReader &root)
{
    if (root.name() != KXMLQLCMusicReactive)
    {
        qWarning() << Q_FUNC_INFO << "Music Reactive node not found";
        return false;
    }

    reset();

    while (root.readNextStartElement())
    {
        const QXmlStreamAttributes attrs = root.attributes();

        if (root.name() == KXMLSource)
        {
            sourceKind = attrs.value(KXMLSourceKind) == QLatin1String("Loopback") ? SystemLoopback : InputDevice;
            deviceId = attrs.value(KXMLSourceId).toString();
            deviceName = attrs.value(KXMLSourceName).toString();
            root.skipCurrentElement();
        }
        else if (root.name() == KXMLAnalyzer)
        {
            if (attrs.hasAttribute(KXMLSensitivity))
                sensitivity = qBound(0.1, attrs.value(KXMLSensitivity).toDouble(), 10.0);
            if (attrs.hasAttribute(KXMLAutoGain))
                autoGain = attrs.value(KXMLAutoGain) != QLatin1String("0");
            if (attrs.hasAttribute(KXMLOnsetThreshold))
                onsetThreshold = qBound(1.05, attrs.value(KXMLOnsetThreshold).toDouble(), 10.0);
            if (attrs.hasAttribute(KXMLSyncTempo))
                syncTempo = attrs.value(KXMLSyncTempo) == QLatin1String("1");
            root.skipCurrentElement();
        }
        else if (root.name() == KXMLRule)
        {
            Rule rule;
            rule.enabled = attrs.value(KXMLRuleEnabled) != QLatin1String("0");
            rule.trigger = stringToTrigger(attrs.value(KXMLRuleTrigger).toString());
            rule.action = stringToAction(attrs.value(KXMLRuleAction).toString());
            bool ok = false;
            const uint fid = attrs.value(KXMLRuleFunction).toUInt(&ok);
            rule.functionId = ok ? fid : 0xFFFFFFFF;
            if (attrs.hasAttribute(KXMLRuleHold))
                rule.holdMs = qBound(10, attrs.value(KXMLRuleHold).toInt(), 60000);
            if (attrs.hasAttribute(KXMLRuleMin))
                rule.minIntensity = qBound(0.0, attrs.value(KXMLRuleMin).toDouble(), 1.0);
            if (attrs.hasAttribute(KXMLRuleMax))
                rule.maxIntensity = qBound(0.0, attrs.value(KXMLRuleMax).toDouble(), 1.0);
            rules.append(rule);
            root.skipCurrentElement();
        }
        else
        {
            qWarning() << Q_FUNC_INFO << "Unknown Music Reactive tag:" << root.name();
            root.skipCurrentElement();
        }
    }

    return true;
}

bool MusicReactiveConfig::saveXML(QXmlStreamWriter *doc) const
{
    if (doc == nullptr)
        return false;

    doc->writeStartElement(KXMLQLCMusicReactive);

    doc->writeStartElement(KXMLSource);
    doc->writeAttribute(KXMLSourceKind, sourceKind == SystemLoopback ? "Loopback" : "Input");
    if (!deviceId.isEmpty())
        doc->writeAttribute(KXMLSourceId, deviceId);
    if (!deviceName.isEmpty())
        doc->writeAttribute(KXMLSourceName, deviceName);
    doc->writeEndElement();

    doc->writeStartElement(KXMLAnalyzer);
    doc->writeAttribute(KXMLSensitivity, QString::number(sensitivity));
    doc->writeAttribute(KXMLAutoGain, autoGain ? "1" : "0");
    doc->writeAttribute(KXMLOnsetThreshold, QString::number(onsetThreshold));
    doc->writeAttribute(KXMLSyncTempo, syncTempo ? "1" : "0");
    doc->writeEndElement();

    for (const Rule &rule : rules)
    {
        doc->writeStartElement(KXMLRule);
        doc->writeAttribute(KXMLRuleEnabled, rule.enabled ? "1" : "0");
        doc->writeAttribute(KXMLRuleTrigger, triggerToString(rule.trigger));
        doc->writeAttribute(KXMLRuleAction, actionToString(rule.action));
        doc->writeAttribute(KXMLRuleFunction, QString::number(rule.functionId));
        doc->writeAttribute(KXMLRuleHold, QString::number(rule.holdMs));
        doc->writeAttribute(KXMLRuleMin, QString::number(rule.minIntensity));
        doc->writeAttribute(KXMLRuleMax, QString::number(rule.maxIntensity));
        doc->writeEndElement();
    }

    doc->writeEndElement();
    return true;
}
