/*
  Q Light Controller Plus - Unit test
  theatrecueengine_test.cpp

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

#include "theatrecueengine_test.h"
#include "theatrecueengine.h"

typedef TheatreCueEngine::Key Key;
typedef TheatreCueEngine::Cue Cue;

static Cue cue(const QString &n, int in, int out, QMap<Key, uchar> v, int follow = -1)
{
    Cue c;
    c.number = n;
    c.fadeInMs = in;
    c.fadeOutMs = out;
    c.followMs = follow;
    c.values = v;
    return c;
}

void TheatreCueEngine_Test::tracking()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 255}, {Key(1, 0), 100}}),
                cue("2", 0, 0, {{Key(1, 0), 50}}),            // only changes fixture 1
                cue("3", 0, 0, {{Key(2, 0), 200}}) });

    QCOMPARE(e.trackedState(0).value(Key(1, 0)), uchar(100));
    QMap<Key, uchar> s2 = e.trackedState(2);
    QCOMPARE(s2.value(Key(0, 0)), uchar(255));   // tracked from cue 1
    QCOMPARE(s2.value(Key(1, 0)), uchar(50));    // changed in cue 2
    QCOMPARE(s2.value(Key(2, 0)), uchar(200));

    QVERIFY(e.go(0));
    QVERIFY(e.go(10));
    QMap<Key, uchar> out = e.tick(20);
    QCOMPARE(out.value(Key(0, 0)), uchar(255));
    QCOMPARE(out.value(Key(1, 0)), uchar(50));
    QVERIFY(!out.contains(Key(2, 0)));
}

void TheatreCueEngine_Test::splitFade()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 200}, {Key(1, 0), 0}}),
                cue("2", 1000, 4000, {{Key(0, 0), 0}, {Key(1, 0), 200}}) });
    e.go(0);
    e.tick(0);
    e.go(1000);

    QMap<Key, uchar> mid = e.tick(1500);   // 500ms into cue 2
    QCOMPARE(mid.value(Key(1, 0)), uchar(100));   // going up in 1s: half way
    QCOMPARE(mid.value(Key(0, 0)), uchar(175));   // going down in 4s: 1/8 of the way
    QCOMPARE(e.progress(1500), 12);

    QMap<Key, uchar> done = e.tick(5000);
    QCOMPARE(done.value(Key(1, 0)), uchar(200));
    QCOMPARE(done.value(Key(0, 0)), uchar(0));
    QCOMPARE(e.progress(5000), 100);
}

void TheatreCueEngine_Test::goBackGotoRelease()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 10}}),
                cue("2", 0, 0, {{Key(0, 0), 20}}),
                cue("3", 0, 0, {{Key(0, 0), 30}}) });
    QVERIFY(!e.isActive());
    QVERIFY(!e.back(0));
    QVERIFY(e.go(0));
    QCOMPARE(e.currentIndex(), 0);
    QVERIFY(e.gotoCue(2, 0));
    QCOMPARE(e.tick(0).value(Key(0, 0)), uchar(30));
    QVERIFY(!e.go(0));                // end of the list
    QVERIFY(e.back(0, 1000));
    QCOMPARE(e.currentIndex(), 1);
    QCOMPARE(e.tick(500).value(Key(0, 0)), uchar(25));
    QCOMPARE(e.tick(1000).value(Key(0, 0)), uchar(20));
    QVERIFY(!e.gotoCue(7, 0));

    e.release();
    QVERIFY(!e.isActive());
    QVERIFY(e.tick(2000).isEmpty());
}

void TheatreCueEngine_Test::follow()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 1000, 1000, {{Key(0, 0), 255}}, 500),   // auto after 1s fade + 0.5s
                cue("2", 0, 0, {{Key(0, 0), 50}}),
                cue("3", 0, 0, {{Key(0, 0), 0}}) });
    e.go(0);
    e.tick(1000);
    QCOMPARE(e.currentIndex(), 0);
    e.tick(1400);
    QCOMPARE(e.currentIndex(), 0);
    e.tick(1500);
    QCOMPARE(e.currentIndex(), 1);          // followed
    QCOMPARE(e.tick(1600).value(Key(0, 0)), uchar(50));
    e.tick(99999);
    QCOMPARE(e.currentIndex(), 1);          // cue 2 is manual
}

void TheatreCueEngine_Test::channelLeavingFadesOut()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 200}, {Key(5, 0), 100}}),
                cue("2", 0, 2000, {{Key(0, 0), 200}}) });
    e.go(0);
    e.tick(0);
    // going back from a tracked state to an earlier one that has fewer
    // channels: here going *to* cue 1 from a manual state with extra ones
    QVERIFY(e.gotoCue(1, 0));
    QMap<Key, uchar> out = e.tick(0);
    QCOMPARE(out.value(Key(5, 0)), uchar(100));   // tracked, still on

    e.setCues({ cue("1", 0, 2000, {{Key(0, 0), 200}}) });
    QVERIFY(e.gotoCue(0, 100));
    out = e.tick(1100);
    QCOMPARE(out.value(Key(5, 0)), uchar(50));    // fading out with fade-out time
    out = e.tick(2100);
    QVERIFY(!out.contains(Key(5, 0)));            // released at 0
    QCOMPARE(out.value(Key(0, 0)), uchar(200));
}

void TheatreCueEngine_Test::numbers()
{
    QVERIFY(TheatreCueEngine::numberLess("1", "1.5"));
    QVERIFY(TheatreCueEngine::numberLess("1.5", "2"));
    QVERIFY(TheatreCueEngine::numberLess("2", "10"));
    QVERIFY(!TheatreCueEngine::numberLess("10", "2"));
    QVERIFY(TheatreCueEngine::numberLess("99", "Final"));

    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {}), cue("2", 0, 0, {}), cue("10", 0, 0, {}) });
    QCOMPARE(e.insertIndex("1.5"), 1);
    QCOMPARE(e.insertIndex("0.5"), 0);
    QCOMPARE(e.insertIndex("11"), 3);
    QCOMPARE(e.insertIndex("2"), 2);     // after an equal number
    QCOMPARE(e.indexOf("10"), 2);
    QCOMPARE(e.indexOf("3"), -1);
}

void TheatreCueEngine_Test::notes()
{
    Cue c;
    c.number = "4.5";
    c.label = "Entrada|Ana";
    c.notes = "esperar\tpela deixa";
    Cue back;
    TheatreCueEngine::unpackNote(TheatreCueEngine::packNote(c), 0, back);
    QCOMPARE(back.number, QString("4.5"));
    QCOMPARE(back.label, QString("Entrada/Ana"));
    QCOMPARE(back.notes, QString("esperar pela deixa"));
    QCOMPARE(TheatreCueEngine::packNote(c), QString("4.5|Entrada/Ana|esperar pela deixa"));

    Cue plain;
    TheatreCueEngine::unpackNote("nota antiga", 6, plain);
    QCOMPARE(plain.number, QString("7"));
    QCOMPARE(plain.label, QString("nota antiga"));
}

void TheatreCueEngine_Test::delay()
{
    TheatreCueEngine e;
    Cue c2 = cue("2", 1000, 1000, {{Key(0, 0), 200}});
    c2.delayMs = 500;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 0}}), c2 });
    e.go(0); e.tick(0);
    e.go(1000);
    QCOMPARE(e.tick(1400).value(Key(0, 0)), uchar(0));     // still waiting
    QCOMPARE(e.tick(2000).value(Key(0, 0)), uchar(100));   // half of the fade
    QCOMPARE(e.tick(2500).value(Key(0, 0)), uchar(200));
    QCOMPARE(e.progress(2500), 100);

    // delay survives the note
    Cue back;
    TheatreCueEngine::unpackNote(TheatreCueEngine::packNote(c2), 0, back);
    QCOMPARE(back.delayMs, 500);
    QCOMPARE(back.notes, QString());
}

void TheatreCueEngine_Test::holdResume()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 1000, 1000, {{Key(0, 0), 200}}, 0), cue("2", 0, 0, {{Key(0, 0), 10}}) });
    e.go(0);
    QCOMPARE(e.tick(500).value(Key(0, 0)), uchar(100));
    e.pause(500);
    QVERIFY(e.isPaused());
    QCOMPARE(e.tick(5000).value(Key(0, 0)), uchar(100));   // frozen
    QCOMPARE(e.currentIndex(), 0);                          // no follow while held
    e.resume(5000);
    QCOMPARE(e.tick(5250).value(Key(0, 0)), uchar(150));   // continues from where it was
    e.tick(5500);
    e.tick(5501);
    QCOMPARE(e.currentIndex(), 1);                          // follow after the remaining fade
}

void TheatreCueEngine_Test::manualCrossfade()
{
    TheatreCueEngine e;
    e.setCues({ cue("1", 0, 0, {{Key(0, 0), 0}, {Key(1, 0), 200}}),
                cue("2", 9000, 9000, {{Key(0, 0), 200}, {Key(1, 0), 0}}, 0),
                cue("3", 0, 0, {{Key(0, 0), 50}}) });
    e.go(0); e.tick(0);
    e.setManualMode(true);
    e.go(10);
    QVERIFY(e.isManual());
    QCOMPARE(e.tick(99999).value(Key(0, 0)), uchar(0));     // time does nothing
    e.setManualLevel(50, 100000);
    QMap<Key, uchar> out = e.tick(100000);
    QCOMPARE(out.value(Key(0, 0)), uchar(100));
    QCOMPARE(out.value(Key(1, 0)), uchar(100));
    QCOMPARE(e.progress(100000), 50);
    QCOMPARE(e.currentIndex(), 1);                          // follow waits for the fader
    e.setManualLevel(100, 100000);
    QVERIFY(!e.isManual());
    e.setManualLevel(0, 100001);                            // pulling back does nothing
    QCOMPARE(e.tick(100001).value(Key(0, 0)), uchar(200));  // cue 2 complete, follow fires
    QCOMPARE(e.currentIndex(), 2);
    QVERIFY(!e.isManual());                                 // follow runs on time
    QCOMPARE(e.tick(100002).value(Key(0, 0)), uchar(50));
}

QTEST_APPLESS_MAIN(TheatreCueEngine_Test)

void TheatreCueEngine_Test::cascade()
{
    TheatreCueEngine::Cue c = cue("1", 1000, 1000, {{Key(1, 0), 200}, {Key(2, 0), 200}});
    c.fixtureDelayMs.insert(2, 1000);      // light 2 comes in 1 s after light 1
    TheatreCueEngine e;
    e.setCues({ c });
    QVERIFY(e.go(0));
    QMap<Key, uchar> out = e.tick(500);
    QCOMPARE(out.value(Key(1, 0)), uchar(100));
    QCOMPARE(out.value(Key(2, 0)), uchar(0));
    out = e.tick(1500);
    QCOMPARE(out.value(Key(1, 0)), uchar(200));
    QCOMPARE(out.value(Key(2, 0)), uchar(100));
    QCOMPARE(e.progress(1000), 50);          // the cue lasts 2 s
    out = e.tick(2100);
    QCOMPARE(out.value(Key(2, 0)), uchar(200));

    // stored in the step note and read back
    TheatreCueEngine::Cue back;
    TheatreCueEngine::unpackNote(TheatreCueEngine::packNote(c), 0, back);
    QCOMPARE(back.fixtureDelayMs.value(2), 1000);
    QCOMPARE(back.label, c.label);

    // quick fades (rehearsal) skip the cascade
    e.release();
    e.setQuickFades(true);
    e.go(0);
    QCOMPARE(e.tick(1).value(Key(2, 0)), uchar(200));
}
