/*
  Q Light Controller Plus
  sceneassistantdialog_test.cpp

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

#include <QPlainTextEdit>
#include <QJsonDocument>
#include <QTreeWidget>
#include <QPushButton>
#include <QComboBox>
#include <QJsonArray>
#include <QTest>

#include "sceneassistantdialog_test.h"
#include "sceneassistantdialog.h"
#include "fixture.h"
#include "scene.h"
#include "doc.h"

void SceneAssistantDialog_Test::claudeRequest()
{
    QJsonObject summary;
    summary["fixtures"] = QJsonArray() << QJsonObject{ { "id", 3 }, { "name", "Spot" } };
    const QByteArray body = ClaudeSceneBackend::buildRequest(summary, "azul lento", "");
    const QJsonObject req = QJsonDocument::fromJson(body).object();

    QCOMPARE(req.value("model").toString(), ClaudeSceneBackend::defaultModel());
    QVERIFY(req.value("max_tokens").toInt() > 0);
    QVERIFY(req.value("system").toString().contains("\"looks\""));
    const QJsonObject msg = req.value("messages").toArray().first().toObject();
    QCOMPARE(msg.value("role").toString(), QString("user"));
    const QJsonObject content = QJsonDocument::fromJson(msg.value("content").toString().toUtf8()).object();
    QCOMPARE(content.value("request").toString(), QString("azul lento"));
    QCOMPARE(content.value("project").toObject().value("fixtures").toArray().count(), 1);

    QCOMPARE(QJsonDocument::fromJson(ClaudeSceneBackend::buildRequest(summary, "x", "my-model"))
                 .object().value("model").toString(), QString("my-model"));
}

void SceneAssistantDialog_Test::claudeResponse()
{
    QString error;

    // JSON wrapped in a code fence, as models often do
    const QByteArray ok =
        "{\"content\":[{\"type\":\"text\",\"text\":\"Here:\n```json\n"
        "{\\\"looks\\\":[{\\\"label\\\":\\\"a\\\",\\\"fixtures\\\":[1],\\\"colors\\\":[\\\"#0000ff\\\"]}]}\n```\"}]}";
    const QJsonObject looks = ClaudeSceneBackend::parseResponse(ok, &error);
    QVERIFY2(!looks.isEmpty(), qPrintable(error));
    QCOMPARE(looks.value("looks").toArray().count(), 1);

    QVERIFY(ClaudeSceneBackend::parseResponse(
                "{\"type\":\"error\",\"error\":{\"type\":\"authentication_error\",\"message\":\"invalid x-api-key\"}}",
                &error).isEmpty());
    QCOMPARE(error, QString("invalid x-api-key"));

    QVERIFY(ClaudeSceneBackend::parseResponse("not json", &error).isEmpty());
    QVERIFY(!error.isEmpty());

    QVERIFY(ClaudeSceneBackend::parseResponse("{\"content\":[{\"type\":\"text\",\"text\":\"sorry\"}]}",
                                              &error).isEmpty());
}

void SceneAssistantDialog_Test::localProposalAndCreate()
{
    Doc doc(this);
    Fixture *dimmer = new Fixture(&doc);
    dimmer->setName("Fresnel");
    dimmer->setChannels(1);
    QVERIFY(doc.addFixture(dimmer));

    SceneAssistantDialog dialog(nullptr, &doc);
    QComboBox *engine = dialog.findChild<QComboBox *>();
    engine->setCurrentIndex(0); // local

    dialog.findChild<QPlainTextEdit *>()->setPlainText("fresnel a 50%");
    QPushButton *generate = nullptr, *create = nullptr;
    for (QPushButton *b : dialog.findChildren<QPushButton *>())
    {
        if (b->text() == "Generate proposal")
            generate = b;
        else if (b->text() == "Create functions")
            create = b;
    }
    QVERIFY(generate && create);
    QVERIFY(!create->isEnabled());

    generate->click();
    QTreeWidget *tree = dialog.findChild<QTreeWidget *>();
    QCOMPARE(tree->topLevelItemCount(), 1);
    QVERIFY(create->isEnabled());
    QCOMPARE(doc.functions().count(), 0);    // nothing created yet

    create->click();
    QCOMPARE(doc.functions().count(), 1);
    QCOMPARE(dialog.createdFunctions().count(), 1);
    Scene *scene = qobject_cast<Scene *>(doc.function(dialog.createdFunctions().first()));
    QVERIFY(scene != nullptr);
    QCOMPARE(int(scene->value(dimmer->id(), 0)), 128);
    QVERIFY(scene->stopped());
    QVERIFY(!create->isEnabled());           // no double creation
}

QTEST_MAIN(SceneAssistantDialog_Test)
