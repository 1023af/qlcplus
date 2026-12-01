/*
  Q Light Controller Plus - Unit test
  webaccesslive_test.cpp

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

#include "webaccesslive_test.h"
#include "webaccesslive.h"
#include "inputoutputmap.h"
#include "qlcfixturemode.h"
#include "qlcfixturedef.h"
#include "qlccapability.h"
#include "qlcchannel.h"
#include "fixture.h"
#include "doc.h"

typedef QPair<quint32, quint32> Key;

static QLCChannel *makeChannel(const QString &name, QLCChannel::Group group,
                               QLCChannel::PrimaryColour colour = QLCChannel::NoColour)
{
    QLCChannel *ch = new QLCChannel();
    ch->setName(name);
    ch->setGroup(group);
    ch->setColour(colour);
    return ch;
}

static QLCCapability *makeCap(uchar min, uchar max, const QString &name,
                              QLCCapability::Preset preset = QLCCapability::Custom)
{
    QLCCapability *cap = new QLCCapability(min, max, name);
    cap->setPreset(preset);
    return cap;
}

/* Dimmer, Red, Green, Blue, Amber, Shutter (closed / open / strobe slow->fast) */
Fixture *WebAccessLive_Test::buildLed(quint32 address)
{
    QLCFixtureDef *def = new QLCFixtureDef();
    def->setManufacturer("Test");
    def->setModel("LED");

    QLCChannel *shutter = makeChannel("Shutter", QLCChannel::Shutter);
    shutter->addCapability(makeCap(0, 9, "Closed", QLCCapability::ShutterClose));
    shutter->addCapability(makeCap(10, 19, "Open", QLCCapability::ShutterOpen));
    shutter->addCapability(makeCap(20, 250, "Strobe slow to fast", QLCCapability::StrobeSlowToFast));

    QList<QLCChannel*> chans;
    chans << makeChannel("Dimmer", QLCChannel::Intensity)
          << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue)
          << makeChannel("Amber", QLCChannel::Intensity, QLCChannel::Amber)
          << shutter;

    QLCFixtureMode *mode = new QLCFixtureMode(def);
    mode->setName("6ch");
    for (int i = 0; i < chans.count(); i++)
    {
        def->addChannel(chans[i]);
        mode->insertChannel(chans[i], i);
    }
    def->addMode(mode);

    Fixture *fxi = new Fixture(m_doc);
    fxi->setAddress(address);
    fxi->setUniverse(0);
    fxi->setFixtureDefinition(def, mode);
    m_doc->addFixture(fxi);
    return fxi;
}

/* Plain dimmer: cannot strobe */
Fixture *WebAccessLive_Test::buildPar(quint32 address)
{
    Fixture *fxi = new Fixture(m_doc);
    fxi->setAddress(address);
    fxi->setUniverse(0);
    QLCFixtureDef *def = fxi->genericDimmerDef(1);
    fxi->setFixtureDefinition(def, fxi->genericDimmerMode(def, 1));
    m_doc->addFixture(fxi);
    return fxi;
}

void WebAccessLive_Test::init()
{
    m_doc = new Doc(this);
}

void WebAccessLive_Test::cleanup()
{
    delete m_doc;
    m_doc = nullptr;
}

void WebAccessLive_Test::strobeValuePresets()
{
    QLCChannel ch;
    ch.setGroup(QLCChannel::Shutter);
    ch.addCapability(makeCap(0, 9, "Closed", QLCCapability::ShutterClose));
    ch.addCapability(makeCap(20, 250, "Strobe", QLCCapability::StrobeSlowToFast));

    QCOMPARE(WebAccessLive::strobeValue(&ch, 0), 20);
    QCOMPARE(WebAccessLive::strobeValue(&ch, 255), 250);
    int mid = WebAccessLive::strobeValue(&ch, 128);
    QVERIFY(mid > 120 && mid < 150);

    QLCChannel fall;
    fall.setGroup(QLCChannel::Shutter);
    fall.addCapability(makeCap(100, 200, "Strobe", QLCCapability::StrobeFastToSlow));
    QCOMPARE(WebAccessLive::strobeValue(&fall, 0), 200);   // slowest
    QCOMPARE(WebAccessLive::strobeValue(&fall, 255), 100); // fastest
}

void WebAccessLive_Test::strobeValueByName()
{
    // old fixture definitions have no presets
    QLCChannel ch;
    ch.setName("Shutter");
    ch.setGroup(QLCChannel::Shutter);
    ch.addCapability(makeCap(0, 7, "Shutter open"));
    ch.addCapability(makeCap(8, 255, "Strobe effect"));
    QCOMPARE(WebAccessLive::strobeValue(&ch, 0), 8);

    // "Strobe" channel without capabilities: 0 = off, so never send 0
    QLCChannel bare;
    bare.setName("Strobe");
    bare.setGroup(QLCChannel::Effect);
    QCOMPARE(WebAccessLive::strobeValue(&bare, 0), 1);
    QCOMPARE(WebAccessLive::strobeValue(&bare, 200), 200);
}

void WebAccessLive_Test::strobeValueNotAShutter()
{
    QLCChannel dimmer;
    dimmer.setName("Dimmer");
    dimmer.setGroup(QLCChannel::Intensity);
    QCOMPARE(WebAccessLive::strobeValue(&dimmer, 128), -1);
    QCOMPARE(WebAccessLive::strobeValue(nullptr, 128), -1);
}

void WebAccessLive_Test::shutterOpen()
{
    QLCChannel ch;
    ch.setGroup(QLCChannel::Shutter);
    ch.addCapability(makeCap(0, 9, "Closed", QLCCapability::ShutterClose));
    ch.addCapability(makeCap(10, 19, "Open", QLCCapability::ShutterOpen));
    QCOMPARE(WebAccessLive::shutterOpenValue(&ch), 10);

    QLCChannel noInfo;
    noInfo.setGroup(QLCChannel::Shutter);
    QCOMPARE(WebAccessLive::shutterOpenValue(&noInfo), -1);
}

void WebAccessLive_Test::strobeCommand()
{
    Fixture *led = buildLed(0);
    Fixture *par = buildPar(10);
    WebAccessLive live(m_doc);

    QString reply = live.handleCommand(QStringList() << "strobe" << "1" << "255");
    QVERIFY(reply.startsWith("LIVE|state|"));
    QVERIFY(live.strobe());

    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));   // dimmer full
    QCOMPARE(v.value(Key(led->id(), 5)), uchar(250));   // fastest strobe
    QVERIFY(!v.contains(Key(led->id(), 1)));            // colour untouched
    QVERIFY(!v.contains(Key(par->id(), 0)));            // a par cannot strobe

    live.handleCommand(QStringList() << "strobe" << "0");
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::blinderCommand()
{
    Fixture *led = buildLed(0);
    Fixture *par = buildPar(10);
    WebAccessLive live(m_doc);

    live.handleCommand(QStringList() << "blinder" << "1");
    QMap<Key, uchar> v = live.computeValues();
    for (quint32 i = 0; i < 4; i++)                      // dimmer + RGB = white
        QCOMPARE(v.value(Key(led->id(), i)), uchar(255));
    QVERIFY(!v.contains(Key(led->id(), 4)));             // amber stays
    QCOMPARE(v.value(Key(led->id(), 5)), uchar(10));     // shutter open
    QCOMPARE(v.value(Key(par->id(), 0)), uchar(255));

    // strobe on top of blinder wins on the shutter
    live.handleCommand(QStringList() << "strobe" << "1" << "0");
    QCOMPARE(live.computeValues().value(Key(led->id(), 5)), uchar(20));
}

void WebAccessLive_Test::highlightAndTestChannel()
{
    Fixture *a = buildLed(0);
    Fixture *b = buildLed(10);
    WebAccessLive live(m_doc);

    live.handleCommand(QStringList() << "highlight" << QString::number(a->id()) << "1");
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(a->id(), 0)), uchar(255));
    QVERIFY(!v.contains(Key(b->id(), 0)));

    live.handleCommand(QStringList() << "channel" << QString::number(b->id()) << "4" << "77");
    QCOMPARE(live.computeValues().value(Key(b->id(), 4)), uchar(77));
    live.handleCommand(QStringList() << "channel" << QString::number(b->id()) << "4" << "-1");
    QVERIFY(!live.computeValues().contains(Key(b->id(), 4)));

    live.handleCommand(QStringList() << "highlight" << QString::number(a->id()) << "0");
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::releaseClearsEverything()
{
    Fixture *a = buildLed(0);
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "strobe" << "1");
    live.handleCommand(QStringList() << "blinder" << "1");
    live.handleCommand(QStringList() << "channel" << QString::number(a->id()) << "1" << "50");
    QVERIFY(!live.computeValues().isEmpty());

    live.handleCommand(QStringList() << "release");
    QVERIFY(!live.strobe());
    QVERIFY(!live.blinder());
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::blackoutGmBpm()
{
    WebAccessLive live(m_doc);
    InputOutputMap *io = m_doc->inputOutputMap();

    live.handleCommand(QStringList() << "blackout" << "1");
    QVERIFY(io->blackout());
    live.handleCommand(QStringList() << "blackoutToggle");
    QVERIFY(!io->blackout());

    live.handleCommand(QStringList() << "gm" << "100");
    QCOMPARE(io->grandMasterValue(), uchar(100));
    live.handleCommand(QStringList() << "gm" << "9999");
    QCOMPARE(io->grandMasterValue(), uchar(255));

    QString state = live.handleCommand(QStringList() << "bpm" << "128");
    QCOMPARE(io->beatGeneratorType(), InputOutputMap::Internal);
    QCOMPARE(state.split('|').at(4), QString("128"));

    QVERIFY(live.handleCommand(QStringList() << "nonsense").isEmpty());
    QVERIFY(live.handleCommand(QStringList()).isEmpty());
}

void WebAccessLive_Test::listsEscapeSeparators()
{
    Fixture *a = buildLed(0);
    a->setName("Left|Front");
    WebAccessLive live(m_doc);

    QString list = live.handleCommand(QStringList() << "fixtures");
    QStringList p = list.split('|');
    QCOMPARE(p.count(), 2 + 5);
    QCOMPARE(p.at(3), QString("Left/Front"));
    QCOMPARE(p.at(6), QString("1"));            // can strobe

    QString chans = live.handleCommand(QStringList() << "fxchannels" << QString::number(a->id()));
    QCOMPARE(chans.split('|').count(), 3 + 6 * 2);
    QVERIFY(live.handleCommand(QStringList() << "fxchannels" << "9999").isEmpty());
}

QTEST_MAIN(WebAccessLive_Test)
