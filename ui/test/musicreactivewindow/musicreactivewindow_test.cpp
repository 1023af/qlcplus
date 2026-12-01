/*
  Q Light Controller Plus
  musicreactivewindow_test.cpp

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

#include <QApplication>
#include <QTableWidget>
#include <QPushButton>
#include <QComboBox>
#include <QCheckBox>
#include <QSpinBox>
#include <QLabel>
#include <QTest>

#include "musicreactivewindow_test.h"
#include "musicreactivewindow.h"
#include "musicreactive.h"
#include "scene.h"
#include "doc.h"

namespace
{
QWidget *findWindow()
{
    for (QWidget *w : QApplication::topLevelWidgets())
        if (w->inherits("MusicReactiveWindow"))
            return w;
    return nullptr;
}

QPushButton *findButton(QWidget *parent, const QString &text)
{
    for (QPushButton *b : parent->findChildren<QPushButton *>())
        if (b->text() == text)
            return b;
    return nullptr;
}
}

void MusicReactiveWindow_Test::editRulesAndSettings()
{
    Doc doc(this);
    Scene *scene = new Scene(&doc);
    scene->setName("Strobe");
    doc.addFunction(scene);

    MusicReactiveWindow::createAndShow(nullptr, &doc);
    QWidget *window = findWindow();
    QVERIFY(window != nullptr);

    // only one instance
    MusicReactiveWindow::createAndShow(nullptr, &doc);
    int count = 0;
    for (QWidget *w : QApplication::topLevelWidgets())
        count += w->inherits("MusicReactiveWindow") ? 1 : 0;
    QCOMPARE(count, 1);

    // add a rule and edit it through the table widgets
    QPushButton *add = findButton(window, "Add rule");
    QVERIFY(add != nullptr);
    add->click();
    QCOMPARE(doc.musicReactiveConfig().rules.count(), 1);

    QTableWidget *table = window->findChild<QTableWidget *>();
    QVERIFY(table != nullptr);
    QCOMPARE(table->rowCount(), 1);
    qobject_cast<QComboBox *>(table->cellWidget(0, 1))->setCurrentIndex(MusicReactiveConfig::Beat);
    qobject_cast<QComboBox *>(table->cellWidget(0, 2))->setCurrentIndex(MusicReactiveConfig::Toggle);
    qobject_cast<QSpinBox *>(table->cellWidget(0, 4))->setValue(250);
    table->cellWidget(0, 3)->setProperty("functionId", scene->id());
    qobject_cast<QCheckBox *>(table->cellWidget(0, 0))->setChecked(false);

    const MusicReactiveConfig::Rule &rule = doc.musicReactiveConfig().rules.first();
    QCOMPARE(rule.trigger, MusicReactiveConfig::Beat);
    QCOMPARE(rule.action, MusicReactiveConfig::Toggle);
    QCOMPARE(rule.holdMs, 250);
    QCOMPARE(rule.functionId, scene->id());
    QCOMPARE(rule.enabled, false);
    QVERIFY(doc.isModified());

    // settings
    QCheckBox *sync = nullptr;
    for (QCheckBox *c : window->findChildren<QCheckBox *>())
        if (c->text().contains("BPM"))
            sync = c;
    QVERIFY(sync != nullptr);
    sync->setChecked(true);
    QCOMPARE(doc.musicReactiveConfig().syncTempo, true);

    // the meters and the BPM label follow the engine
    MusicReactive::Snapshot snap;
    snap.level[0] = 0.8;
    snap.bpm = 124.4;
    snap.beat = true;
    doc.musicReactive()->applyAnalysis(snap, 100000);
    bool bpmShown = false;
    for (QLabel *l : window->findChildren<QLabel *>())
        bpmShown = bpmShown || l->text() == "124";
    QVERIFY(bpmShown);

    const QString shot = qEnvironmentVariable("QLC_SCREENSHOT");
    if (!shot.isEmpty())
    {
        window->resize(900, 620);
        QTest::qWait(50);
        window->grab().save(shot);
    }

    // removing the rule
    table->selectRow(0);
    findButton(window, "Remove rule")->click();
    QCOMPARE(doc.musicReactiveConfig().rules.count(), 0);

    window->close();
    QApplication::processEvents();
    QVERIFY(findWindow() == nullptr);
}

QTEST_MAIN(MusicReactiveWindow_Test)
