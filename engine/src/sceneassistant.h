/*
  Q Light Controller Plus
  sceneassistant.h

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

#ifndef SCENEASSISTANT_H
#define SCENEASSISTANT_H

#include <QJsonObject>
#include <QByteArray>
#include <QStringList>
#include <QColor>
#include <QList>

#include "scenevalue.h"

class Doc;

/** @addtogroup engine Engine
 * @{
 */

/**
 * Scene Assistant: turns a description such as
 *   "azul e roxo lento nas moving heads, wash quente na frente"
 * into a *proposal* of functions (Scenes, Chasers, EFX) for the fixtures of
 * the current project. Nothing is created and no output is touched until
 * the operator accepts the proposal (ScenePlan::apply()).
 *
 * The pipeline has two stages, so that different "brains" can be used:
 *  1. text -> LookIntent list. Done by SceneAssistant::parse() (offline,
 *     rule based, Portuguese and English vocabulary) or by an external
 *     model (e.g. Claude) that returns the same structure as JSON, which
 *     is validated by SceneAssistant::intentsFromJson().
 *  2. LookIntent list -> ScenePlan. Deterministic: reads the fixture
 *     definitions (RGB/RGBW/CMY/colour wheel, dimmer, shutter, pan/tilt)
 *     to compute the DMX values. Done by SceneAssistant::plan().
 */

/** What the operator asked for one group of fixtures */
struct LookIntent
{
    enum Speed { NoSpeed = 0, Slow, Medium, Fast };
    enum Movement { NoMovement = 0, Circle, Eight, Sweep, Wave };

    QString label;                ///< the text this look comes from
    QList<quint32> fixtures;      ///< target fixture IDs
    QList<QColor> colors;         ///< 0 = keep colour, 1 = static, >1 = colour chase
    double intensity = 1.0;       ///< 0..1
    Speed speed = NoSpeed;
    Movement movement = NoMovement;
    bool strobe = false;          ///< flash on/off
    QStringList notes;            ///< warnings for the operator

    QJsonObject toJson() const;
};

/** One function of a proposal */
struct ProposedFunction
{
    enum Kind { SceneKind, ChaserKind, EFXKind, CollectionKind };

    Kind kind = SceneKind;
    QString name;
    QString description;

    QList<SceneValue> values;        ///< SceneKind
    QList<int> steps;                ///< ChaserKind / CollectionKind: indexes in ScenePlan::functions
    uint fadeMs = 0, holdMs = 0;     ///< ChaserKind
    QList<quint32> efxFixtures;      ///< EFXKind
    int efxAlgorithm = 0;            ///< EFX::Algorithm
    uint efxDurationMs = 4000;
};

/** A proposal: shown to the operator, created only on approval */
struct ScenePlan
{
    QList<ProposedFunction> functions;
    QStringList notes;

    bool isEmpty() const { return functions.isEmpty(); }

    /** Human readable summary, one line per function */
    QStringList summary() const;

    /**
     * Create the proposed functions in @a doc. Returns the IDs of the
     * created functions (the last one is the collection of the whole look
     * when there is more than one function). Running functions and the
     * DMX output are not touched.
     */
    QList<quint32> apply(Doc *doc) const;
};

class SceneAssistant
{
public:
    explicit SceneAssistant(const Doc *doc);

    /** Offline, rule based understanding of @a text (PT and EN) */
    QList<LookIntent> parse(const QString &text) const;

    /** Turn intents into concrete functions for the project fixtures */
    ScenePlan plan(const QList<LookIntent> &intents) const;

    /** Convenience: parse() + plan() */
    ScenePlan propose(const QString &text) const;

    /**
     * Compact description of the project fixtures (ids, names, types,
     * groups and capabilities) to give an external model the context it
     * needs. Contains no DMX addresses or user data beyond fixture names.
     */
    QJsonObject fixtureSummary() const;

    /**
     * Validate the JSON returned by an external model and convert it to
     * intents. Expected shape:
     * { "looks": [ { "label": str, "fixtures": [id...], "colors": ["#rrggbb"...],
     *                "intensity": 0..1, "speed": "none|slow|medium|fast",
     *                "movement": "none|circle|eight|sweep|wave" } ] }
     * Unknown fixture IDs are dropped, values are clamped. Returns an
     * empty list and sets @a error when the document is not usable.
     */
    QList<LookIntent> intentsFromJson(const QJsonObject &json, QString *error = nullptr) const;

    /** Lower case, accents removed */
    static QString normalize(const QString &text);

private:
    QList<quint32> selectFixtures(const QString &clause, QStringList &notes) const;
    QList<SceneValue> fixtureValues(quint32 fixtureId, const QColor &color,
                                    bool setColor, double intensity) const;
    bool hasPanTilt(quint32 fixtureId) const;

private:
    const Doc *m_doc;
};

/** @} */

/**
 * Offline helpers to ask Claude (Anthropic Messages API) for looks.
 * The network request itself is made by the UI.
 */
class ClaudeSceneBackend
{
public:
    static QByteArray buildRequest(const QJsonObject &fixtureSummary, const QString &text,
                                   const QString &model);
    /** Extract the "looks" JSON object from a Messages API response */
    static QJsonObject parseResponse(const QByteArray &body, QString *error);

    static QString defaultModel() { return QStringLiteral("claude-sonnet-5-5"); }
    static QString endpoint() { return QStringLiteral("https://api.anthropic.com/v1/messages"); }
};

#endif // SCENEASSISTANT_H
