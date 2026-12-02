/*
  Q Light Controller Plus
  sceneassistant_test.cpp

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

#include <QJsonDocument>
#include <QJsonArray>
#include <QTest>

#include "sceneassistant_test.h"
#include "sceneassistant.h"
#include "qlcfixturedefcache.h"
#include "qlcfixturemode.h"
#include "qlcfixturedef.h"
#include "fixturegroup.h"
#include "collection.h"
#include "qlcfile.h"
#include "fixture.h"
#include "chaser.h"
#include "scene.h"
#include "efx.h"
#include "doc.h"

#include "../common/resource_paths.h"

namespace
{
quint32 s_nextAddress = 0;

void place(Doc *doc, Fixture *fxi)
{
    fxi->setAddress(s_nextAddress);
    s_nextAddress += fxi->channels();
    QVERIFY(doc->addFixture(fxi));
}

int valueOf(const QList<SceneValue> &values, quint32 fxi, quint32 ch)
{
    for (const SceneValue &v : values)
        if (v.fxi == fxi && v.channel == ch)
            return v.value;
    return -1;
}

const ProposedFunction *findKind(const ScenePlan &plan, ProposedFunction::Kind kind, int nth = 0)
{
    for (const ProposedFunction &f : plan.functions)
        if (f.kind == kind && nth-- == 0)
            return &f;
    return nullptr;
}
}

Fixture *SceneAssistant_Test::addFixture(const QString &manufacturer, const QString &model,
                                         const QString &mode, const QString &name)
{
    QLCFixtureDef *def = m_doc->fixtureDefCache()->fixtureDef(manufacturer, model);
    if (def == nullptr)
        return nullptr;
    Fixture *fxi = new Fixture(m_doc);
    fxi->setName(name);
    fxi->setFixtureDefinition(def, def->mode(mode) ? def->mode(mode) : def->modes().first());
    place(m_doc, fxi);
    return fxi;
}

void SceneAssistant_Test::init()
{
    m_doc = new Doc(this);
    QDir dir(INTERNAL_FIXTUREDIR);
    dir.setFilter(QDir::Files);
    dir.setNameFilters(QStringList() << QString("*%1").arg(KExtFixture));
    QVERIFY(m_doc->fixtureDefCache()->loadMap(dir));

    s_nextAddress = 0;
    m_movingL = addFixture("American DJ", "Accu Spot 250 II", "", "Spot L");
    QVERIFY(m_movingL != nullptr);
    m_movingR = addFixture("American DJ", "Accu Spot 250 II", "", "Spot R");
    QVERIFY(m_movingR != nullptr);

    m_parFront = addFixture("Generic", "Generic RGB", "RGB Dimmer", "PAR Frente 1");
    QVERIFY(m_parFront != nullptr);
    m_rgbwBack = addFixture("Generic", "Generic RGBW", "RGBW", "Contra RGBW");
    QVERIFY(m_rgbwBack != nullptr);

    m_dimmer = new Fixture(m_doc);
    m_dimmer->setName("Fresnel");
    m_dimmer->setChannels(2);
    place(m_doc, m_dimmer);

    FixtureGroup *grp = new FixtureGroup(m_doc);
    grp->setName("Palco");
    m_doc->addFixtureGroup(grp);
    grp->assignFixture(m_parFront->id());
    grp->assignFixture(m_dimmer->id());
}

void SceneAssistant_Test::cleanup()
{
    delete m_doc;
    m_doc = nullptr;
}

void SceneAssistant_Test::normalize()
{
    QCOMPARE(SceneAssistant::normalize("  Cabeças  MÓVEIS lentas "), QString("cabecas moveis lentas"));
    QCOMPARE(SceneAssistant::normalize("Âmbar e Violeta"), QString("ambar e violeta"));
}

void SceneAssistant_Test::parseColorsSpeedTargets()
{
    SceneAssistant sa(m_doc);
    const QList<LookIntent> looks = sa.parse("azul e roxo lento nas moving heads, wash quente na frente");
    QCOMPARE(looks.count(), 2);

    const LookIntent &a = looks.at(0);
    QCOMPARE(a.colors.count(), 2);
    QCOMPARE(a.colors.at(0), QColor(0, 0, 255));
    QCOMPARE(a.colors.at(1), QColor(128, 0, 255));
    QCOMPARE(a.speed, LookIntent::Slow);
    QCOMPARE(a.fixtures, QList<quint32>() << m_movingL->id() << m_movingR->id());

    const LookIntent &b = looks.at(1);
    QCOMPARE(b.colors, QList<QColor>() << QColor(255, 150, 40));
    // "wash" (PAR/colour changer) AND "frente" (named after the front)
    QCOMPARE(b.fixtures, QList<quint32>() << m_parFront->id());
}

void SceneAssistant_Test::parseEnglish()
{
    SceneAssistant sa(m_doc);
    const QList<LookIntent> looks = sa.parse("fast red and blue circle on the moving heads; cool white back");
    QCOMPARE(looks.count(), 2);
    QCOMPARE(looks.at(0).colors.count(), 2);
    QCOMPARE(looks.at(0).speed, LookIntent::Fast);
    QCOMPARE(looks.at(0).movement, LookIntent::Circle);
    QCOMPARE(looks.at(1).fixtures, QList<quint32>() << m_rgbwBack->id());
    QVERIFY(looks.at(1).colors.contains(QColor(180, 210, 255)));
    QVERIFY(looks.at(1).colors.contains(QColor(255, 255, 255)));
}

void SceneAssistant_Test::parseIntensityWords()
{
    SceneAssistant sa(m_doc);
    QCOMPARE(sa.parse("verde a 40%").first().intensity, 0.4);
    QCOMPARE(sa.parse("verde escuro").first().intensity, 0.35);
    QCOMPARE(sa.parse("azul medio").first().intensity, 0.6);
    QCOMPARE(sa.parse("tudo apagado").first().intensity, 0.0);
    QCOMPARE(sa.parse("vermelho").first().intensity, 1.0);
    // no target: every fixture
    QCOMPARE(sa.parse("vermelho").first().fixtures.count(), 5);
}

void SceneAssistant_Test::parsePositionAndGroups()
{
    SceneAssistant sa(m_doc);
    // group name
    QCOMPARE(sa.parse("ambar no palco").first().fixtures,
             QList<quint32>() << m_parFront->id() << m_dimmer->id());
    // position matched on the fixture names ("Contra RGBW")
    QCOMPARE(sa.parse("rosa no contra").first().fixtures, QList<quint32>() << m_rgbwBack->id());
}

void SceneAssistant_Test::unknownPositionIsReported()
{
    SceneAssistant sa(m_doc);
    const LookIntent look = sa.parse("verde nas moving heads da esquerda").first();
    QCOMPARE(look.fixtures.count(), 2);   // position ignored, type kept
    QVERIFY(!look.notes.isEmpty());
}

void SceneAssistant_Test::rgbValues()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("laranja a 50% nos pares");
    const ProposedFunction *scene = findKind(plan, ProposedFunction::SceneKind);
    QVERIFY(scene != nullptr);

    // Generic RGB "RGB Dimmer": R, G, B, Dimmer
    const quint32 id = m_parFront->id();
    QCOMPARE(valueOf(scene->values, id, 0), 255);
    QCOMPARE(valueOf(scene->values, id, 1), 100);
    QCOMPARE(valueOf(scene->values, id, 2), 0);
    QCOMPARE(valueOf(scene->values, id, 3), 128);   // dimmer at 50%
}

void SceneAssistant_Test::rgbwValues()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("branco no contra");
    const ProposedFunction *scene = findKind(plan, ProposedFunction::SceneKind);
    QVERIFY(scene != nullptr);
    // white goes to the W emitter, RGB off
    const quint32 id = m_rgbwBack->id();
    QCOMPARE(valueOf(scene->values, id, 0), 0);
    QCOMPARE(valueOf(scene->values, id, 1), 0);
    QCOMPARE(valueOf(scene->values, id, 2), 0);
    QCOMPARE(valueOf(scene->values, id, 3), 255);
}

void SceneAssistant_Test::colorWheelAndShutter()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("roxo nas moving heads");
    const ProposedFunction *scene = findKind(plan, ProposedFunction::SceneKind);
    QVERIFY(scene != nullptr);

    const quint32 id = m_movingL->id();
    const quint32 wheel = m_movingL->head(0).colorWheels().first();
    // "Purple" slot is 91..103
    const int v = valueOf(scene->values, id, wheel);
    QVERIFY2(v >= 91 && v <= 103, qPrintable(QString::number(v)));

    // shutter opened
    QVERIFY(!m_movingL->head(0).shutterChannels().isEmpty());
    const int s = valueOf(scene->values, id, m_movingL->head(0).shutterChannels().first());
    QVERIFY2(s >= 4 && s <= 63, qPrintable(QString::number(s)));

    // pan/tilt are not touched by a static scene
    QCOMPARE(valueOf(scene->values, id, 0), -1);
    QCOMPARE(valueOf(scene->values, id, 1), -1);
}

void SceneAssistant_Test::genericDimmer()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("fresnel a 20%");
    const ProposedFunction *scene = findKind(plan, ProposedFunction::SceneKind);
    QVERIFY(scene != nullptr);
    QCOMPARE(valueOf(scene->values, m_dimmer->id(), 0), 51);
    QCOMPARE(valueOf(scene->values, m_dimmer->id(), 1), 51);
}

void SceneAssistant_Test::planChaserAndEfx()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("azul e roxo lento nas moving heads em circulo, wash quente na frente");

    // 2 colour scenes + chaser + EFX for the heads, 1 scene for the wash, 1 collection
    QVERIFY(findKind(plan, ProposedFunction::SceneKind, 2) != nullptr);
    QVERIFY(findKind(plan, ProposedFunction::SceneKind, 3) == nullptr);
    const ProposedFunction *chaser = findKind(plan, ProposedFunction::ChaserKind);
    QVERIFY(chaser != nullptr);
    QCOMPARE(chaser->steps.count(), 2);
    QCOMPARE(chaser->fadeMs, 3000u);
    const ProposedFunction *efx = findKind(plan, ProposedFunction::EFXKind);
    QVERIFY(efx != nullptr);
    QCOMPARE(efx->efxFixtures.count(), 2);
    QCOMPARE(efx->efxAlgorithm, int(EFX::Circle));
    QCOMPARE(efx->efxDurationMs, 8000u);
    const ProposedFunction *coll = findKind(plan, ProposedFunction::CollectionKind);
    QVERIFY(coll != nullptr);
    QCOMPARE(coll->steps.count(), 3);   // chaser, EFX, wash scene
    QCOMPARE(plan.functions.last().kind, ProposedFunction::CollectionKind);
    QCOMPARE(plan.summary().count(), plan.functions.count());
}

void SceneAssistant_Test::movementWithoutPanTilt()
{
    SceneAssistant sa(m_doc);
    const ScenePlan plan = sa.propose("vermelho em circulo nos pares");
    QVERIFY(findKind(plan, ProposedFunction::EFXKind) == nullptr);
    QVERIFY(!plan.notes.isEmpty());
}

void SceneAssistant_Test::applyCreatesFunctionsOnlyOnRequest()
{
    SceneAssistant sa(m_doc);
    const int before = m_doc->functions().count();
    const ScenePlan plan = sa.propose("azul e roxo rapido nas moving heads, ambar no palco");
    QCOMPARE(m_doc->functions().count(), before);   // proposing creates nothing

    const QList<quint32> ids = plan.apply(m_doc);
    QCOMPARE(ids.count(), plan.functions.count());
    QCOMPARE(m_doc->functions().count(), before + ids.count());

    for (quint32 id : ids)
        QVERIFY(m_doc->function(id)->stopped());    // nothing is started

    Collection *coll = qobject_cast<Collection *>(m_doc->function(ids.last()));
    QVERIFY(coll != nullptr);
    Chaser *chaser = nullptr;
    for (quint32 id : coll->functions())
        if (Chaser *c = qobject_cast<Chaser *>(m_doc->function(id)))
            chaser = c;
    QVERIFY(chaser != nullptr);
    QCOMPARE(chaser->stepsCount(), 2);
    Scene *first = qobject_cast<Scene *>(m_doc->function(chaser->stepAt(0)->fid));
    QVERIFY(first != nullptr);
    QVERIFY(!first->values().isEmpty());
}

void SceneAssistant_Test::jsonIntentsValidated()
{
    SceneAssistant sa(m_doc);
    QString error;
    QVERIFY(sa.intentsFromJson(QJsonObject(), &error).isEmpty());
    QVERIFY(!error.isEmpty());

    const QByteArray json = QString(
        "{\"looks\":[{\"label\":\"heads\",\"fixtures\":[%1,%2,999],\"colors\":[\"#ff0000\",\"bogus\"],"
        "\"intensity\":7,\"speed\":\"fast\",\"movement\":\"eight\"}]}")
            .arg(m_movingL->id()).arg(m_movingR->id()).toUtf8();
    const QList<LookIntent> looks = sa.intentsFromJson(QJsonDocument::fromJson(json).object(), &error);
    QCOMPARE(looks.count(), 1);
    QCOMPARE(looks.first().fixtures.count(), 2);       // 999 dropped
    QVERIFY(!looks.first().notes.isEmpty());
    QCOMPARE(looks.first().colors, QList<QColor>() << QColor(255, 0, 0));
    QCOMPARE(looks.first().intensity, 1.0);            // clamped
    QCOMPARE(looks.first().speed, LookIntent::Fast);
    QCOMPARE(looks.first().movement, LookIntent::Eight);

    // the same planner works on validated external intents
    const ScenePlan plan = sa.plan(looks);
    QVERIFY(findKind(plan, ProposedFunction::EFXKind) != nullptr);

    // a look round trips through JSON
    QJsonObject wrapped;
    wrapped["looks"] = QJsonArray() << looks.first().toJson();
    const QList<LookIntent> again = sa.intentsFromJson(wrapped);
    QCOMPARE(again.first().fixtures, looks.first().fixtures);
    QCOMPARE(again.first().colors, looks.first().colors);
}

void SceneAssistant_Test::fixtureSummary()
{
    SceneAssistant sa(m_doc);
    const QJsonObject summary = sa.fixtureSummary();
    const QJsonArray fixtures = summary.value("fixtures").toArray();
    QCOMPARE(fixtures.count(), 5);
    QJsonObject spot;
    for (const QJsonValue &v : fixtures)
        if (v.toObject().value("id").toInt() == int(m_movingL->id()))
            spot = v.toObject();
    QCOMPARE(spot.value("type").toString(), QString("Moving Head"));
    const QJsonArray caps = spot.value("capabilities").toArray();
    QVERIFY(caps.contains("pantilt"));
    QVERIFY(caps.contains("colorwheel"));
    QCOMPARE(summary.value("groups").toArray().count(), 1);
}

void SceneAssistant_Test::splitTypesAndColours()
{
    SceneAssistant sa(m_doc);

    // a type on each side of "e"/"and": one clause each
    QList<LookIntent> looks = sa.parse("pars vermelhos e moving heads azuis");
    QCOMPARE(looks.count(), 2);
    QCOMPARE(looks.at(0).colors, QList<QColor>() << QColor(255, 0, 0));
    QVERIFY(looks.at(0).fixtures.contains(m_parFront->id()));
    QVERIFY(!looks.at(0).fixtures.contains(m_movingL->id()));
    QCOMPARE(looks.at(1).colors, QList<QColor>() << QColor(0, 0, 255));
    QVERIFY(looks.at(1).fixtures.contains(m_movingL->id()));

    looks = sa.parse("red pars and blue moving heads");
    QCOMPARE(looks.count(), 2);

    // two colours on the same fixtures stay together
    QCOMPARE(sa.parse("azul e roxo nas moving heads").count(), 1);

    // plural colours
    QCOMPARE(sa.parse("vermelhos").first().colors, QList<QColor>() << QColor(255, 0, 0));
}

void SceneAssistant_Test::strobeAndRainbow()
{
    SceneAssistant sa(m_doc);

    // no strobe fixtures in the project: strobe all of them, in white
    LookIntent strobe = sa.parse("strobe rapido").first();
    QVERIFY(strobe.strobe);
    QVERIFY(!strobe.fixtures.isEmpty());
    QCOMPARE(strobe.colors, QList<QColor>() << QColor(255, 255, 255));

    ScenePlan plan = sa.propose("strobe rapido");
    bool hasStrobe = false;
    for (const ProposedFunction &f : plan.functions)
        if (f.kind == ProposedFunction::ChaserKind && f.fadeMs == 0 && f.holdMs == 40 && f.steps.count() == 2)
            hasStrobe = true;
    QVERIFY(hasStrobe);

    // a chase without colours is a rainbow
    QCOMPARE(sa.parse("chaser de cores").first().colors.count(), 6);
    QCOMPARE(sa.parse("festa").first().speed, LookIntent::Fast);
}

QTEST_MAIN(SceneAssistant_Test)
