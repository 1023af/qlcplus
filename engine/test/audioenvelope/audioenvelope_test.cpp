/*
  Q Light Controller Plus - Unit test
  audioenvelope_test.cpp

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

#include "audioenvelope_test.h"
#include "audioenvelope.h"

void AudioEnvelope_Test::defaultsArePassThrough()
{
    AudioEnvelope env;
    QVERIFY(env.isDefault());
    QCOMPARE(env.process(200, 20), uchar(200));
    QCOMPARE(env.process(10, 20), uchar(10));
    QCOMPARE(env.process(255, 0), uchar(255));
    QCOMPARE(env.process(0, 0), uchar(0));
}

void AudioEnvelope_Test::limits()
{
    AudioEnvelope env;
    env.setGain(1);
    QCOMPARE(env.gain(), AudioEnvelope::MinGain);
    env.setGain(10000);
    QCOMPARE(env.gain(), AudioEnvelope::MaxGain);
    env.setAttack(-5);
    QCOMPARE(env.attack(), 0);
    env.setRelease(999999);
    QCOMPARE(env.release(), AudioEnvelope::MaxTimeMs);
    QVERIFY(!env.isDefault());
}

void AudioEnvelope_Test::gain()
{
    AudioEnvelope env;
    env.setGain(200);
    QCOMPARE(env.process(50, 20), uchar(100));
    QCOMPARE(env.process(200, 20), uchar(255)); // clamped
    env.setGain(50);
    QCOMPARE(env.process(200, 20), uchar(100));
}

void AudioEnvelope_Test::attackSmoothsRise()
{
    AudioEnvelope env;
    env.setAttack(100);

    // one time constant -> ~63% of the way
    uchar v = env.process(255, 100);
    QVERIFY(v >= 158 && v <= 164);

    // keeps rising monotonically, never overshoots
    uchar prev = v;
    for (int i = 0; i < 50; i++)
    {
        uchar next = env.process(255, 20);
        QVERIFY(next >= prev);
        QVERIFY(next <= 255);
        prev = next;
    }
    QCOMPARE(prev, uchar(255));
}

void AudioEnvelope_Test::releaseSmoothsFall()
{
    AudioEnvelope env;
    env.setRelease(500);

    // attack is 0: instant rise
    QCOMPARE(env.process(255, 20), uchar(255));

    // short silence: still mostly lit (no strobe-like drop-out)
    uchar v = env.process(0, 20);
    QVERIFY(v > 240);

    // long silence: fades out
    for (int i = 0; i < 200; i++)
        v = env.process(0, 20);
    QCOMPARE(v, uchar(0));
}

void AudioEnvelope_Test::zeroElapsedKeepsLevel()
{
    AudioEnvelope env;
    env.setAttack(100);
    env.process(255, 100);
    uchar before = env.value();
    QCOMPARE(env.process(255, 0), before);
    env.reset();
    QCOMPARE(env.value(), uchar(0));
}

QTEST_APPLESS_MAIN(AudioEnvelope_Test)
