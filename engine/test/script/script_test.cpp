/*
  Q Light Controller
  script_test.cpp

  Copyright (C) Heikki Junnila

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

#include <QtTest>
#ifdef QLC_SCRIPT_V4
#include <QJSEngine>
#endif

#define private public

#include "qlcfixturedefcache.h"
#include "mastertimer.h"
#include "script_test.h"
#include "universe.h"
#ifdef QLC_SCRIPT_V4
#include "scriptv4.h"
#include "scriptrunner.h"
#else
#include "script.h"
#endif
#include "doc.h"

#undef private

static QString script0(
"// Comment over there\n"
"startfunction:12\r"
"stopfunction:33 paska\n"
"waitkey:\"SHIFT+K\"\n"
"startfunction:\"54\"\r\n"
"wait:1.05\n"
"setfixture:99 value:255 channel:1\n"
"jump:label1\n"
"wait:1.05\n"
"label:label1\n"
"blackout:on\n"
"systemcommand:echo arg:asdf\n"
"blackout:off\n"
);

void Script_Test::initTestCase()
{
}
void Script_Test::initial()
{
    Doc doc(this);
    GrandMaster *gm = new GrandMaster();
    QList<Universe*> ua;
    ua.append(new Universe(0, gm));
    ua.append(new Universe(1, gm));
    ua.append(new Universe(2, gm));
    ua.append(new Universe(3, gm));

    Script scr(&doc);
    scr.setData(script0);
    scr.start(doc.masterTimer(), FunctionParent::master());
    scr.preRun(doc.masterTimer());

    scr.write(doc.masterTimer(), ua);

    scr.postRun(doc.masterTimer(), ua);
}

#ifdef QLC_SCRIPT_V4
void Script_Test::splitSystemCommand()
{
    // Program path with spaces (GitHub issue #2267)
    QCOMPARE(ScriptRunner::splitSystemCommand(
                 R"('C:\Program Files (x86)\Clementine\clementine.exe' --play)"),
             QStringList() << R"(C:\Program Files (x86)\Clementine\clementine.exe)" << "--play");

    // Plain tokens and quoted arguments keep working as before
    QCOMPARE(ScriptRunner::splitSystemCommand("echo hello world"),
             QStringList() << "echo" << "hello" << "world");
    QCOMPARE(ScriptRunner::splitSystemCommand("/usr/bin/mpg123 'my song.mp3' -q"),
             QStringList() << "/usr/bin/mpg123" << "my song.mp3" << "-q");
    QCOMPARE(ScriptRunner::splitSystemCommand("echo 'single'"),
             QStringList() << "echo" << "single");

    // Apostrophes inside words are literal; repeated spaces are ignored
    QCOMPARE(ScriptRunner::splitSystemCommand("say  don't   stop"),
             QStringList() << "say" << "don't" << "stop");

    // Empty quoted argument is preserved, empty command gives no tokens
    QCOMPARE(ScriptRunner::splitSystemCommand("prog ''"),
             QStringList() << "prog" << "");
    QVERIFY(ScriptRunner::splitSystemCommand("   ").isEmpty());
}

void Script_Test::convertLegacySystemCommand()
{
    // GitHub issue #2267: backslashes were emitted unescaped in the JS string
    QString line = Script::convertLine(
        QString(R"(systemcommand:"C:\Program Files (x86)\Clementine\clementine.exe" arg:--play)") + "\n");
    QCOMPARE(line, QString(R"(Engine.systemCommand("'C:\\Program Files (x86)\\Clementine\\clementine.exe' --play");)") + "\n");

    // The generated JavaScript must evaluate back to the original command
    QJSEngine engine;
    QString jsString = line.mid(line.indexOf('(') + 1);
    jsString.truncate(jsString.lastIndexOf(')'));
    QJSValue value = engine.evaluate(jsString);
    QVERIFY(!value.isError());
    QCOMPARE(value.toString(),
             QString(R"('C:\Program Files (x86)\Clementine\clementine.exe' --play)"));
    QCOMPARE(ScriptRunner::splitSystemCommand(value.toString()),
             QStringList() << R"(C:\Program Files (x86)\Clementine\clementine.exe)" << "--play");

    // Unix commands without quotes are unchanged
    QCOMPARE(Script::convertLine("systemcommand:echo arg:asdf\n"),
             QString(R"(Engine.systemCommand("echo asdf");)") + "\n");
}
#endif

QTEST_MAIN(Script_Test)
