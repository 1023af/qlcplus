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
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

// processFaders() is protected: the test runs the universe tick by hand
#define protected public
#include "universe.h"
#undef protected
#include "webaccesslive_test.h"
#include "webaccesslive.h"
#include "audiolab.h"
#include "sequence.h"
#include "chaser.h"
#include "scene.h"
#include "scriptlighting.h"
#include "showsync.h"
#include "showfunction.h"
#include "track.h"
#include "audio.h"
#include "show.h"
#include "inputoutputmap.h"
#include "qlcfixturemode.h"
#include "qlcfixturedef.h"
#include "qlccapability.h"
#include "qlcchannel.h"
#include "fixture.h"
#include "doc.h"
#include "fixturegroup.h"
#include "scene.h"
#include "chaser.h"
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

/* field @a index of a "LIVE|state|..." message (0 = LIVE) */
static QString stateField(const QString &reply, int index)
{
    return reply.split('|').value(index);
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

static Fixture *buildCustom(Doc *doc, quint32 address, const QList<QLCChannel*> &chans)
{
    QLCFixtureDef *def = new QLCFixtureDef();
    def->setManufacturer("Test");
    def->setModel(QString("Custom %1").arg(address));
    QLCFixtureMode *mode = new QLCFixtureMode(def);
    mode->setName("mode");
    for (int i = 0; i < chans.count(); i++)
    {
        def->addChannel(chans[i]);
        mode->insertChannel(chans[i], i);
    }
    def->addMode(mode);
    Fixture *fxi = new Fixture(doc);
    fxi->setAddress(address);
    fxi->setUniverse(0);
    fxi->setFixtureDefinition(def, mode);
    doc->addFixture(fxi);
    return fxi;
}

void WebAccessLive_Test::colorRgbAndAmber()
{
    Fixture *led = buildLed(0);   // dimmer, R, G, B, amber, shutter
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "color" << "ff8000");
    QMap<Key, uchar> v = live.computeValues();
    QVERIFY(!v.contains(Key(led->id(), 0)));            // dimmer left to the show
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(128));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(0));
    QCOMPARE(v.value(Key(led->id(), 4)), uchar(0));     // amber off
    QVERIFY(!v.contains(Key(led->id(), 5)));            // shutter untouched
}

void WebAccessLive_Test::colorRgbw()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue)
          << makeChannel("White", QLCChannel::Intensity, QLCChannel::White);
    Fixture *fxi = buildCustom(m_doc, 0, chans);

    QMap<Key, uchar> v;
    QVERIFY(WebAccessLive::colorValues(fxi, QColor("#ffffff"), v));
    QCOMPARE(v.value(Key(fxi->id(), 0)), uchar(255));   // the RGB as it is, like QLC+
    QCOMPARE(v.value(Key(fxi->id(), 3)), uchar(255));   // plus the white LED for whites

    // a colour goes to the LEDs as it is: no white mixed in
    v.clear();
    WebAccessLive::colorValues(fxi, QColor("#ff9900"), v);
    QCOMPARE(v.value(Key(fxi->id(), 0)), uchar(255));
    QCOMPARE(v.value(Key(fxi->id(), 1)), uchar(0x99));
    QCOMPARE(v.value(Key(fxi->id(), 2)), uchar(0));
    QCOMPARE(v.value(Key(fxi->id(), 3)), uchar(0));
}

void WebAccessLive_Test::colorMacrosOff()
{
    // like the beamZ BT270: dimmer, strobe, RGBW, colour macros, auto/sound programs
    QLCChannel *macro = makeChannel("Colour", QLCChannel::Colour);
    macro->addCapability(makeCap(0, 9, "No function"));
    QLCCapability *red = makeCap(10, 29, "Red", QLCCapability::ColorMacro);
    red->setResource(0, QColor(Qt::red));
    macro->addCapability(red);
    QLCCapability *amber = makeCap(70, 89, "Amber", QLCCapability::ColorMacro);
    amber->setResource(0, QColor("#ffaa00"));
    macro->addCapability(amber);
    QLCChannel *programs = makeChannel("Colour Macro", QLCChannel::Effect);
    programs->addCapability(makeCap(0, 9, "No function"));
    programs->addCapability(makeCap(10, 69, "Auto Colour blending"));

    QList<QLCChannel*> chans;
    chans << makeChannel("Dimming", QLCChannel::Intensity)
          << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue)
          << makeChannel("White", QLCChannel::Intensity, QLCChannel::White)
          << macro << programs;
    Fixture *fxi = buildCustom(m_doc, 0, chans);

    QMap<Key, uchar> v;
    QVERIFY(WebAccessLive::colorValues(fxi, QColor("#ff9900"), v));
    QCOMPARE(v.value(Key(fxi->id(), 1)), uchar(255));
    QCOMPARE(v.value(Key(fxi->id(), 2)), uchar(0x99));
    QCOMPARE(v.value(Key(fxi->id(), 3)), uchar(0));
    QCOMPARE(v.value(Key(fxi->id(), 4)), uchar(0));
    QVERIFY(v.contains(Key(fxi->id(), 5)));
    QCOMPARE(v.value(Key(fxi->id(), 5)), uchar(0));    // macro off, not "Amber"
    QVERIFY(v.contains(Key(fxi->id(), 6)));
    QCOMPARE(v.value(Key(fxi->id(), 6)), uchar(0));    // no auto program
    QVERIFY(!v.contains(Key(fxi->id(), 0)));           // dimmer left to the level
}

void WebAccessLive_Test::colorCmyAndWheel()
{
    QLCChannel *wheel = makeChannel("Colour wheel", QLCChannel::Colour);
    QLCCapability *white = makeCap(0, 9, "White", QLCCapability::ColorMacro);
    white->setResource(0, QColor(Qt::white));
    QLCCapability *red = makeCap(10, 19, "Red", QLCCapability::ColorMacro);
    red->setResource(0, QColor(Qt::red));
    QLCCapability *blue = makeCap(20, 29, "Blue", QLCCapability::ColorMacro);
    blue->setResource(0, QColor(Qt::blue));
    wheel->addCapability(white);
    wheel->addCapability(red);
    wheel->addCapability(blue);

    QCOMPARE(WebAccessLive::wheelValue(wheel, QColor("#e01020")), 14);   // red slot
    QCOMPARE(WebAccessLive::wheelValue(wheel, QColor("#1010d0")), 24);   // blue slot
    QCOMPARE(WebAccessLive::wheelValue(nullptr, QColor(Qt::red)), -1);

    QList<QLCChannel*> chans;
    chans << makeChannel("Cyan", QLCChannel::Intensity, QLCChannel::Cyan)
          << makeChannel("Magenta", QLCChannel::Intensity, QLCChannel::Magenta)
          << makeChannel("Yellow", QLCChannel::Intensity, QLCChannel::Yellow)
          << wheel;
    Fixture *fxi = buildCustom(m_doc, 0, chans);
    QMap<Key, uchar> v;
    QVERIFY(WebAccessLive::colorValues(fxi, QColor(Qt::red), v));
    QCOMPARE(v.value(Key(fxi->id(), 0)), uchar(0));     // no cyan
    QCOMPARE(v.value(Key(fxi->id(), 1)), uchar(255));   // full magenta
    QCOMPARE(v.value(Key(fxi->id(), 2)), uchar(255));   // full yellow
    QCOMPARE(v.value(Key(fxi->id(), 3)), uchar(4));     // wheel on white: CMY makes the colour

    // a dimmer only fixture cannot show a colour
    Fixture *par = buildPar(100);
    v.clear();
    QVERIFY(!WebAccessLive::colorValues(par, QColor(Qt::red), v));
    QVERIFY(v.isEmpty());
}

void WebAccessLive_Test::colorReleaseAndState()
{
    buildLed(0);
    WebAccessLive live(m_doc);
    QString state = live.handleCommand(QStringList() << "color" << "#00ff00");
    QVERIFY(live.colorActive());
    QCOMPARE(state.split('|').at(8), QString("00ff00"));

    live.handleCommand(QStringList() << "color" << "off");
    QVERIFY(!live.colorActive());
    QVERIFY(live.computeValues().isEmpty());

    live.handleCommand(QStringList() << "color" << "0000ff");
    live.handleCommand(QStringList() << "release");
    QVERIFY(!live.colorActive());
    QCOMPARE(live.stateMessage().split('|').at(8), QString("off"));
}

void WebAccessLive_Test::softStrobeForParsOnly()
{
    Fixture *led = buildLed(0);       // has a strobe channel
    Fixture *par = buildPar(10);      // dimmer only
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *rgb = buildCustom(m_doc, 20, chans);   // RGB, no dimmer

    WebAccessLive live(m_doc);
    QVERIFY(live.computeSoftStrobeKeys().isEmpty());

    live.handleCommand(QStringList() << "strobe" << "1" << "128");
    QList<Key> keys = live.computeSoftStrobeKeys();
    QVERIFY(keys.contains(Key(par->id(), 0)));
    QVERIFY(keys.contains(Key(rgb->id(), 0)));
    QVERIFY(keys.contains(Key(rgb->id(), 2)));
    for (const Key &k : keys)
        QVERIFY(k.first != led->id());   // the LED uses its own strobe

    live.handleCommand(QStringList() << "strobe" << "0");
    QVERIFY(live.computeSoftStrobeKeys().isEmpty());
}

void WebAccessLive_Test::softStrobeTiming()
{
    QCOMPARE(WebAccessLive::softStrobeHz(0), 1.0);
    QCOMPARE(WebAccessLive::softStrobeHz(255), 12.0);

    // 1Hz: lit for the first 350ms of each second
    QVERIFY(WebAccessLive::softStrobeLit(0, 0));
    QVERIFY(WebAccessLive::softStrobeLit(300, 0));
    QVERIFY(!WebAccessLive::softStrobeLit(400, 0));
    QVERIFY(!WebAccessLive::softStrobeLit(999, 0));
    QVERIFY(WebAccessLive::softStrobeLit(1001, 0));

    // over 2 seconds at any speed it is both lit and dark
    for (int speed : {0, 64, 128, 255})
    {
        int lit = 0;
        for (int ms = 0; ms < 2000; ms += 20)
            lit += WebAccessLive::softStrobeLit(ms, uchar(speed)) ? 1 : 0;
        QVERIFY(lit > 10 && lit < 90);
    }
}

static Fixture *buildMover(Doc *doc, quint32 address)
{
    QList<QLCChannel*> chans;
    QLCChannel *pan = makeChannel("Pan", QLCChannel::Pan);
    QLCChannel *panFine = makeChannel("Pan fine", QLCChannel::Pan);
    panFine->setControlByte(QLCChannel::LSB);
    QLCChannel *tilt = makeChannel("Tilt", QLCChannel::Tilt);
    chans << pan << panFine << tilt << makeChannel("Dimmer", QLCChannel::Intensity);
    return buildCustom(doc, address, chans);
}

void WebAccessLive_Test::movePoints()
{
    // no movement: stays at the centre
    QCOMPARE(WebAccessLive::movePoint(WebAccessLive::MoveNone, 0.3, 0.4, 0.6, 1.0), QPointF(0.4, 0.6));

    // circle of size 1 around the centre: radius 0.5
    QPointF p0 = WebAccessLive::movePoint(WebAccessLive::MoveCircle, 0.0, 0.5, 0.5, 1.0);
    QVERIFY(qAbs(p0.x() - 1.0) < 1e-9 && qAbs(p0.y() - 0.5) < 1e-9);
    QPointF p1 = WebAccessLive::movePoint(WebAccessLive::MoveCircle, 0.25, 0.5, 0.5, 1.0);
    QVERIFY(qAbs(p1.x() - 0.5) < 1e-9 && qAbs(p1.y() - 1.0) < 1e-9);

    // always inside 0..1, even off-centre
    for (int mode : {WebAccessLive::MoveCircle, WebAccessLive::MoveEight, WebAccessLive::MoveWave})
        for (double c = 0; c < 2; c += 0.05)
        {
            QPointF p = WebAccessLive::movePoint(mode, c, 0.9, 0.1, 1.0);
            QVERIFY(p.x() >= 0 && p.x() <= 1 && p.y() >= 0 && p.y() <= 1);
        }
}

void WebAccessLive_Test::positionsAndFineChannels()
{
    QPointF pt;
    QVERIFY(WebAccessLive::positionPreset("centro", pt));
    QCOMPARE(pt, QPointF(0.5, 0.5));
    QVERIFY(!WebAccessLive::positionPreset("nowhere", pt));

    Fixture *mh = buildMover(m_doc, 0);
    QMap<Key, uchar> v;
    WebAccessLive::panTiltValues(mh, QPointF(0.5, 1.0), v);
    QCOMPARE(v.value(Key(mh->id(), 0)), uchar(0x80));   // 32768 >> 8
    QCOMPARE(v.value(Key(mh->id(), 1)), uchar(0x00));   // fine byte
    QCOMPARE(v.value(Key(mh->id(), 2)), uchar(255));
    QVERIFY(!v.contains(Key(mh->id(), 3)));             // dimmer untouched
}

void WebAccessLive_Test::movementCommand()
{
    Fixture *a = buildMover(m_doc, 0);
    Fixture *b = buildMover(m_doc, 10);
    buildPar(20);
    WebAccessLive live(m_doc);

    live.handleCommand(QStringList() << "pos" << "cima");
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(a->id(), 2)), uchar(qRound(0.3 * 65535) >> 8));

    // fan: the two heads point to different places
    live.handleCommand(QStringList() << "pos" << "leque");
    v = live.computeValues();
    QVERIFY(v.value(Key(a->id(), 0)) < v.value(Key(b->id(), 0)));

    // a movement replaces the static position and runs in dynamicValues()
    QString state = live.handleCommand(QStringList() << "move" << "circle" << "255" << "128" << "1");
    QCOMPARE(state.split('|').at(10), QString("circle"));
    QVERIFY(live.dynamicActive());
    QVERIFY(!live.computeValues().contains(Key(a->id(), 0)));
    QMap<Key, uchar> d0 = live.dynamicValues(0);
    QMap<Key, uchar> d1 = live.dynamicValues(700);
    QVERIFY(d0.contains(Key(a->id(), 0)) && d0.contains(Key(b->id(), 2)));
    QVERIFY(d0 != d1);                                   // it moves
    QVERIFY(d0.value(Key(a->id(), 0)) != d0.value(Key(b->id(), 0)));   // spread phase

    live.handleCommand(QStringList() << "move" << "none");
    QVERIFY(!live.dynamicActive());
    live.handleCommand(QStringList() << "pos" << "off");
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::dimFxLevels()
{
    // chase: one fixture at a time, moving on every beat
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxChase, 0.5, 0, 4), 1.0);
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxChase, 0.5, 1, 4), 0.0);
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxChase, 1.5, 1, 4), 1.0);
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxChase, 4.5, 0, 4), 1.0);

    // pulse: full on the beat, dark just before the next
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxPulse, 3.0, 0, 4), 1.0);
    QVERIFY(WebAccessLive::dimFxLevel(WebAccessLive::DimFxPulse, 3.95, 0, 4) < 0.01);

    // wave and random stay in range; random is stable inside a beat
    for (double b = 0; b < 8; b += 0.1)
        for (int i = 0; i < 6; i++)
        {
            double w = WebAccessLive::dimFxLevel(WebAccessLive::DimFxWave, b, i, 6);
            QVERIFY(w >= 0.0 && w <= 1.0);
        }
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxRandom, 2.1, 3, 6),
             WebAccessLive::dimFxLevel(WebAccessLive::DimFxRandom, 2.9, 3, 6));
    QCOMPARE(WebAccessLive::dimFxLevel(WebAccessLive::DimFxChase, 1.0, 0, 0), 0.0);
}

void WebAccessLive_Test::dimFxCommandAndPriority()
{
    Fixture *par = buildPar(0);
    Fixture *par2 = buildPar(5);
    WebAccessLive live(m_doc);

    QString state = live.handleCommand(QStringList() << "dimfx" << "chase" << "255" << "0");
    QCOMPARE(state.split('|').at(11), QString("chase"));
    QVERIFY(live.dynamicActive());
    QMap<Key, uchar> d = live.dynamicValues(0);
    QCOMPARE(d.value(Key(par->id(), 0)), uchar(255));
    QCOMPARE(d.value(Key(par2->id(), 0)), uchar(0));

    // strobe and blinder take over the dimmers
    live.handleCommand(QStringList() << "blinder" << "1");
    QVERIFY(live.dynamicValues(0).isEmpty());
    live.handleCommand(QStringList() << "blinder" << "0");
    QCOMPARE(live.dynamicValues(0).value(Key(par->id(), 0)), uchar(255));

    live.handleCommand(QStringList() << "release");
    QVERIFY(!live.dynamicActive());
    QCOMPARE(live.stateMessage().split('|').at(11), QString("none"));
}

void WebAccessLive_Test::groupsSelection()
{
    Fixture *front1 = buildLed(0);
    Fixture *front2 = buildLed(10);
    Fixture *back = buildLed(20);

    FixtureGroup *grp = new FixtureGroup(m_doc);
    grp->setName("Frente|A");
    grp->setSize(QSize(2, 1));
    m_doc->addFixtureGroup(grp);
    grp->assignFixture(front1->id());
    grp->assignFixture(front2->id());

    WebAccessLive live(m_doc);
    QStringList g = live.handleCommand(QStringList() << "groups").split('|');
    QCOMPARE(g.count(), 2 + 3);
    QCOMPARE(g.at(3), QString("Frente/A"));
    QCOMPARE(g.at(4), QString("%1,%2").arg(front1->id()).arg(front2->id()));

    // red on the front group only
    QString state = live.handleCommand(QStringList() << "select" << g.at(4));
    QCOMPARE(state.split('|').at(12), g.at(4));
    live.handleCommand(QStringList() << "color" << "ff0000");

    // then blue on the back one: the front stays red
    live.handleCommand(QStringList() << "select" << QString::number(back->id()));
    live.handleCommand(QStringList() << "color" << "0000ff");
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(front1->id(), 1)), uchar(255));   // front red
    QCOMPARE(v.value(Key(front1->id(), 3)), uchar(0));
    QCOMPARE(v.value(Key(back->id(), 1)), uchar(0));       // back blue
    QCOMPARE(v.value(Key(back->id(), 3)), uchar(255));

    // colour off on the back only
    live.handleCommand(QStringList() << "color" << "off");
    v = live.computeValues();
    QVERIFY(!v.contains(Key(back->id(), 3)));
    QCOMPARE(v.value(Key(front2->id(), 1)), uchar(255));
    QCOMPARE(live.stateMessage().split('|').at(8), QString("off"));   // selection = back
    live.handleCommand(QStringList() << "select" << g.at(4));
    QCOMPARE(live.stateMessage().split('|').at(8), QString("ff0000"));
    live.handleCommand(QStringList() << "select" << "all");
    QCOMPARE(live.stateMessage().split('|').at(8), QString("ff0000"));
    live.handleCommand(QStringList() << "select" << QString("%1,%2").arg(front1->id()).arg(back->id()));
    QCOMPARE(live.stateMessage().split('|').at(8), QString("mix"));
    live.handleCommand(QStringList() << "select" << QString::number(back->id()));

    // strobe only on the back, dimmer chase only on the front
    live.handleCommand(QStringList() << "strobe" << "1" << "255");
    live.handleCommand(QStringList() << "select" << g.at(4));
    live.handleCommand(QStringList() << "dimfx" << "chase" << "0" << "0");
    v = live.computeValues();
    QCOMPARE(v.value(Key(back->id(), 5)), uchar(250));
    QVERIFY(!v.contains(Key(front1->id(), 5)));
    QMap<Key, uchar> d = live.dynamicValues(0);
    QVERIFY(d.contains(Key(front1->id(), 0)));
    QVERIFY(!d.contains(Key(back->id(), 0)));

    // all + bogus ids
    state = live.handleCommand(QStringList() << "select" << "all");
    QCOMPARE(state.split('|').at(12), QString("all"));
    live.handleCommand(QStringList() << "select" << "9999,abc");
    QVERIFY(live.selection().isEmpty());

    live.handleCommand(QStringList() << "release");
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::storeScene()
{
    Fixture *led = buildLed(0);
    Fixture *mh = buildMover(m_doc, 10);
    WebAccessLive live(m_doc);

    // a dark stage has nothing to store
    QCOMPARE(live.handleCommand(QStringList() << "store" << "Nada"), QString("LIVE|stored|0|0"));

    live.handleCommand(QStringList() << "color" << "00ff00");
    live.handleCommand(QStringList() << "pos" << "centro");
    QStringList r = live.handleCommand(QStringList() << "store" << "Verde|centro").split('|');
    QCOMPARE(r.at(1), QString("stored"));
    Scene *scene = qobject_cast<Scene*>(m_doc->function(r.at(2).toUInt()));
    QVERIFY(scene != nullptr);
    QCOMPARE(scene->name(), QString("Verde|centro"));
    QCOMPARE(scene->value(led->id(), 2), uchar(255));    // green
    QCOMPARE(scene->value(led->id(), 1), uchar(0));
    QCOMPARE(scene->value(mh->id(), 0), uchar(0x80));    // pan centre
    QCOMPARE(r.at(3).toInt(), scene->values().count());

    // a running movement is frozen into the scene
    live.handleCommand(QStringList() << "move" << "circle" << "255" << "255" << "0");
    r = live.handleCommand(QStringList() << "store").split('|');
    Scene *frozen = qobject_cast<Scene*>(m_doc->function(r.at(2).toUInt()));
    QVERIFY(frozen != nullptr);
    QVERIFY(frozen->name().startsWith("Live "));
    QVERIFY(frozen->values().count() >= scene->values().count());
}

void WebAccessLive_Test::theatreCues()
{
    Fixture *a = buildPar(0);
    Fixture *b = buildPar(5);
    WebAccessLive live(m_doc);
    auto cmd = [&live](const QStringList &c) { return live.handleCommand(c); };

    QStringList created = cmd({"cuenew", "Hamlet"}).split('|');
    QCOMPARE(created.at(1), QString("cuelist"));
    QString cid = created.at(2);
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(cid.toUInt()));
    QVERIFY(chaser != nullptr);
    QCOMPARE(chaser->name(), QString("Hamlet"));

    // cue 1: A at 200
    cmd({"channel", QString::number(a->id()), "0", "200"});
    QStringList list = cmd({"cuerecord", cid, "1", "Abertura", "2000", "3000", "", "luz geral"}).split('|');
    QCOMPARE(list.count(), 3 + 7);
    QCOMPARE(list.at(3), QString("1"));
    QCOMPARE(list.at(4), QString("Abertura"));
    QCOMPARE(list.at(5), QString("2000"));
    QCOMPARE(list.at(7), QString("-1"));
    QCOMPARE(list.at(8), QString("luz geral"));

    // cue 2: B comes in, A unchanged -> tracking stores only B
    cmd({"channel", QString::number(b->id()), "0", "150"});
    cmd({"cuerecord", cid, "2", "Entra Ofélia", "0", "0", "", ""});
    QVector<TheatreCueEngine::Cue> cues = live.loadCues(cid.toUInt());
    QCOMPARE(cues.count(), 2);
    QCOMPARE(cues[1].values.count(), 1);
    QCOMPARE(cues[1].values.value(Key(b->id(), 0)), uchar(150));

    // cue 1.5 recorded later goes in between, with a follow
    cmd({"channel", QString::number(a->id()), "0", "100"});
    cmd({"cuerecord", cid, "1.5", "", "0", "0", "500", ""});
    cues = live.loadCues(cid.toUInt());
    QCOMPARE(cues.count(), 3);
    QCOMPARE(cues[1].number, QString("1.5"));
    QCOMPARE(cues[1].followMs, 500);
    QCOMPARE(chaser->steps().at(1).hold, uint(500));
    QCOMPARE(chaser->steps().at(2).hold, Function::infiniteSpeed());

    // playback
    cmd({"release"});
    QStringList st = cmd({"cuego", cid}).split('|');
    QCOMPARE(st.at(1), QString("cuestate"));
    QCOMPARE(st.at(2), cid);
    QCOMPARE(st.at(3), QString("0"));
    QCOMPARE(live.cueIndex(), 0);
    cmd({"cuegoto", cid, "2"});
    QCOMPARE(live.cueIndex(), 2);
    cmd({"cueback", cid});
    QCOMPARE(live.cueIndex(), 1);
    cmd({"cuerelease"});
    QCOMPARE(live.cueIndex(), -1);

    // edit cue 2 -> 0.5 moves it to the top
    list = cmd({"cueedit", cid, "2", "0.5", "Pré-show", "1000", "1000", "", "nota"}).split('|');
    QCOMPARE(list.at(3), QString("0.5"));
    QCOMPARE(list.at(4), QString("Pré-show"));

    // re-record cue 1 merges into its scene
    cmd({"channel", QString::number(b->id()), "0", "77"});
    int idx = live.recordCue(cid.toUInt(), "1", "Abertura", 2000, 3000, -1, "");
    QCOMPARE(idx, 1);
    QCOMPARE(live.loadCues(cid.toUInt()).count(), 3);

    // delete removes the step and its own scene
    quint32 sceneId = chaser->steps().at(0).fid;
    cmd({"cuedelete", cid, "0"});
    QCOMPARE(chaser->stepsCount(), 2);
    QVERIFY(m_doc->function(sceneId) == nullptr);

    // the cue list survives a project save + load
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly | QIODevice::Text);
    QXmlStreamWriter writer(&buffer);
    QVERIFY(chaser->saveXML(&writer));
    writer.setDevice(nullptr);
    buffer.close();
    buffer.open(QIODevice::ReadOnly | QIODevice::Text);
    QXmlStreamReader reader(&buffer);
    reader.readNextStartElement();
    Chaser *loaded = new Chaser(m_doc);
    QVERIFY(loaded->loadXML(reader));
    QVERIFY(m_doc->addFunction(loaded));
    QVector<TheatreCueEngine::Cue> again = live.loadCues(loaded->id());
    QVector<TheatreCueEngine::Cue> orig = live.loadCues(cid.toUInt());
    QCOMPARE(again.count(), orig.count());
    for (int i = 0; i < orig.count(); i++)
    {
        QCOMPARE(again[i].number, orig[i].number);
        QCOMPARE(again[i].label, orig[i].label);
        QCOMPARE(again[i].fadeInMs, orig[i].fadeInMs);
        QCOMPARE(again[i].followMs, orig[i].followMs);
        QCOMPARE(again[i].values, orig[i].values);
    }

    // bad input
    QVERIFY(cmd({"cuego", "9999"}).isEmpty());
    QCOMPARE(live.recordCue(9999, "1", "", 0, 0, -1, ""), -1);
    QCOMPARE(live.recordCue(cid.toUInt(), " ", "", 0, 0, -1, ""), -1);
}

void WebAccessLive_Test::theatreExtras()
{
    Fixture *a = buildPar(0);
    Fixture *b = buildLed(5);
    a->setName("Par A");
    b->setName("Led B");
    WebAccessLive live(m_doc);
    auto cmd = [&live](const QStringList &c) { return live.handleCommand(c); };
    QString cid = cmd({"cuenew", "Dança"}).split('|').at(2);

    cmd({"channel", QString::number(a->id()), "0", "100"});
    cmd({"cuerecord", cid, "1", "Um", "0", "0", "", "", "250"});
    cmd({"channel", QString::number(a->id()), "0", "200"});
    cmd({"cuerecord", cid, "2", "Dois", "0", "0", "", ""});
    cmd({"channel", QString::number(a->id()), "0", "-1"});
    QCOMPARE(live.loadCues(cid.toUInt()).at(0).delayMs, 250);

    // blind preview of cue 2: A tracked at 200, own change
    QStringList info = cmd({"cueinfo", cid, "1"}).split('|');
    QCOMPARE(info.at(1), QString("cueinfo"));
    // the cue holds the whole stage: A plus every channel of B (at 0)
    QCOMPARE((info.count() - 4) % 4, 0);
    QCOMPARE((info.count() - 4) / 4, int(a->channels() + b->channels()));
    bool foundA = false;
    for (int i = 4; i + 3 < info.count(); i += 4)
    {
        if (info.at(i) == a->name())
        {
            QCOMPARE(info.at(i + 2), QString("200"));
            QCOMPARE(info.at(i + 3), QString("1"));   // own change of cue 2
            foundA = true;
        }
        else
        {
            QCOMPARE(info.at(i + 2), QString("0"));
            QCOMPARE(info.at(i + 3), QString("0"));   // tracked from cue 1
        }
    }
    QVERIFY(foundA);
    QVERIFY(cmd({"cueinfo", cid, "9"}).isEmpty());

    // GOTO by number, unknown number reports an error
    QStringList st = cmd({"cuegotonum", cid, "2"}).split('|');
    QCOMPARE(st.at(3), QString("1"));
    QCOMPARE(cmd({"cuegotonum", cid, "7.5"}), QString("LIVE|cueerror|%1").arg(cid));

    // double GO protection
    cmd({"cuerelease"});
    cmd({"cuego", cid});
    QVERIFY(cmd({"cuego", cid}).isEmpty());
    QCOMPARE(live.cueIndex(), 0);

    // hold / manual flags in the state
    st = cmd({"cuehold"}).split('|');
    QCOMPARE(st.at(5), QString("1"));
    st = cmd({"cuehold"}).split('|');
    QCOMPARE(st.at(5), QString("0"));
    st = cmd({"cuemanualmode", "1"}).split('|');
    QCOMPARE(st.at(6), QString("1"));
    cmd({"cuemanualmode", "0"});

    // UPDATE: change the cue on stage from the Live programmer
    cmd({"channel", QString::number(b->id()), "1", "123"});
    cmd({"cueupdate", cid});
    QVector<TheatreCueEngine::Cue> cues = live.loadCues(cid.toUInt());
    QCOMPARE(cues.at(0).values.value(Key(b->id(), 1)), uchar(123));
    QCOMPARE(cues.at(0).delayMs, 250);                  // times kept
    cmd({"cuerelease"});
    QCOMPARE(cmd({"cueupdate", cid}), QString("LIVE|cueerror|%1").arg(cid));

    // work light: everything full, strobe off
    cmd({"release"});
    cmd({"strobe", "1", "255"});
    st = cmd({"cueworklight", "1"}).split('|');
    QCOMPARE(st.at(8), QString("1"));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(a->id(), 0)), uchar(255));
    QCOMPARE(v.value(Key(b->id(), 5)), uchar(10));      // shutter open, not strobing
    QVERIFY(live.computeSoftStrobeKeys().isEmpty());
    cmd({"cueworklight", "0"});
    QCOMPARE(live.computeValues().value(Key(b->id(), 5)), uchar(250));
}

void WebAccessLive_Test::stageAndScript()
{
    WebAccessLive live(m_doc);
    QCOMPARE(live.handleCommand({"stageget"}), QString("LIVE|stageload|{}"));

    // the JSON is split on '|' by the web socket layer
    QString json = "{\"zones\":[{\"name\":\"Escadas | cima\",\"x\":0.1}]}";
    QStringList args = QStringList() << "stageset" << json.split('|');
    QString reply = live.handleCommand(args);
    QVERIFY(reply.startsWith("LIVE|stage|"));
    QVERIFY(m_doc->extraData("live.stage").contains("Escadas | cima"));
    QVERIFY(live.handleCommand({"stageget"}).contains("Escadas | cima"));

    QCOMPARE(live.handleCommand({"stageset", "not json"}), QString("LIVE|stageerror"));
    QCOMPARE(live.handleCommand({"stageset", "[1,2]"}), QString("LIVE|stageerror"));
    QString huge = "{\"x\":\"" + QString(600 * 1024, 'a') + "\"}";
    QCOMPARE(live.handleCommand({"stageset", huge}), QString("LIVE|stageerror"));

    // script: bigger limit, separate key; "{}" clears it
    reply = live.handleCommand({"scriptset", "{\"text\":\"ACTO I\\nCena 1\",\"notes\":[]}"});
    QVERIFY(reply.startsWith("LIVE|script|"));
    QVERIFY(m_doc->extraData("live.script").contains("ACTO I"));
    live.handleCommand({"scriptset", "{}"});
    QVERIFY(m_doc->extraData("live.script").isEmpty());
    QVERIFY(!m_doc->extraData("live.stage").isEmpty());
}

void WebAccessLive_Test::diagnosticsAndMonitor()
{
    Fixture *a = buildLed(0);        // channels 1-6
    Fixture *b = buildLed(3);        // 4-9: overlaps A -> refused by Doc
    Fixture *c = buildLed(500);      // 501-506: fine
    Q_UNUSED(a) Q_UNUSED(b) Q_UNUSED(c)
    m_doc->inputOutputMap()->setBlackout(true);

    WebAccessLive live(m_doc);
    QString msg = live.handleCommand({"diag"});
    QVERIFY(msg.startsWith("LIVE|diag|"));
    QJsonObject root = QJsonDocument::fromJson(msg.mid(10).toUtf8()).object();
    QCOMPARE(root.value("fixtures").toArray().count(), 2);
    QVERIFY(root.value("universes").toArray().count() >= 1);
    QCOMPARE(root.value("universes").toArray().at(0).toObject().value("fixtures").toInt(), 2);

    QString all;
    for (const QJsonValue &p : root.value("problems").toArray())
        all += p.toObject().value("text").toString() + "\n";
    QVERIFY2(all.contains("nenhuma saída"), qPrintable(all));      // no output patched in tests
    QVERIFY2(all.contains("BLACKOUT"), qPrintable(all));
    QVERIFY2(!all.contains("sobrepostos"), qPrintable(all));        // Doc already refuses overlaps

    // DMX monitor: 512 values as hex
    QStringList d = live.handleCommand({"dmx", "0"}).split('|');
    QCOMPARE(d.at(1), QString("dmx"));
    QCOMPARE(d.at(3).size(), 1024);
    QVERIFY(live.handleCommand({"dmx", "999"}).isEmpty());
}

void WebAccessLive_Test::fixtureLevelAndColor()
{
    Fixture *led = buildLed(0);    // dimmer, R, G, B, amber, shutter
    Fixture *par = buildPar(20);   // no dimmer
    WebAccessLive live(m_doc);
    const QString ledId = QString::number(led->id());
    const QString parId = QString::number(par->id());

    // colour on one fixture only, the other untouched
    QString reply = live.handleCommand(QStringList() << "fxset" << ledId << "color" << "ff0000");
    QVERIFY(reply.startsWith("LIVE|looks|"));
    QVERIFY(reply.contains(QString("|%1|ff0000|-1|").arg(ledId)));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));
    QVERIFY(!v.contains(Key(par->id(), 0)));

    // level with a dimmer: dimmer channel, colour kept
    live.handleCommand(QStringList() << "fxset" << ledId << "level" << "128");
    v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(128));
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));

    // level without a dimmer: white scaled
    live.handleCommand(QStringList() << "fxset" << parId << "level" << "51");
    v = live.computeValues();
    QCOMPARE(v.value(Key(par->id(), 0)), uchar(51));

    // release one fixture
    reply = live.handleCommand(QStringList() << "fxset" << ledId << "release");
    QVERIFY(reply.contains(QString("|%1|-|-1|").arg(ledId)));
    v = live.computeValues();
    QVERIFY(!v.contains(Key(led->id(), 0)));
    QCOMPARE(v.value(Key(par->id(), 0)), uchar(51));

    // RGB without a dimmer: the colour is scaled
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *rgb = buildCustom(m_doc, 40, chans);
    const QString rgbId = QString::number(rgb->id());
    live.handleCommand(QStringList() << "fxset" << rgbId << "level" << "128");
    v = live.computeValues();
    QCOMPARE(v.value(Key(rgb->id(), 0)), uchar(128));
    QCOMPARE(v.value(Key(rgb->id(), 2)), uchar(128));
    live.handleCommand(QStringList() << "fxset" << rgbId << "color" << "0000ff");
    v = live.computeValues();
    QCOMPARE(v.value(Key(rgb->id(), 0)), uchar(0));
    QCOMPARE(v.value(Key(rgb->id(), 2)), uchar(128));

    // release all clears the levels too
    live.handleCommand(QStringList() << "release");
    QVERIFY(live.computeValues().isEmpty());
}

void WebAccessLive_Test::fixtureEffectsAndFades()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *rgb = buildCustom(m_doc, 0, chans);
    Fixture *led = buildLed(10);      // dimmer, R, G, B, amber, shutter
    WebAccessLive live(m_doc);
    const QString rgbId = QString::number(rgb->id());

    typedef WebAccessLive::FxLook Look;
    QMap<Key, uchar> v;

    // transition: half way between black and full red
    Look fade;
    fade.color = QColor(255, 0, 0);
    fade.level = 255;
    fade.fromColor = QColor(255, 0, 0);
    fade.fromLevel = 0;
    fade.fadeStart = 0;
    fade.fadeMs = 1000;
    WebAccessLive::fxLookValues(rgb, fade, 0.5, v);
    QVERIFY(qAbs(int(v.value(Key(rgb->id(), 0))) - 128) <= 1);
    v.clear();
    WebAccessLive::fxLookValues(rgb, fade, 2.0, v);
    QCOMPARE(v.value(Key(rgb->id(), 0)), uchar(255));

    // strobe: lit then dark within one period
    Look strobe;
    strobe.color = QColor(Qt::white);
    strobe.level = 255;
    strobe.effect = WebAccessLive::FxStrobe;
    strobe.speed = 0;                 // 2 flashes per second
    v.clear();
    WebAccessLive::fxLookValues(led, strobe, 0.0, v);
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));   // dimmer
    v.clear();
    WebAccessLive::fxLookValues(led, strobe, 0.4, v);
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(0));

    // police: red, then blue half a cycle later
    Look police;
    police.effect = WebAccessLive::FxPolice;
    police.speed = 0;                 // 0.2 cycles per second
    v.clear();
    WebAccessLive::fxLookValues(rgb, police, 0.0, v);
    QCOMPARE(v.value(Key(rgb->id(), 0)), uchar(255));
    QCOMPARE(v.value(Key(rgb->id(), 2)), uchar(0));
    v.clear();
    WebAccessLive::fxLookValues(rgb, police, 3.0, v);
    QCOMPARE(v.value(Key(rgb->id(), 0)), uchar(0));
    QCOMPARE(v.value(Key(rgb->id(), 2)), uchar(255));

    // rainbow and fire always give some colour, candle stays warm
    for (int fx : { int(WebAccessLive::FxRainbow), int(WebAccessLive::FxFire), int(WebAccessLive::FxCandle) })
    {
        Look l;
        l.effect = fx;
        v.clear();
        WebAccessLive::fxLookValues(rgb, l, 1.3, v);
        QVERIFY(v.value(Key(rgb->id(), 0)) + v.value(Key(rgb->id(), 1)) + v.value(Key(rgb->id(), 2)) > 0);
        if (fx == WebAccessLive::FxCandle)
            QVERIFY(v.value(Key(rgb->id(), 0)) > v.value(Key(rgb->id(), 2)));
    }

    // commands: effect, look and release, reported by "looks"
    QString reply = live.handleCommand(QStringList() << "fxset" << rgbId << "effect" << "3" << "200");
    QVERIFY(reply.startsWith("LIVE|looks|0|"));
    QVERIFY(reply.contains(QString("|%1|-|-1|C|3|200").arg(rgbId)));
    QVERIFY(live.dynamicActive());

    live.handleCommand(QStringList() << "fxfade" << "1500");
    reply = live.handleCommand(QStringList() << "fxset" << rgbId << "look" << "00ff00" << "128" << "0" << "");
    QVERIFY(reply.startsWith("LIVE|looks|1500|"));
    QVERIFY(reply.contains(QString("|%1|00ff00|128|C|0|128").arg(rgbId)));
    QVERIFY(live.dynamicActive());     // the transition is running

    live.handleCommand(QStringList() << "fxset" << rgbId << "release");
    live.handleCommand(QStringList() << "fxfade" << "0");
    QVERIFY(!live.dynamicActive());

    // memories are stored in the project and sent to every tablet
    reply = live.handleCommand(QStringList() << "memset" << "{\"list\":[{\"name\":\"Azul\"}]}");
    QVERIFY(reply.startsWith("LIVE|mem|"));
    QVERIFY(live.handleCommand(QStringList() << "memget").contains("Azul"));
}

static QStringList cmdReply(WebAccessLive &live, const QString &line)
{
    return live.handleCommand(QStringList() << "cmdline" << line).split('|');
}

void WebAccessLive_Test::commandLineSelectionAndLevels()
{
    Fixture *a = buildPar(0);     // fixture 1 (generic dimmer)
    Fixture *b = buildPar(1);     // fixture 2
    Fixture *c = buildPar(2);     // fixture 3
    Fixture *d = buildPar(3);     // fixture 4
    a->setName("Par A");
    WebAccessLive live(m_doc);

    QStringList r = cmdReply(live, "Fixture 1 Thru 3 At 50");
    QCOMPARE(r.at(1), QString("cmd"));
    QCOMPARE(r.at(2), QString("ok"));
    QCOMPARE(r.at(4), QString("%1,%2,%3").arg(a->id()).arg(b->id()).arg(c->id()));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(a->id(), 0)), uchar(128));
    QCOMPARE(v.value(Key(c->id(), 0)), uchar(128));
    QVERIFY(!v.contains(Key(d->id(), 0)));

    // aliases, + and -, Full
    r = cmdReply(live, "f 1 t 4 - 2 @ full");
    QCOMPARE(r.at(2), QString("ok"));
    v = live.computeValues();
    QCOMPARE(v.value(Key(d->id(), 0)), uchar(255));
    QCOMPARE(v.value(Key(b->id(), 0)), uchar(128));   // not in the selection

    // At on the current selection, relative
    cmdReply(live, "At -50");
    QCOMPARE(live.computeValues().value(Key(a->id(), 0)), uchar(128));
    // by name, then add one more
    cmdReply(live, "Clear; Fixture \"Par A\"; + Fixture 2; At 10");
    v = live.computeValues();
    QCOMPARE(v.value(Key(a->id(), 0)), uchar(26));
    QCOMPARE(v.value(Key(b->id(), 0)), uchar(26));

    // Off releases the selection only, Release everything
    cmdReply(live, "Fixture 1 Off");
    QVERIFY(!live.computeValues().contains(Key(a->id(), 0)));
    QVERIFY(live.computeValues().contains(Key(c->id(), 0)));
    r = cmdReply(live, "Release");
    QCOMPARE(r.at(2), QString("ok"));
    QVERIFY(live.computeValues().isEmpty());

    // grand master and blackout reach the real output map
    cmdReply(live, "Master 40");
    QCOMPARE(int(m_doc->inputOutputMap()->grandMasterValue()), 102);
    cmdReply(live, "Blackout On");
    QVERIFY(m_doc->inputOutputMap()->blackout());
    cmdReply(live, "bo");
    QVERIFY(!m_doc->inputOutputMap()->blackout());
}

void WebAccessLive_Test::commandLineColorEffectPark()
{
    Fixture *led = buildLed(0);    // fixture 1: dimmer, R, G, B, amber, shutter
    WebAccessLive live(m_doc);

    QStringList r = cmdReply(live, "Fixture 1 Color Azul");
    QCOMPARE(r.at(2), QString("ok"));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(255));   // blue
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(0));
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));   // a colour alone gets light

    cmdReply(live, "Color #ff0000 At 20");
    v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(51));

    r = cmdReply(live, "Effect Fogo 80");
    QCOMPARE(r.at(2), QString("ok"));
    QVERIFY(live.handleCommand(QStringList() << "looks").contains(QString("|%1|ff0000|51|").arg(led->id())));
    QVERIFY(live.handleCommand(QStringList() << "looks").contains(QString("|5|204")));
    QVERIFY(live.dynamicActive());
    cmdReply(live, "Effect None");
    QVERIFY(!live.dynamicActive());

    // Park freezes the channels at what is on stage, Unpark lets them go
    r = cmdReply(live, "Park");
    QCOMPARE(r.at(2), QString("ok"));
    cmdReply(live, "Off");
    v = live.computeValues();
    QVERIFY(v.contains(Key(led->id(), 0)));    // still held by the park
    cmdReply(live, "Unpark");
    QVERIFY(live.computeValues().isEmpty());

    // memories: store then recall by number and by name
    cmdReply(live, "Fixture 1 Color Verde At Full");
    r = cmdReply(live, "Store Memory \"Verde\"");
    QCOMPARE(r.at(2), QString("ok"));
    cmdReply(live, "Release");
    QVERIFY(live.computeValues().isEmpty());
    r = cmdReply(live, "Memory 1");
    QCOMPARE(r.at(2), QString("ok"));
    QCOMPARE(live.computeValues().value(Key(led->id(), 2)), uchar(255));
    cmdReply(live, "Release");
    QCOMPARE(cmdReply(live, "Memory Verde").at(2), QString("ok"));
    QCOMPARE(live.computeValues().value(Key(led->id(), 2)), uchar(255));
}

void WebAccessLive_Test::commandLineCuesMacrosVariables()
{
    Fixture *a = buildPar(0);
    WebAccessLive live(m_doc);

    // no theatre list yet
    QCOMPARE(cmdReply(live, "Go").at(2), QString("error"));
    QString cid = live.handleCommand(QStringList() << "cuenew" << "Peça").split('|').at(2);
    live.handleCommand(QStringList() << "cuego" << cid);

    // Store Cue records the stage into the active list
    cmdReply(live, "Fixture 1 At 70");
    QStringList r = cmdReply(live, "Store Cue 1 \"Abre\" Fade 1");
    QCOMPARE(r.at(2), QString("ok"));
    cmdReply(live, "Fixture 1 At 20; Store Cue 2");
    QVector<TheatreCueEngine::Cue> cues = live.loadCues(cid.toUInt());
    QCOMPARE(cues.count(), 2);
    QCOMPARE(cues.at(0).label, QString("Abre"));
    QCOMPARE(cues.at(0).fadeInMs, 1000);
    QCOMPARE(cues.at(0).values.value(Key(a->id(), 0)), uchar(179));
    QCOMPARE(cues.at(1).values.value(Key(a->id(), 0)), uchar(51));
    QCOMPARE(cmdReply(live, "Goto Cue 2").at(2), QString("ok"));
    QCOMPARE(cmdReply(live, "Goto Cue 9").at(2), QString("error"));

    // variables
    QCOMPARE(cmdReply(live, "Set $nivel = 40").at(2), QString("ok"));
    cmdReply(live, "Fixture 1 At $nivel");
    QCOMPARE(live.computeValues().value(Key(a->id(), 0)), uchar(102));
    QCOMPARE(cmdReply(live, "Fixture 1 At $nada").at(2), QString("error"));

    // macros are kept in the project, with several commands
    r = cmdReply(live, "Macro 1 = Fixture 1 At Full; Fade 0");
    QCOMPARE(r.at(2), QString("ok"));
    QVERIFY(m_doc->extraData("live.macros").contains("Fixture 1 At Full"));
    cmdReply(live, "Fixture 1 At 0");
    r = cmdReply(live, "Macro 1");
    QCOMPARE(r.at(2), QString("ok"));
    QCOMPARE(live.computeValues().value(Key(a->id(), 0)), uchar(255));
    QCOMPARE(cmdReply(live, "Macro Delete 1").at(2), QString("ok"));
    QCOMPARE(cmdReply(live, "Macro 1").at(2), QString("error"));
}

void WebAccessLive_Test::commandLineErrorsAndSuggestions()
{
    Fixture *a = buildPar(0);
    a->setName("Frente");
    WebAccessLive live(m_doc);

    QStringList r = cmdReply(live, "At 50");
    QCOMPARE(r.at(2), QString("error"));              // nothing selected
    QCOMPARE(cmdReply(live, "Fixture 9 At 50").at(2), QString("error"));
    QCOMPARE(cmdReply(live, "Fixture 1 At 150").at(2), QString("error"));
    QCOMPARE(cmdReply(live, "Fixture 1 Color Laranjada").at(2), QString("error"));
    QCOMPARE(cmdReply(live, "Banana").at(2), QString("error"));
    QCOMPARE(cmdReply(live, "Fixture \"Frente").at(2), QString("error"));
    QVERIFY(live.computeValues().isEmpty());   // nothing half applied

    // suggestions: keywords, fixtures after Fixture, colours after Color
    QString s = live.handleCommand(QStringList() << "cmdsuggest" << "Fix");
    QVERIFY(s.startsWith("LIVE|cmdsuggest|Fixture|"));
    s = live.handleCommand(QStringList() << "cmdsuggest" << "Fixture ");
    QVERIFY(s.contains("|1|1 Frente"));
    s = live.handleCommand(QStringList() << "cmdsuggest" << "Fixture 1 Color az");
    QVERIFY(s.contains("|azul|"));
    QVERIFY(live.handleCommand(QStringList() << "cmdhelp").startsWith("LIVE|cmdhelp|Fixture"));
}

void WebAccessLive_Test::emergencyLight()
{
    Fixture *led = buildLed(0);
    Fixture *par = buildPar(10);
    WebAccessLive live(m_doc);
    InputOutputMap *io = m_doc->inputOutputMap();

    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "color" << "ff0000");
    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "effect" << "1" << "128");
    live.handleCommand(QStringList() << "strobe" << "1" << "200");
    io->setBlackout(true);
    io->setGrandMasterValue(40);

    QString reply = live.handleCommand(QStringList() << "emergency" << "1");
    QVERIFY(reply.startsWith("LIVE|state|"));
    QCOMPARE(stateField(reply, 13), QString("1"));   // emergency on
    QCOMPARE(stateField(reply, 14), QString("-1"));  // "all" fader unused
    QVERIFY(!io->blackout());
    QCOMPARE(int(io->grandMasterValue()), 255);
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));   // dimmer
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));   // white: R G B
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(255));
    QCOMPARE(v.value(Key(par->id(), 0)), uchar(255));

    // off: previous grand master and blackout come back, the show too
    reply = live.handleCommand(QStringList() << "emergency" << "0");
    QCOMPARE(stateField(reply, 13), QString("0"));
    QCOMPARE(int(io->grandMasterValue()), 40);
    QVERIFY(io->blackout());
    QCOMPARE(live.computeValues().value(Key(led->id(), 1)), uchar(255));
    QCOMPARE(live.computeValues().value(Key(led->id(), 3)), uchar(0));   // red again
    io->setBlackout(false);
    io->setGrandMasterValue(255);

    // and from the command line
    QCOMPARE(cmdReply(live, "Sala").at(2), QString("ok"));
    QCOMPARE(live.computeValues().value(Key(par->id(), 0)), uchar(255));
    QCOMPARE(cmdReply(live, "Emergency Off").at(2), QString("ok"));
}

void WebAccessLive_Test::executors()
{
    Fixture *led = buildLed(0);
    WebAccessLive live(m_doc);

    // a memory executor: colour from the memory, level from the fader
    live.handleCommand(QStringList() << "memset"
                       << QString("{\"list\":[{\"name\":\"Azul\",\"fx\":{\"%1\":[\"0000ff\",255,0,128]}}]}").arg(led->id()));
    QString reply = live.handleCommand(QStringList() << "exfader" << "0:0" << "memory" << "0" << "128");
    QVERIFY(reply.startsWith("LIVE|exstate|0:0|128|0|1"));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(128));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(255));

    // flash: full while held
    live.handleCommand(QStringList() << "exflash" << "0:0" << "memory" << "0" << "1");
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(255));
    live.handleCommand(QStringList() << "exflash" << "0:0" << "memory" << "0" << "0");
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(128));

    // the Live programmer wins over an executor
    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "level" << "10");
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(10));
    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "release");

    // GO toggles full / off
    live.handleCommand(QStringList() << "exgo" << "0:0" << "memory" << "0");
    QVERIFY(live.computeValues().isEmpty());
    live.handleCommand(QStringList() << "exgo" << "0:0" << "memory" << "0");
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(255));

    // a function executor starts the function with its intensity
    Scene *scene = new Scene(m_doc);
    scene->setValue(led->id(), 1, 255);
    m_doc->addFunction(scene);
    reply = live.handleCommand(QStringList() << "exfader" << "0:1" << "function" << QString::number(scene->id()) << "128");
    QVERIFY(reply.contains("|0:1|128|0|"));
    QVERIFY(!scene->stopped());
    live.handleCommand(QStringList() << "exfader" << "0:1" << "function" << QString::number(scene->id()) << "0");
    QVERIFY(scene->stopped());

    // release everything
    reply = live.handleCommand(QStringList() << "exrelease");
    QCOMPARE(reply, QString("LIVE|exstate"));
    QVERIFY(live.computeValues().isEmpty());

    // pages are project data, shared by every tablet
    reply = live.handleCommand(QStringList() << "execset" << "{\"pages\":[{\"name\":\"Show\",\"slots\":[]}]}");
    QVERIFY(reply.startsWith("LIVE|exec|"));
    QVERIFY(live.handleCommand(QStringList() << "execget").contains("Show"));
}

void WebAccessLive_Test::allFixturesFader()
{
    Fixture *led = buildLed(0);    // dimmer, R, G, B, amber, shutter
    Fixture *par = buildPar(10);   // dimmer only
    WebAccessLive live(m_doc);

    // from nothing lit: every fixture lights up, white where no colour
    QString reply = live.handleCommand(QStringList() << "alllevel" << "153");
    QVERIFY(reply.startsWith("LIVE|state|"));
    QCOMPARE(stateField(reply, 14), QString("153"));
    QMap<Key, uchar> v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(153));
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));
    QCOMPARE(v.value(Key(par->id(), 0)), uchar(153));

    // a colour chosen in the Lights tab is kept
    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "color" << "ff0000");
    live.handleCommand(QStringList() << "alllevel" << "255");
    v = live.computeValues();
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(0));

    // 0: back to the show, the colour stays chosen
    reply = live.handleCommand(QStringList() << "alllevel" << "0");
    QCOMPARE(stateField(reply, 14), QString("-1"));
    v = live.computeValues();
    QVERIFY(!v.contains(Key(par->id(), 0)));

    // command line
    QCOMPARE(cmdReply(live, "Todas At 60").at(2), QString("ok"));
    QCOMPARE(live.computeValues().value(Key(par->id(), 0)), uchar(153));
    QCOMPARE(cmdReply(live, "All 0").at(2), QString("ok"));
    QVERIFY(!live.computeValues().contains(Key(par->id(), 0)));
}


void WebAccessLive_Test::effectsFollowBpm()
{
    Fixture *led = buildLed(0);    // dimmer, R, G, B, amber, shutter
    QMap<Key, uchar> v;

    // strobe synced at 60 BPM: one short flash at the start of every beat
    WebAccessLive::FxLook look;
    look.level = 255;
    look.effect = WebAccessLive::FxStrobe;
    look.beatHz = 1.0;
    WebAccessLive::fxLookValues(led, look, 2.05, v);
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(255));
    v.clear();
    WebAccessLive::fxLookValues(led, look, 2.5, v);
    QCOMPARE(v.value(Key(led->id(), 0)), uchar(0));

    // rainbow synced at 120 BPM: the whole wheel in 8 beats, so cyan after 4 beats (2 s)
    look.effect = WebAccessLive::FxRainbow;
    look.beatHz = 2.0;
    v.clear();
    WebAccessLive::fxLookValues(led, look, 2.0, v);
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(0));
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(255));

    // the command and the state
    WebAccessLive live(m_doc);
    QString reply = live.handleCommand(QStringList() << "fxsync" << "1");
    QVERIFY(reply.startsWith("LIVE|state|"));
    QCOMPARE(stateField(reply, 15), QString("1"));
    reply = live.handleCommand(QStringList() << "fxsync" << "0");
    QCOMPARE(stateField(reply, 15), QString("0"));
}

void WebAccessLive_Test::commandLineExecutorsAndBpm()
{
    Fixture *led = buildLed(0);
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "memset"
                       << QString("{\"list\":[{\"name\":\"Azul\",\"fx\":{\"%1\":[\"0000ff\",255,0,128]}}]}").arg(led->id()));
    live.handleCommand(QStringList() << "execset"
                       << "{\"pages\":[{\"name\":\"P1\",\"slots\":[{\"type\":\"memory\",\"ref\":0,\"name\":\"Azul\"}]},"
                          "{\"name\":\"P2\",\"slots\":[null,{\"type\":\"memory\",\"ref\":0,\"name\":\"Azul\"}]}]}");

    QString reply = live.handleCommand(QStringList() << "cmdline" << "Executor 1 At 50");
    QVERIFY2(reply.startsWith("LIVE|cmd|ok|"), qPrintable(reply));
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(128));
    QVERIFY(live.handleCommand(QStringList() << "exstate").contains("0:0|128|"));

    reply = live.handleCommand(QStringList() << "cmdline" << "Exec 1 At +10");
    QVERIFY2(reply.startsWith("LIVE|cmd|ok|"), qPrintable(reply));
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(154));

    reply = live.handleCommand(QStringList() << "cmdline" << "Executor 1 Off");
    QVERIFY(reply.startsWith("LIVE|cmd|ok|"));
    QVERIFY(live.computeValues().isEmpty());

    // page 2, slot 2
    reply = live.handleCommand(QStringList() << "cmdline" << "Executor 2.2 At Full");
    QVERIFY2(reply.startsWith("LIVE|cmd|ok|"), qPrintable(reply));
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(255));
    live.handleCommand(QStringList() << "cmdline" << "Executor 2.2 Off");

    // GO toggles
    live.handleCommand(QStringList() << "cmdline" << "Executor 1 Go");
    QCOMPARE(live.computeValues().value(Key(led->id(), 0)), uchar(255));

    // errors
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Executor 5 At 50").startsWith("LIVE|cmd|error|"));
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Executor 3.1 At 50").startsWith("LIVE|cmd|error|"));
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Executor").startsWith("LIVE|cmd|error|"));

    // BPM and sync
    reply = live.handleCommand(QStringList() << "cmdline" << "Bpm 128");
    QVERIFY(reply.startsWith("LIVE|cmd|ok|"));
    QCOMPARE(m_doc->inputOutputMap()->bpmNumber(), 128);
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Sync On").startsWith("LIVE|cmd|ok|"));
    QCOMPARE(stateField(live.handleCommand(QStringList() << "state"), 15), QString("1"));
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Sync Off").startsWith("LIVE|cmd|ok|"));
    QCOMPARE(stateField(live.handleCommand(QStringList() << "state"), 15), QString("0"));
}

void WebAccessLive_Test::waveEffects()
{
    using L = WebAccessLive;
    // ping-pong over 3 fixtures: 0, 1, 2, 1, 0...
    QList<int> order;
    for (int beat = 0; beat < 5; beat++)
        for (int i = 0; i < 3; i++)
            if (L::dimFxLevel(L::DimFxBounce, beat + 0.5, i, 3) > 0.5)
                order << i;
    QCOMPARE(order, QList<int>({ 0, 1, 2, 1, 0 }));

    // alternate: odd and even swap every beat
    QCOMPARE(L::dimFxLevel(L::DimFxAlternate, 0.5, 0, 3), 1.0);
    QCOMPARE(L::dimFxLevel(L::DimFxAlternate, 0.5, 1, 3), 0.0);
    QCOMPARE(L::dimFxLevel(L::DimFxAlternate, 1.5, 1, 3), 1.0);

    // build: none, one, two, three, then none again
    for (int beat = 0; beat < 4; beat++)
    {
        int lit = 0;
        for (int i = 0; i < 3; i++)
            lit += L::dimFxLevel(L::DimFxBuild, beat + 0.5, i, 3) > 0.5 ? 1 : 0;
        QCOMPARE(lit, beat);
    }
    QCOMPARE(L::dimFxLevel(L::DimFxBuild, 4.5, 0, 3), 0.0);

    // saw: a ramp, each fixture behind the previous one
    QVERIFY(L::dimFxLevel(L::DimFxSaw, 1.0, 0, 3) > L::dimFxLevel(L::DimFxSaw, 0.5, 0, 3));

    // sparkle: only full or off, the same for the same moment
    const double sp = L::dimFxLevel(L::DimFxSparkle, 3.05, 1, 3);
    QVERIFY(sp == 0.0 || sp == 1.0);
    QCOMPARE(L::dimFxLevel(L::DimFxSparkle, 3.05, 1, 3), sp);

    // the commands know the new names
    WebAccessLive live(m_doc);
    QString reply = live.handleCommand(QStringList() << "dimfx" << "bounce" << "128" << "1");
    QCOMPARE(stateField(reply, 11), QString("bounce"));
    reply = live.handleCommand(QStringList() << "dimfx" << "sparkle");
    QCOMPARE(stateField(reply, 11), QString("sparkle"));
    live.handleCommand(QStringList() << "dimfx" << "none");
}

void WebAccessLive_Test::colorJumpAndWave()
{
    Fixture *led = buildLed(0);   // dimmer, R, G, B, amber, shutter
    QMap<Key, uchar> v;
    WebAccessLive::FxLook look;
    look.level = 255;
    look.effect = WebAccessLive::FxColorJump;
    look.beatHz = 1.0;              // one colour per beat

    // beat 0: red, beat 1: orange of the QLC+ palette
    WebAccessLive::fxLookValues(led, look, 0.5, v);
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(255));
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(0));
    v.clear();
    WebAccessLive::fxLookValues(led, look, 1.5, v);
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(0x99));
    // the next fixture is one colour ahead
    look.index = 1;
    v.clear();
    WebAccessLive::fxLookValues(led, look, 0.5, v);
    QCOMPARE(v.value(Key(led->id(), 2)), uchar(0x99));

    // colour wave: between the colour and its opposite
    look.effect = WebAccessLive::FxColorWave;
    look.index = 0;
    look.color = QColor(255, 0, 0);
    v.clear();
    WebAccessLive::fxLookValues(led, look, 0.5, v);   // sin peak: the opposite colour
    QCOMPARE(v.value(Key(led->id(), 1)), uchar(0));
    QCOMPARE(v.value(Key(led->id(), 3)), uchar(255));

    // the command line knows them
    WebAccessLive live(m_doc);
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << QString("Fixture %1 Effect Saltar").arg(led->id() + 1))
            .startsWith("LIVE|cmd|ok|"));
}

void WebAccessLive_Test::giveBackToQlc()
{
    Fixture *led = buildLed(0);
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "fxset" << QString::number(led->id()) << "color" << "ff0000");
    QString reply = live.handleCommand(QStringList() << "state");
    QCOMPARE(stateField(reply, 16), QString("1"));
    live.handleCommand(QStringList() << "emergency" << "1");
    reply = live.handleCommand(QStringList() << "giveback");
    QCOMPARE(stateField(reply, 13), QString("0"));   // house light off
    QCOMPARE(stateField(reply, 16), QString("0"));   // nothing held
    QVERIFY(live.computeValues().isEmpty());

    // the command line "Release" gives everything back too
    live.handleCommand(QStringList() << "alllevel" << "100");
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Devolver").startsWith("LIVE|cmd|ok|"));
    QCOMPARE(stateField(live.handleCommand(QStringList() << "state"), 16), QString("0"));
}

void WebAccessLive_Test::scriptToLights()
{
    const QString script = QString::fromUtf8(
        "O Bosque\n"
        "\n"
        "CENA 1 - A floresta\n"
        "Manhã. Os pássaros cantam entre as árvores do bosque.\n"
        "\n"
        "CENA 2 - A tempestade\n"
        "Trovões. A chuva cai e um relâmpago ilumina o palco.\n"
        "\n"
        "CENA 3\n"
        "Ao jantar, à luz das velas, ela diz-lhe que o ama. Um beijo.\n"
        "\n"
        "Cena 4 — Fim\n"
        "Vénia e aplausos.\n");

    const QList<ScriptLighting::Scene> scenes = ScriptLighting::splitScenes(script);
    QCOMPARE(scenes.count(), 4);
    QCOMPARE(scenes.at(0).line, 2);
    QCOMPARE(scenes.at(1).title, QString("CENA 2 - A tempestade"));
    QVERIFY(!ScriptLighting::isPrompt(script));

    const QList<ScriptLighting::Look> looks = ScriptLighting::design(script);
    QCOMPARE(looks.count(), 4);
    QCOMPARE(looks.at(0).mood, QString("natureza"));
    QCOMPARE(looks.at(1).mood, QString("tempestade"));
    QCOMPARE(looks.at(1).effect, int(WebAccessLive::FxLightning));
    QVERIFY(looks.at(2).mood == "vela" || looks.at(2).mood == "amor");
    QCOMPARE(looks.at(3).mood, QString("final"));
    QVERIFY(looks.at(1).reason.contains("relamp"));

    // no headings: paragraphs; plain text with no clue: warm white
    const QList<ScriptLighting::Scene> paras = ScriptLighting::splitScenes("um\ndois\n\ntres\n\n\nquatro");
    QCOMPARE(paras.count(), 3);
    QCOMPARE(ScriptLighting::designScene(paras.at(0)).mood, QString("neutro"));

    // accents and case do not matter
    QCOMPARE(ScriptLighting::fold(QString::fromUtf8("CORAÇÃO Trovões")), QString("coracao trovoes"));
}

void WebAccessLive_Test::promptToLights()
{
    const QString prompt = QString::fromUtf8("peça de terror numa floresta, começa com medo e acaba numa festa, 6 cenas");
    QVERIFY(ScriptLighting::isPrompt(prompt));
    const QList<ScriptLighting::Look> looks = ScriptLighting::design(prompt);
    QCOMPARE(looks.count(), 6);
    QVERIFY(looks.first().title.contains("Abertura"));
    QVERIFY(looks.last().title.contains("Final"));
    QCOMPARE(looks.first().mood, QString("medo"));      // named first
    QCOMPARE(looks.at(4).mood, QString("festa"));       // named last
    QVERIFY(looks.first().fadeMs >= 4000);              // a slow start
    QCOMPARE(looks.last().effect, int(WebAccessLive::FxNone));
    bool climax = false;
    for (const auto &l : looks)
        if (l.title.contains(QString::fromUtf8("Clímax")))
        {
            climax = true;
            QCOMPARE(l.level, 255);
        }
    QVERIFY(climax);

    // JSON for the page
    const QJsonObject json = ScriptLighting::toJson(looks, "prompt");
    QCOMPARE(json.value("scenes").toArray().count(), 6);
    QCOMPARE(json.value("scenes").toArray().at(0).toObject().value("color").toString().length(), 6);

    // a prompt with no number: 5 scenes
    QCOMPARE(ScriptLighting::design("uma noite calma no mar").count(), 5);

    // the page command
    WebAccessLive live(m_doc);
    const QString reply = live.handleCommand(QStringList() << "scriptdesign" << "local" << prompt);
    QVERIFY(reply.startsWith("LIVE|design|{"));
    const QJsonObject r = QJsonDocument::fromJson(reply.mid(12).toUtf8()).object();
    QCOMPARE(r.value("source").toString(), QString("prompt"));
    QCOMPARE(r.value("scenes").toArray().count(), 6);
    // nothing to read: an error, not a crash
    QVERIFY(live.handleCommand(QStringList() << "scriptdesign" << "local").contains("error"));
}

void WebAccessLive_Test::claudeScriptDesign()
{
    const QByteArray request = ScriptLighting::buildClaudeRequest("CENA 1\nnoite", "claude-x");
    const QJsonObject req = QJsonDocument::fromJson(request).object();
    QCOMPARE(req.value("model").toString(), QString("claude-x"));
    QVERIFY(req.value("messages").toArray().at(0).toObject().value("content").toString().startsWith("0| CENA 1"));

    const QByteArray body = R"({"content":[{"type":"text","text":"Aqui está:\n{\"scenes\":[{\"title\":\"Noite\",\"line\":0,\"color\":\"#1020ff\",\"alt\":\"0060c0\",\"level\":40,\"effect\":\"breathe\",\"speed\":20,\"fade\":4,\"reason\":\"calma\"},{\"title\":\"Festa\",\"line\":5,\"color\":\"ff00ff\",\"level\":100,\"effect\":\"colorjump\",\"speed\":80,\"fade\":0.3}]}"}]})";
    QString error;
    const QList<ScriptLighting::Look> looks = ScriptLighting::parseClaudeResponse(body, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(looks.count(), 2);
    QCOMPARE(looks.at(0).color, QColor("#1020ff"));
    QCOMPARE(looks.at(0).level, 102);
    QCOMPARE(looks.at(0).effect, int(WebAccessLive::FxBreathe));
    QCOMPARE(looks.at(0).fadeMs, 4000);
    QCOMPARE(looks.at(1).effect, int(WebAccessLive::FxColorJump));
    QCOMPARE(looks.at(1).alt, looks.at(1).color);     // no alt: the same colour
    QCOMPARE(looks.at(1).fadeMs, 300);

    QVERIFY(ScriptLighting::parseClaudeResponse(R"({"error":{"message":"bad key"}})", &error).isEmpty());
    QCOMPARE(error, QString("bad key"));
}

void WebAccessLive_Test::designToQlcFunctions()
{
    // two BT270-like pars: dimmer, strobe, RGBW, colour macros
    auto makePar = [this](quint32 address)
    {
        QLCChannel *strobe = makeChannel("Strobe", QLCChannel::Shutter);
        strobe->addCapability(makeCap(0, 9, "No strobe"));
        strobe->addCapability(makeCap(10, 255, "Strobe slow to fast"));
        QLCChannel *macro = makeChannel("Colour", QLCChannel::Colour);
        macro->addCapability(makeCap(0, 9, "No function"));
        QList<QLCChannel*> chans;
        chans << makeChannel("Dimming", QLCChannel::Intensity) << strobe
              << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
              << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
              << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue)
              << makeChannel("White", QLCChannel::Intensity, QLCChannel::White) << macro;
        return buildCustom(m_doc, address, chans);
    };
    Fixture *a = makePar(0);
    Fixture *b = makePar(10);

    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Noite","color":"0000ff","alt":"00ffff","level":200,"effect":0,"speed":128,"fade":3000,"reason":"calma"},
        {"title":"Respira","color":"ff0000","alt":"ff0000","level":255,"effect":2,"speed":128,"fade":1000},
        {"title":"Policia","color":"ff0000","alt":"0000ff","level":255,"effect":7,"speed":128,"fade":0},
        {"title":"Strobe","color":"ffffff","alt":"ffffff","level":255,"effect":1,"speed":200,"fade":0}
    ])").array();

    WebAccessLive live(m_doc);
    int created = 0;
    const quint32 id = live.createDesignFunctions(m_doc, scenes, "A Peça", &created);
    QVERIFY(id != Function::invalidId());
    Chaser *cues = qobject_cast<Chaser *>(m_doc->function(id));
    QVERIFY(cues != nullptr);
    QCOMPARE(cues->name(), QString::fromUtf8("🎬 A Peça"));
    QCOMPARE(cues->path(true), QString::fromUtf8("Guião/A Peça"));
    QCOMPARE(cues->stepsCount(), 4);
    QCOMPARE(cues->runOrder(), Function::SingleShot);
    QCOMPARE(cues->stepAt(0)->fadeIn, uint(3000));
    QCOMPARE(cues->stepAt(0)->hold, Function::infiniteSpeed());
    QVERIFY(cues->stepAt(0)->note.startsWith("1|Noite|calma"));

    // 1: a still Scene, every other par the second colour, macros off
    Scene *noite = qobject_cast<Scene *>(m_doc->function(cues->stepAt(0)->fid));
    QVERIFY(noite != nullptr);
    QCOMPARE(noite->name(), QString("1 Noite"));
    QCOMPARE(noite->value(a->id(), 0), uchar(200));
    QCOMPARE(noite->value(a->id(), 4), uchar(255));   // blue
    QCOMPARE(noite->value(b->id(), 3), uchar(255));   // cyan: green + blue
    QCOMPARE(noite->value(b->id(), 4), uchar(255));
    QCOMPARE(noite->value(a->id(), 6), uchar(0));     // colour macro off

    // 2: breathe as a looping Sequence with cross-faded steps
    Sequence *breathe = qobject_cast<Sequence *>(m_doc->function(cues->stepAt(1)->fid));
    QVERIFY(breathe != nullptr);
    QCOMPARE(breathe->runOrder(), Function::Loop);
    QCOMPARE(breathe->stepsCount(), 12);
    QVERIFY(breathe->stepAt(0)->fadeIn > 0);
    QVERIFY(m_doc->function(breathe->boundSceneID()) != nullptr);
    QCOMPARE(breathe->stepAt(0)->values.count(), breathe->stepAt(5)->values.count());
    uchar lo = 255, hi = 0;
    for (int k = 0; k < breathe->stepsCount(); k++)
        for (const SceneValue &v : breathe->stepAt(k)->values)
            if (v.fxi == a->id() && v.channel == 0)
            {
                lo = qMin(lo, v.value);
                hi = qMax(hi, v.value);
            }
    QVERIFY(hi > 200 && lo < 60);

    // 3: police: hard steps, red and blue swapping
    Sequence *police = qobject_cast<Sequence *>(m_doc->function(cues->stepAt(2)->fid));
    QVERIFY(police != nullptr);
    QCOMPARE(police->stepsCount(), 2);
    QCOMPARE(police->stepAt(0)->fadeIn, uint(0));
    QVERIFY(police->stepAt(0)->hold > 0);
    // an effect cue takes no step fade: QLC+ would apply it to every step of
    // the effect (hard colour changes turned into a blur)
    QCOMPARE(cues->stepAt(1)->fadeIn, uint(0));
    QCOMPARE(cues->stepAt(2)->fadeIn, uint(0));

    // 4: strobe on pars with a strobe channel: a Scene with the channel set
    Scene *strobe = qobject_cast<Scene *>(m_doc->function(cues->stepAt(3)->fid));
    QVERIFY(strobe != nullptr);
    QVERIFY(strobe->value(a->id(), 1) >= 10);

    // a second run replaces the first one
    const int before = int(m_doc->functions().count());
    const quint32 id2 = live.createDesignFunctions(m_doc, scenes, "A Peça", &created);
    QVERIFY(id2 != Function::invalidId());
    QCOMPARE(int(m_doc->functions().count()), before);
    int named = 0;
    for (const Function *f : m_doc->functions())
        if (f->name() == QString::fromUtf8("🎬 A Peça"))
            named++;
    QCOMPARE(named, 1);
    Q_UNUSED(id2)

    // titles that already carry their number keep it once
    const QJsonArray numbered = QJsonDocument::fromJson(QString::fromUtf8(
        R"([{"title":"3 · Clímax","color":"ff0000","alt":"ff0000","level":255,"effect":0,"speed":128,"fade":0}])").toUtf8()).array();
    const quint32 nid = live.createDesignFunctions(m_doc, numbered, "Num");
    QCOMPARE(m_doc->function(qobject_cast<Chaser *>(m_doc->function(nid))->stepAt(0)->fid)->name(),
             QString::fromUtf8("3 · Clímax"));
    QVERIFY(qobject_cast<Chaser *>(m_doc->function(nid))->stepAt(0)->note.startsWith(QString::fromUtf8("1|Clímax|")));

    // the page command reads the scenes saved with the script
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(QJsonObject{
        { "title", "Outra" }, { "text", "" }, { "design", scenes } }).toJson(QJsonDocument::Compact)));
    const QString reply = live.handleCommand(QStringList() << "designcreate");
    QVERIFY2(reply.startsWith("LIVE|designcreated|") && !reply.contains("error"), qPrintable(reply));
}

void WebAccessLive_Test::showFollowsSoundPc()
{
    QVERIFY(!ShowSync::needsSeek(1000, 500, 1560));     // 60 ms apart: left alone
    QVERIFY(ShowSync::needsSeek(1000, 500, 1800));      // 300 ms: jump
    QVERIFY(ShowSync::needsSeek(1000, 500, 200));       // the music went back

    // a Show with its music on one track and lights on another
    Audio *song = new Audio(m_doc);
    song->setName("Musica 1");
    QVERIFY(m_doc->addFunction(song));
    Scene *scene = new Scene(m_doc);
    scene->setName("Luz");
    QVERIFY(m_doc->addFunction(scene));
    Show *show = new Show(m_doc);
    show->setName("Show 1");
    QVERIFY(m_doc->addFunction(show));
    Track *music = new Track(Function::invalidId(), show);
    music->setName("Musica");
    show->addTrack(music);
    ShowFunction *sf = music->createShowFunction(song->id());
    sf->setDuration(60000);
    Track *lights = new Track(Function::invalidId(), show);
    show->addTrack(lights);
    lights->createShowFunction(scene->id())->setDuration(5000);

    WebAccessLive live(m_doc);
    const QString list = live.handleCommand(QStringList() << "syncshows");
    QVERIFY2(list.startsWith("LIVE|syncshows|"), qPrintable(list));
    QVERIFY(list.contains(QString("|%1|Show 1|").arg(show->id())));
    QVERIFY(list.endsWith("|Musica 1"));

    // play: the Show runs, this PC does not play the music
    QString reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "play" << "12000");
    QVERIFY2(reply.startsWith(QString("LIVE|syncstate|%1|play|12000|0").arg(show->id())), qPrintable(reply));
    QVERIFY(music->isMute());
    QVERIFY(!lights->isMute());

    // the music keeps going in step: no jump
    reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "play" << "12040");
    QVERIFY(reply.endsWith("|0"));
    // the music jumped: the Show follows
    reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "play" << "45000");
    QVERIFY2(reply.endsWith("|1"), qPrintable(reply));

    reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "pause" << "45100");
    QVERIFY(reply.contains("|pause|"));

    // stop: the music track gets its sound back
    reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "stop");
    QVERIFY(reply.contains("|stop|"));
    QVERIFY(!music->isMute());

    // a track the user muted stays muted
    music->setMute(true);
    live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "play" << "0");
    live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "stop");
    QVERIFY(music->isMute());

    // a late pause of a Show this PC is not following changes nothing
    music->setMute(false);
    reply = live.handleCommand(QStringList() << "sync" << QString::number(show->id()) << "pause" << "500");
    QVERIFY(reply.contains("|pause|"));
    QVERIFY(!music->isMute());

    // a Show that does not exist
    QVERIFY(live.handleCommand(QStringList() << "sync" << "9999" << "play" << "0").startsWith("LIVE|syncerror|"));
}

void WebAccessLive_Test::autopilotAndDrop()
{
    // the looks: never the same main colour twice, contrasting pairs in
    // "festa", neighbours in "calmo", always QLC+ palette colours
    const QStringList &pal = WebAccessLive::autoPalette();
    const QStringList styles = { "festa", "calmo", "mix" };
    for (const QString &style : styles)
    {
        int prev = -1;
        for (int step = 0; step < 60; step++)
        {
            const WebAccessLive::AutoLook look = WebAccessLive::autoLook(7, step, style, prev);
            QVERIFY(look.colorIndex != prev);
            QVERIFY(pal.contains(look.a.name().mid(1)));
            QVERIFY(pal.contains(look.b.name().mid(1)));
            QVERIFY(look.a != look.b);
            const int bi = pal.indexOf(look.b.name().mid(1));
            const int dist = qMin((bi - look.colorIndex + 8) % 8, (look.colorIndex - bi + 8) % 8);
            if (style == "festa")
            {
                QVERIFY(dist >= 3);
                QVERIFY(look.dimFx != WebAccessLive::DimFxNone);
            }
            else if (style == "calmo")
                QCOMPARE(dist, 1);
            prev = look.colorIndex;
        }
    }
    QCOMPARE(WebAccessLive::autoPeriodMs(120, 4), 8000);
    QCOMPARE(WebAccessLive::autoPeriodMs(128, 1), 1875);
    QCOMPARE(WebAccessLive::buildStrobeSpeed(0, 120), 40);
    QCOMPARE(WebAccessLive::buildStrobeSpeed(4000, 120), 255);   // 8 beats at 120 BPM
    QCOMPARE(WebAccessLive::buildStrobeSpeed(9000, 120), 255);
    QVERIFY(WebAccessLive::buildStrobeSpeed(2000, 120) > 40);
    QVERIFY(WebAccessLive::buildStrobeSpeed(2000, 120) < 255);

    Fixture *a = buildLed(0);
    Fixture *b = buildLed(6);
    Fixture *c = buildLed(12);
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "bpm" << "120");

    auto rgb = [&live](Fixture *f)
    {
        const QMap<QPair<quint32, quint32>, uchar> v = live.computeValues();
        return QColor(v.value(qMakePair(f->id(), quint32(1))),
                      v.value(qMakePair(f->id(), quint32(2))),
                      v.value(qMakePair(f->id(), quint32(3))));
    };

    QString reply = live.handleCommand(QStringList() << "auto" << "on" << "8" << "festa");
    QCOMPARE(stateField(reply, 17), QString("1"));
    QCOMPARE(stateField(reply, 18), QString("8"));
    QCOMPARE(stateField(reply, 19), QString("festa"));
    QVERIFY(stateField(reply, 11) != "none");     // a dimmer effect runs
    QCOMPARE(live.autoStep(), 1);
    const QColor first = rgb(a);
    QVERIFY(first != QColor(0, 0, 0));
    QVERIFY(rgb(b) != first);                     // odd fixtures: the second colour
    QCOMPARE(rgb(c), first);

    live.handleCommand(QStringList() << "auto" << "next");
    QCOMPARE(live.autoStep(), 2);
    QVERIFY(rgb(a) != first);

    // BUILD while held: strobe on, speeding up; let go = DROP
    reply = live.handleCommand(QStringList() << "build" << "1");
    QCOMPARE(stateField(reply, 20), QString("1"));
    QCOMPARE(stateField(reply, 5), QString("1"));
    QCOMPARE(stateField(reply, 6), QString("40"));
    QTRY_VERIFY_WITH_TIMEOUT(live.handleCommand(QStringList() << "state").section('|', 6, 6).toInt() > 40, 2000);
    const QColor beforeDrop = rgb(a);
    reply = live.handleCommand(QStringList() << "build" << "0");
    QCOMPARE(stateField(reply, 20), QString("0"));
    QCOMPARE(stateField(reply, 5), QString("0"));   // strobe off
    QCOMPARE(stateField(reply, 7), QString("1"));   // everything full for a beat
    QCOMPARE(live.autoStep(), 3);                   // and a new look under it
    QTRY_COMPARE_WITH_TIMEOUT(stateField(live.handleCommand(QStringList() << "state"), 7), QString("0"), 2000);
    QVERIFY(rgb(a) != beforeDrop);

    // the autopilot changes by itself, following the tempo
    live.handleCommand(QStringList() << "bpm" << "300");
    live.handleCommand(QStringList() << "auto" << "on" << "1");   // 1 bar at 300 BPM = 0.8 s
    QTRY_VERIFY_WITH_TIMEOUT(live.autoStep() >= 5, 4000);

    // command line
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Auto Off").startsWith("LIVE|cmd|ok|"));
    QVERIFY(!live.autoActive());
    const int stopped = live.autoStep();
    QTest::qWait(1000);
    QCOMPARE(live.autoStep(), stopped);
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Auto On 4 Calmo").startsWith("LIVE|cmd|ok|"));
    reply = live.handleCommand(QStringList() << "state");
    QCOMPARE(stateField(reply, 17), QString("1"));
    QCOMPARE(stateField(reply, 18), QString("4"));
    QCOMPARE(stateField(reply, 19), QString("calmo"));
    QVERIFY(live.handleCommand(QStringList() << "cmdline" << "Drop").startsWith("LIVE|cmd|ok|"));
    QCOMPARE(stateField(live.handleCommand(QStringList() << "state"), 7), QString("1"));

    // release / give back stops everything
    live.handleCommand(QStringList() << "giveback");
    QVERIFY(!live.autoActive());
    QVERIFY(!live.buildActive());
    QTest::qWait(400);
    QVERIFY(live.computeValues().isEmpty());

    // a build on dark fixtures gets a look first, so the strobe shows something
    WebAccessLive dark(m_doc);
    dark.handleCommand(QStringList() << "build" << "1");
    QVERIFY(!dark.computeValues().isEmpty());
    QVERIFY(dark.autoStep() == 1);
    dark.handleCommand(QStringList() << "build" << "0");
}

void WebAccessLive_Test::releasedStrobeGoesBack()
{
    // the strobe channel is LTP: when the Live lets go of it, it must not keep strobing
    Fixture *led = buildLed(0);
    WebAccessLive live(m_doc);
    QList<Universe*> unis = m_doc->inputOutputMap()->claimUniverses();
    live.handleCommand(QStringList() << "strobe" << "1" << "128");
    live.writeDMX(m_doc->masterTimer(), unis);
    for (Universe *u : unis) u->processFaders(20);
    const uchar strobing = uchar(unis[0]->preGMValue(5));
    QVERIFY(strobing >= 20);
    live.handleCommand(QStringList() << "giveback");
    live.writeDMX(m_doc->masterTimer(), unis);
    for (Universe *u : unis) u->processFaders(20);
    QCOMPARE(int(uchar(unis[0]->preGMValue(5))), int(led->channel(5)->defaultValue()));
    m_doc->inputOutputMap()->releaseUniverses(false);
}

void WebAccessLive_Test::designZonesCaptureAndResume()
{
    auto makePar = [this](quint32 address)
    {
        QLCChannel *strobe = makeChannel("Strobe", QLCChannel::Shutter);
        strobe->addCapability(makeCap(0, 9, "No strobe"));
        strobe->addCapability(makeCap(10, 255, "Strobe slow to fast"));
        QList<QLCChannel*> chans;
        chans << makeChannel("Dimming", QLCChannel::Intensity) << strobe
              << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
              << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
              << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
        return buildCustom(m_doc, address, chans);
    };
    Fixture *a = makePar(0);    // left
    Fixture *b = makePar(10);   // centre
    Fixture *c = makePar(20);   // right
    Fixture *d = makePar(30);   // added later, in no zone
    Fixture *e = makePar(40);   // left out of the play (front light)

    auto ids = [](std::initializer_list<Fixture *> list)
    {
        QJsonArray arr;
        for (Fixture *f : list)
            arr.append(int(f->id()));
        return arr;
    };
    QJsonObject layout;
    layout["zones"] = QJsonArray{ QJsonObject{ { "name", "Lados" }, { "fixtures", ids({ a, c }) } },
                                  QJsonObject{ { "name", "Centro" }, { "fixtures", ids({ b }) } } };
    layout["out"] = ids({ e });

    QList<Fixture *> all = { a, b, c, d, e };
    QCOMPARE(WebAccessLive::designZoneMap(all, layout), QList<int>({ 0, 1, 0, 0, -1 }));
    // no zones: the old rule, every other fixture
    QCOMPARE(WebAccessLive::designZoneMap(all, QJsonObject()), QList<int>({ 0, 1, 0, 1, 0 }));

    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Festa","color":"ff0000","alt":"0000ff","level":255,"effect":0,"fade":0},
        {"title":"Verde","color":"ff0000","alt":"0000ff","color3":"00ff00","level":255,"effect":0,"fade":0}
    ])").array();
    quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Zonas", nullptr, layout);
    Chaser *cues = qobject_cast<Chaser *>(m_doc->function(id));
    QVERIFY(cues != nullptr);
    Scene *festa = qobject_cast<Scene *>(m_doc->function(cues->stepAt(0)->fid));
    QCOMPARE(festa->value(a->id(), 2), uchar(255));   // sides red
    QCOMPARE(festa->value(c->id(), 2), uchar(255));
    QCOMPARE(festa->value(b->id(), 4), uchar(255));   // centre blue
    QCOMPARE(festa->value(b->id(), 2), uchar(0));
    QCOMPARE(festa->value(d->id(), 2), uchar(255));   // the new light plays in zone 1
    QVERIFY(!festa->fixtures().contains(e->id()));    // the front light is left alone

    // a third zone: its own colour where the cue has one, zone 1's otherwise
    layout["zones"] = QJsonArray{ layout.value("zones").toArray().at(0), layout.value("zones").toArray().at(1),
                                  QJsonObject{ { "name", "Nova" }, { "fixtures", ids({ d }) } } };
    id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Zonas", nullptr, layout);
    cues = qobject_cast<Chaser *>(m_doc->function(id));
    festa = qobject_cast<Scene *>(m_doc->function(cues->stepAt(0)->fid));
    Scene *verde = qobject_cast<Scene *>(m_doc->function(cues->stepAt(1)->fid));
    QCOMPARE(festa->value(d->id(), 2), uchar(255));
    QCOMPARE(verde->value(d->id(), 3), uchar(255));
    QCOMPARE(verde->value(d->id(), 2), uchar(0));

    // what a fixture shows
    QByteArray dmx(64, 0);
    dmx[0] = char(128); dmx[2] = char(255); dmx[3] = char(128);
    double bright = 0;
    QCOMPARE(WebAccessLive::fixtureOutputColor(a, dmx, &bright), QColor(255, 128, 0));
    QVERIFY(qAbs(bright - 128.0 / 255.0) < 0.01);
    dmx[0] = 0;
    WebAccessLive::fixtureOutputColor(a, dmx, &bright);
    QCOMPARE(bright, 0.0);

    // record a cue from the stage: sides red full, centre blue at half
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(QJsonObject{
        { "title", "Zonas" }, { "zones", layout.value("zones") }, { "out", layout.value("out") },
        { "design", scenes } }).toJson(QJsonDocument::Compact)));
    {
        WebAccessLive live(m_doc);
        live.handleCommand(QStringList() << "fxset" << QString("%1,%2").arg(a->id()).arg(c->id()) << "color" << "ff0000");
        live.handleCommand(QStringList() << "fxset" << QString("%1,%2").arg(a->id()).arg(c->id()) << "level" << "255");
        live.handleCommand(QStringList() << "fxset" << QString::number(b->id()) << "color" << "0000ff");
        live.handleCommand(QStringList() << "fxset" << QString::number(b->id()) << "level" << "128");
        live.handleCommand(QStringList() << "fxset" << QString::number(d->id()) << "color" << "00ff00");
        live.handleCommand(QStringList() << "fxset" << QString::number(d->id()) << "level" << "255");
        QList<Universe*> unis = m_doc->inputOutputMap()->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        m_doc->inputOutputMap()->releaseUniverses(false);

        const QString reply = live.handleCommand(QStringList() << "designcapture" << "0");
        QVERIFY(reply.startsWith("LIVE|script|"));
        const QJsonObject script = QJsonDocument::fromJson(reply.mid(12).toUtf8()).object();
        const QJsonObject cue = script.value("design").toArray().at(0).toObject();
        QCOMPARE(cue.value("color").toString(), QString("ff0000"));
        QCOMPARE(cue.value("alt").toString(), QString("000080"));   // half as bright as the sides
        QCOMPARE(cue.value("color3").toString(), QString("00ff00"));
        QCOMPARE(cue.value("level").toInt(), 255);
        QCOMPARE(cue.value("title").toString(), QString("Festa"));   // the rest of the cue stays
        QVERIFY(m_doc->extraData("live.script").contains("000080"));
        QCOMPARE(live.handleCommand(QStringList() << "designcapture" << "9"), QString("LIVE|scripterror"));
    }

    // the play created again with the light left out, while it runs: the
    // cue list keeps its id, the Teatro must play the new functions
    {
        WebAccessLive live(m_doc);
        // what the Teatro sends out: the blue of the centre light (b, address 10)
        auto blueOf = [&live, this](Fixture *f)
        {
            QList<Universe*> unis = m_doc->inputOutputMap()->claimUniverses();
            live.writeDMX(m_doc->masterTimer(), unis);
            for (Universe *u : unis) u->processFaders(20);
            const int v = uchar(unis[0]->preGMValue(int(f->address() + 4)));
            m_doc->inputOutputMap()->releaseUniverses(false);
            return v;
        };
        live.handleCommand(QStringList() << "cuegoto" << QString::number(id) << "0");
        QTest::qWait(100);
        QCOMPARE(blueOf(b), 255);     // Festa: the centre is blue
        QJsonObject out = layout;
        out["out"] = ids({ e, b });
        const quint32 again = WebAccessLive::createDesignFunctions(m_doc, scenes, "Zonas", nullptr, out);
        // QLC+ often gives it the same id again (the ids were freed): either way
        // GO must play the new looks
        live.handleCommand(QStringList() << "cuegoto" << QString::number(again) << "0");
        QCOMPARE(live.cueIndex(), 0);
        QTest::qWait(100);
        blueOf(b);                    // the fader is rebuilt on the next tick
        QCOMPARE(blueOf(b), 0);       // left out now
        QCOMPARE(blueOf(a), 0);
        Chaser *list = qobject_cast<Chaser *>(m_doc->function(again));
        Scene *now = qobject_cast<Scene *>(m_doc->function(list->stepAt(0)->fid));
        QVERIFY(!now->fixtures().contains(b->id()));
        live.handleCommand(QStringList() << "cuerelease" << QString::number(again));
        id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Zonas", nullptr, layout);
    }

    // resume: QLC+ closes in the middle of the play, the cue is still known
    QSettings().remove("live/resume");
    {
        WebAccessLive live(m_doc);
        QCOMPARE(live.resumeMessage(id), QString("LIVE|cueresume|%1|-1").arg(id));
        live.handleCommand(QStringList() << "cuego" << QString::number(id));
        QTest::qWait(450);
        live.handleCommand(QStringList() << "cuego" << QString::number(id));
        QCOMPARE(live.cueIndex(), 1);
        // while the play runs there is nothing to resume
        QCOMPARE(live.resumeMessage(id), QString("LIVE|cueresume|%1|-1").arg(id));
    }
    {
        WebAccessLive again(m_doc);   // QLC+ opened again
        const QString msg = again.resumeMessage(id);
        QVERIFY2(msg.startsWith(QString("LIVE|cueresume|%1|1|2|Verde|").arg(id)), qPrintable(msg));
        again.handleCommand(QStringList() << "cuegoto" << QString::number(id) << "1");
        QCOMPARE(again.cueIndex(), 1);
        // stopping the play on purpose forgets it
        again.handleCommand(QStringList() << "cuerelease" << QString::number(id));
        QCOMPARE(again.resumeMessage(id), QString("LIVE|cueresume|%1|-1").arg(id));
    }
}

QTEST_MAIN(WebAccessLive_Test)

void WebAccessLive_Test::rehearsalAndCueSheet()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *a = buildCustom(m_doc, 0, chans);
    Fixture *b = buildCustom(m_doc, 3, chans);
    a->setName("BT270 Esquerda");
    b->setName("Amazon centro");

    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Abertura","color":"ff0000","alt":"0000ff","level":255,"effect":0,"fade":3000,"reason":"Entram os anjos"},
        {"title":"Neve","color":"ffffff","alt":"00ffff","level":128,"effect":2,"fade":0,"reason":"Começa a música"},
        {"title":"3.º ano – Final","color":"ffcc00","alt":"ffcc00","level":255,"effect":0,"fade":1000,"reason":"Vénia"}
    ])").array();
    QJsonObject script{ { "title", "Natal" }, { "design", scenes },
                        { "zones", QJsonArray{ QJsonObject{ { "name", "Fundo lados" }, { "fixtures", QJsonArray{ int(a->id()) } } },
                                               QJsonObject{ { "name", "Fundo centro" }, { "fixtures", QJsonArray{ int(b->id()) } } } } } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Natal", nullptr, script);
    QVERIFY(id != Function::invalidId());
    const QString fid = QString::number(id);

    {
        WebAccessLive live(m_doc);
        QString msg = live.handleCommand(QStringList() << "rehearsal" << "on" << fid);
        QVERIFY(msg.startsWith("LIVE|rehearsal|"));
        QJsonObject o = QJsonDocument::fromJson(msg.mid(15).toUtf8()).object();
        QCOMPARE(o.value("on").toBool(), true);

        // quick fades: the 3 s cue is on stage at once
        live.handleCommand(QStringList() << "rehearsal" << "quick" << fid << "1");
        QVERIFY(live.handleCommand(QStringList() << "cuestate").section('|', 9, 10) == "1|1");
        live.handleCommand(QStringList() << "cuego" << fid);
        QTest::qWait(50);
        QVERIFY(live.handleCommand(QStringList() << "cuestate").contains(QString("|%1|0|100|").arg(id)));

        // cue 1 on stage ~0.7 s, then GO: its time is kept
        QTest::qWait(700);
        live.handleCommand(QStringList() << "cuego" << fid);
        live.handleCommand(QStringList() << "rehearsal" << "note" << fid << "-1" << "mais azul|já");
        // a jump back does not count as a time
        QTest::qWait(600);
        live.handleCommand(QStringList() << "cueback" << fid);
        msg = live.handleCommand(QStringList() << "rehearsal" << "get" << fid);
        o = QJsonDocument::fromJson(msg.mid(15).toUtf8()).object();
        const QJsonObject cs = o.value("data").toObject().value("cues").toObject();
        QVERIFY(cs.value("1").toObject().value("last").toDouble() >= 0.6);
        QVERIFY(cs.value("1").toObject().value("last").toDouble() < 1.5);
        QCOMPARE(cs.value("1").toObject().value("n").toInt(), 1);
        QVERIFY(!cs.value("2").toObject().contains("last"));
        QCOMPARE(cs.value("2").toObject().value("notes").toArray().at(0).toObject().value("t").toString(),
                 QString("mais azul|já"));

        live.handleCommand(QStringList() << "rehearsal" << "done" << fid << "2" << "0" << "1");
        live.handleCommand(QStringList() << "rehearsal" << "off" << fid);
        QVERIFY(live.handleCommand(QStringList() << "cuestate").section('|', 9, 10) == "0|0");   // the show keeps its fades
        live.handleCommand(QStringList() << "cuerelease");
    }

    // stored in the project
    const QJsonObject stored = QJsonDocument::fromJson(m_doc->extraData("live.rehearsal").toUtf8()).object()
                                   .value(QString::fromUtf8("🎬 Natal")).toObject();
    QCOMPARE(stored.value("runs").toArray().count(), 1);
    QCOMPARE(stored.value("cues").toObject().value("2").toObject().value("notes").toArray().at(0).toObject()
                 .value("done").toBool(), true);

    // the printable sheet
    const QString html = WebAccessLive::cueSheetHtml(m_doc, id);
    QVERIFY(html.startsWith("<!DOCTYPE html>"));
    QVERIFY(html.contains("<h1>Natal</h1>"));
    QVERIFY(html.contains("Fundo lados"));
    QVERIFY(html.contains("BT270 Esquerda"));
    QVERIFY(html.contains("Entram os anjos"));
    QVERIFY(html.contains(QString::fromUtf8("<b>3.º ano – Final</b>")));   // the ordinal keeps its number
    QVERIFY(html.contains(QString::fromUtf8("vermelho")));
    QVERIFY(html.contains(QString::fromUtf8("âmbar")));
    QVERIFY(html.contains(QString::fromUtf8("respirar")));
    QVERIFY(html.contains(QString::fromUtf8("nível 50%")));
    QVERIFY(html.contains("3 s"));
    QVERIFY(html.contains("mais azul|j"));
    QVERIFY(html.contains("note done"));
    QVERIFY(!html.contains("<script"));
    // a list not made from the Guião still prints, without colours
    QVERIFY(!WebAccessLive::cueSheetHtml(m_doc, 99999).contains("<th>Cores</th>"));

    m_doc->setExtraData("live.rehearsal", QString());
    m_doc->setExtraData("live.script", QString());
}

void WebAccessLive_Test::previewAndShowCheck()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *a = buildCustom(m_doc, 0, chans);
    Fixture *b = buildCustom(m_doc, 3, chans);

    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Um","color":"ff0000","alt":"0000ff","level":255,"effect":0,"fade":0,"reason":"Abre o pano"},
        {"title":"Dois","color":"00ff00","alt":"00ff00","level":128,"effect":0,"fade":0,"reason":""},
        {"title":"Dois bis","color":"00ff00","alt":"00ff00","level":128,"effect":0,"fade":0,"reason":"Sai a Maria"}
    ])").array();
    QJsonObject script{ { "title", "Check" }, { "design", scenes } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Check", nullptr, script);
    const QString fid = QString::number(id);

    WebAccessLive live(m_doc);
    // nothing playing: the next cue is the first, red/blue by zone (parity)
    QString msg = live.handleCommand(QStringList() << "cuepreview" << fid);
    QVERIFY(msg.startsWith("LIVE|cuepreview|"));
    QJsonObject o = QJsonDocument::fromJson(msg.mid(16).toUtf8()).object();
    QCOMPARE(o.value("index").toInt(), -1);
    QCOMPARE(o.value("nextNumber").toString(), QString("1"));
    QCOMPARE(o.value("nextCue").toString(), QString("Abre o pano"));
    QJsonArray lights = o.value("lights").toArray();
    QCOMPARE(lights.count(), 2);
    QCOMPARE(lights.at(0).toObject().value("next").toString(), QString("#ff0000"));
    QCOMPARE(lights.at(1).toObject().value("next").toString(), QString("#0000ff"));
    QCOMPARE(lights.at(0).toObject().value("nowB").toDouble(), 0.0);

    // after GO: cue 1 is on stage (red), next is cue 2 at half level
    live.handleCommand(QStringList() << "cuego" << fid);
    QTest::qWait(200);
    {
        QList<Universe*> unis = m_doc->inputOutputMap()->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        m_doc->inputOutputMap()->releaseUniverses(false);
    }
    o = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << fid).mid(16).toUtf8()).object();
    QCOMPARE(o.value("index").toInt(), 0);
    lights = o.value("lights").toArray();
    QCOMPARE(lights.at(0).toObject().value("now").toString(), QString("#ff0000"));
    QVERIFY(lights.at(0).toObject().value("nowB").toDouble() > 0.9);
    QCOMPARE(lights.at(0).toObject().value("next").toString(), QString("#00ff00"));
    QVERIFY(qAbs(lights.at(0).toObject().value("nextB").toDouble() - 0.5) < 0.02);
    live.handleCommand(QStringList() << "cuerelease");

    // pre-show check
    msg = live.handleCommand(QStringList() << "showcheck" << fid);
    QVERIFY(msg.startsWith("LIVE|showcheck|"));
    const QJsonArray items = QJsonDocument::fromJson(msg.mid(15).toUtf8()).array();
    auto has = [&items](const QString &cue, const QString &part)
    {
        for (const QJsonValue &v : items)
            if (v.toObject().value("cue").toString() == cue && v.toObject().value("text").toString().contains(part))
                return true;
        return false;
    };
    QVERIFY(has("2", QString::fromUtf8("Sem deixa")));
    QVERIFY(has("3", QString::fromUtf8("Igual à cue anterior")));
    QVERIFY(!has("1", QString::fromUtf8("Sem deixa")));
    QVERIFY(has(QString(), QString::fromUtf8("nenhuma saída")));   // no output patched in the test rig
    QVERIFY(!has(QString(), QString::fromUtf8("Guião mudou")));

    // the Guião is edited after "Criar no QLC+"
    QJsonArray edited = scenes;
    edited.append(QJsonObject{ { "title", "Novo" }, { "color", "ffffff" } });
    script["design"] = edited;
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    QVERIFY(live.handleCommand(QStringList() << "showcheck" << fid).contains(QString::fromUtf8("Guião mudou")));
    m_doc->setExtraData("live.script", QString());
    Q_UNUSED(a) Q_UNUSED(b)
}

void WebAccessLive_Test::manualGoIntervalAndShowLog()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    buildCustom(m_doc, 0, chans);
    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Ato I – Abertura","color":"ff0000","level":255,"effect":0,"fade":0,"reason":"a"},
        {"title":"Ato I – Festa","color":"00ff00","level":255,"effect":0,"fade":0,"reason":"b"},
        {"title":"Ato II – Fim","color":"0000ff","level":255,"effect":0,"fade":0,"reason":"c"}
    ])").array();
    QJsonObject script{ { "title", "Log" }, { "design", scenes } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Log", nullptr, script);
    const QString fid = QString::number(id);
    auto state = [](WebAccessLive &l) { return l.handleCommand(QStringList() << "cuestate").split('|'); };

    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "cuego" << fid);           // cue 1 by GO
    QCOMPARE(state(live).at(3), QString("0"));

    // GO by hand: a big first value is a finished drag, ignored
    QTest::qWait(450);
    live.handleCommand(QStringList() << "cuemanualgo" << fid << "90");
    QCOMPARE(state(live).at(3), QString("0"));
    // a fresh drag: starts cue 2 waiting for the fader
    live.handleCommand(QStringList() << "cuemanualgo" << fid << "5");
    QStringList st = state(live);
    QCOMPARE(st.at(3), QString("1"));
    QCOMPARE(st.at(7), QString("1"));                                // manual transition
    QCOMPARE(st.at(6), QString("0"));                                // the GO button keeps its own fades
    live.handleCommand(QStringList() << "cuemanualgo" << fid << "60");
    QCOMPARE(state(live).at(4), QString("60"));
    live.handleCommand(QStringList() << "cuemanualgo" << fid << "100");
    st = state(live);
    QCOMPARE(st.at(7), QString("0"));                                // completed
    QCOMPARE(st.at(4), QString("100"));
    // pulling it back does not start another cue
    live.handleCommand(QStringList() << "cuemanualgo" << fid << "100");
    QCOMPARE(state(live).at(3), QString("1"));

    // interval: countdown with the work light
    st = live.handleCommand(QStringList() << "interval" << "start" << "600" << "1").split('|');
    QVERIFY(st.at(11).toInt() >= 599 && st.at(11).toInt() <= 600);
    QCOMPARE(st.at(12), QString("600"));
    QCOMPARE(st.at(8), QString("1"));                                // work light on
    st = live.handleCommand(QStringList() << "interval" << "add" << "-120").split('|');
    QVERIFY(st.at(11).toInt() >= 479 && st.at(11).toInt() <= 480);
    QTest::qWait(300);
    st = live.handleCommand(QStringList() << "interval" << "stop").split('|');
    QCOMPARE(st.at(11), QString());
    QCOMPARE(st.at(8), QString("0"));                                // back as it was

    QTest::qWait(450);
    live.handleCommand(QStringList() << "cuego" << fid);             // cue 3
    QTest::qWait(450);
    live.handleCommand(QStringList() << "cueback" << fid);           // back to 2
    QString msg = live.handleCommand(QStringList() << "showlog" << fid);
    QVERIFY(msg.startsWith(QString("LIVE|showlog|%1|").arg(id)));
    QJsonArray list = QJsonDocument::fromJson(msg.section('|', 3).toUtf8()).array();
    QCOMPARE(list.count(), 1);
    QCOMPARE(list.at(0).toObject().value("live").toBool(), true);
    QCOMPARE(list.at(0).toObject().value("gos").toInt(), 3);
    QCOMPARE(list.at(0).toObject().value("backs").toInt(), 1);
    QVERIFY(list.at(0).toObject().value("interval").toDouble() > 0.2);
    live.handleCommand(QStringList() << "cuerelease");
    list = QJsonDocument::fromJson(live.handleCommand(QStringList() << "showlog" << fid).section('|', 3).toUtf8()).array();
    QCOMPARE(list.at(0).toObject().value("live").toBool(), false);

    const QString html = WebAccessLive::showLogHtml(m_doc, id, -1);
    QVERIFY(html.contains(QString::fromUtf8("Registo do espetáculo")));
    QVERIFY(html.contains(QString::fromUtf8("Por ato")));
    QVERIFY(html.contains("Ato II"));
    QVERIFY(html.contains("Intervalo (previsto 8:00)"));
    QVERIFY(html.contains("(BACK)"));

    // a single GO is a test, not a show: not kept
    live.handleCommand(QStringList() << "cuego" << fid);
    live.handleCommand(QStringList() << "cuerelease");
    list = QJsonDocument::fromJson(live.handleCommand(QStringList() << "showlog" << fid).section('|', 3).toUtf8()).array();
    QCOMPARE(list.count(), 1);
    m_doc->setExtraData("live.showlog", QString());
    m_doc->setExtraData("live.script", QString());
}

void WebAccessLive_Test::panicSneakAndGotoTime()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour);
    Fixture *f = buildCustom(m_doc, 0, chans);
    InputOutputMap *io = m_doc->inputOutputMap();
    io->setBlackout(false);
    io->setGrandMasterValue(255);
    WebAccessLive live(m_doc);
    auto frame = [&]()
    {
        QList<Universe*> unis = io->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        const uchar v = uchar(unis.at(0)->preGMValue(0));
        io->releaseUniverses(false);
        return int(v);
    };

    // gentle panic: the grand master goes down, then blackout with the master back up
    live.handleCommand(QStringList() << "panic" << "0.4");
    QTest::qWait(150);
    QVERIFY(io->grandMasterValue() < 255 && io->grandMasterValue() > 0);
    QVERIFY(!io->blackout());
    QTest::qWait(450);
    QVERIFY(io->blackout());
    QCOMPARE(int(io->grandMasterValue()), 255);
    io->setBlackout(false);
    // pressed again during the fade: black at once
    live.handleCommand(QStringList() << "panic" << "5");
    QTest::qWait(60);
    live.handleCommand(QStringList() << "panic");
    QVERIFY(io->blackout());
    QCOMPARE(int(io->grandMasterValue()), 255);
    // BLACKOUT during the fade cancels it, the lights stay on
    io->setBlackout(false);
    live.handleCommand(QStringList() << "panic" << "5");
    QTest::qWait(60);
    live.handleCommand(QStringList() << "blackoutToggle");
    QVERIFY(!io->blackout());
    QCOMPARE(int(io->grandMasterValue()), 255);

    // sneak: the phone's full light fades out instead of snapping
    live.handleCommand(QStringList() << "highlight" << QString::number(f->id()) << "1");
    QCOMPARE(frame(), 255);
    live.handleCommand(QStringList() << "sneak" << "0.6");
    QTest::qWait(280);
    const int mid = frame();
    QVERIFY2(mid > 40 && mid < 215, qPrintable(QString::number(mid)));
    QTest::qWait(450);
    QCOMPARE(frame(), 0);
    frame();
    QCOMPARE(frame(), 0);
}

void WebAccessLive_Test::startPlayCueViewAndCascade()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *a = buildCustom(m_doc, 0, chans);
    Fixture *b = buildCustom(m_doc, 3, chans);
    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"Abre","color":"ff0000","alt":"0000ff","level":255,"effect":0,"fade":0,"reason":"Entra o coro","cascade":1.5},
        {"title":"Fecha","color":"00ff00","level":255,"effect":0,"fade":0,"reason":"Vénia","cascade":-1}
    ])").array();
    QJsonObject script{ { "title", "Abertura" }, { "design", scenes } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Abertura", nullptr, script);
    const QString fid = QString::number(id);

    // the cascade is in the cues: zone 2 (b) 1.5 s after zone 1; reversed in cue 2
    const Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(id));
    TheatreCueEngine::Cue c1, c2;
    TheatreCueEngine::unpackNote(chaser->steps().at(0).note, 0, c1);
    TheatreCueEngine::unpackNote(chaser->steps().at(1).note, 1, c2);
    QCOMPARE(c1.fixtureDelayMs.value(b->id()), 1500);
    QVERIFY(!c1.fixtureDelayMs.contains(a->id()));
    QCOMPARE(c2.fixtureDelayMs.value(a->id()), 1000);
    QVERIFY(!c2.fixtureDelayMs.contains(b->id()));
    QVERIFY(WebAccessLive::cueSheetHtml(m_doc, id).contains("cascata 1.5 s"));

    WebAccessLive live(m_doc);
    // the sound screen before the play: the Guião list, nothing on stage
    QJsonObject v = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cueview").mid(13).toUtf8()).object();
    QCOMPARE(v.value("title").toString(), QString("Abertura"));
    QCOMPARE(v.value("index").toInt(), -1);
    QCOMPARE(v.value("next").toArray().at(0).toObject().value("cue").toString(), QString("Entra o coro"));

    // "Começar peça" with the work light on: it fades, then cue 1
    live.handleCommand(QStringList() << "cueworklight" << "1");
    QStringList st = live.handleCommand(QStringList() << "cuestart" << fid << "0.3" << "0.2").split('|');
    QCOMPARE(st.at(8), QString("0"));                          // work light off (fading)
    QVERIFY(st.at(14).toInt() >= 1);                           // counting down to the GO
    QCOMPARE(st.at(3), QString("-1"));
    QTest::qWait(800);
    st = live.handleCommand(QStringList() << "cuestate").split('|');
    QCOMPARE(st.at(3), QString("0"));
    QCOMPARE(st.at(14), QString());
    v = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cueview").mid(13).toUtf8()).object();
    QCOMPARE(v.value("now").toObject().value("n").toString(), QString("1"));
    QCOMPARE(v.value("next").toArray().at(0).toObject().value("cue").toString(), QString::fromUtf8("Vénia"));

    // GO by hand during the countdown wins: no jump back to cue 1 afterwards
    live.handleCommand(QStringList() << "cuerelease");
    live.handleCommand(QStringList() << "cuestart" << fid << "0" << "0.8");
    live.handleCommand(QStringList() << "cuego" << fid);
    QTest::qWait(450);
    live.handleCommand(QStringList() << "cuego" << fid);
    QTest::qWait(700);                                         // past the countdown
    QCOMPARE(live.handleCommand(QStringList() << "cuestate").split('|').at(3), QString("1"));

    // pressed twice = cancelled
    live.handleCommand(QStringList() << "cuerelease");
    live.handleCommand(QStringList() << "cuestart" << fid << "0" << "0.3");
    live.handleCommand(QStringList() << "cuestart" << fid);
    QTest::qWait(500);
    QCOMPARE(live.handleCommand(QStringList() << "cuestate").split('|').at(3), QString("-1"));
    m_doc->setExtraData("live.script", QString());
}

void WebAccessLive_Test::gotoTimeInput()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour);
    buildCustom(m_doc, 0, chans);
    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"A","color":"ffffff","level":255,"fade":4000},
        {"title":"B","color":"ff0000","level":255,"fade":4000}
    ])").array();
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Goto", nullptr, QJsonObject());
    const QString fid = QString::number(id);
    WebAccessLive live(m_doc);
    auto progress = [&live]() { return live.handleCommand(QStringList() << "cuestate").split('|').at(4).toInt(); };

    live.handleCommand(QStringList() << "cuegotonum" << fid << "1" << "0");     // 0 s: at once
    QCOMPARE(progress(), 100);
    live.handleCommand(QStringList() << "cuegotonum" << fid << "2" << "abc");   // invalid: the cue's 4 s fade
    QVERIFY(progress() < 50);
    live.handleCommand(QStringList() << "cuegotonum" << fid << "1" << "-3");    // negative: the cue's fade
    QVERIFY(progress() < 50);
    live.handleCommand(QStringList() << "cuegotonum" << fid << "2" << "0,0");   // decimal comma: 0 s
    QCOMPARE(progress(), 100);
    live.handleCommand(QStringList() << "cuerelease");
}

void WebAccessLive_Test::preshowAndAgenda()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
          << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *a = buildCustom(m_doc, 0, chans);
    Fixture *out = buildCustom(m_doc, 3, chans);     // set "out of the play" in the Guião
    const QJsonArray scenes = QJsonDocument::fromJson(R"([{"title":"Abre","color":"ff0000","level":255,"fade":0}])").array();
    QJsonObject script{ { "title", "Pre" }, { "design", scenes },
                        { "zones", QJsonArray{ QJsonObject{ { "name", "Fundo" }, { "fixtures", QJsonArray{ int(a->id()) } } } } },
                        { "out", QJsonArray{ int(out->id()) } } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Pre", nullptr, script);
    InputOutputMap *io = m_doc->inputOutputMap();
    WebAccessLive live(m_doc);
    auto frame = [&](int ch)
    {
        QList<Universe*> unis = io->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        const int v = uchar(unis.at(0)->preGMValue(ch));
        io->releaseUniverses(false);
        return v;
    };

    // blue at 50%, fading in over 0.4 s; the light out of the play stays dark
    QString msg = live.handleCommand(QStringList() << "preshow" << "on" << "#0000ff" << "128" << "0.4");
    QVERIFY(msg.startsWith("LIVE|preshow|"));
    QTest::qWait(200);
    const int mid = frame(2);
    QVERIFY2(mid > 20 && mid < 110, qPrintable(QString::number(mid)));
    QTest::qWait(350);
    QCOMPARE(frame(2), 128);
    QCOMPARE(frame(0), 0);
    QCOMPARE(frame(5), 0);                                      // "Fora da peça"
    QCOMPARE(live.handleCommand(QStringList() << "cuestate").split('|').at(15), QString("1"));

    // GO: the pre-show gives way to cue 1 (red), crossfading, never through black
    live.handleCommand(QStringList() << "cuego" << QString::number(id));
    QTest::qWait(1500);
    QVERIFY(frame(0) > 60 && frame(2) > 10);                    // half way: both
    QTest::qWait(1700);
    QCOMPARE(frame(0), 255);
    QCOMPARE(frame(2), 0);
    QCOMPARE(live.handleCommand(QStringList() << "cuestate").split('|').at(15), QString("0"));
    live.handleCommand(QStringList() << "cuerelease");

    // the choice (colour, level, fade) is kept in the project; bad values are fixed
    msg = live.handleCommand(QStringList() << "preshow" << "save" << R"({"color":"#ffb040","level":999,"fade":-3})");
    QVERIFY(msg.startsWith("LIVE|preshow|"));
    const QJsonObject saved = QJsonDocument::fromJson(msg.mid(13).toUtf8()).object().value("saved").toObject();
    QCOMPARE(saved.value("color").toString(), QString("#ffb040"));
    QCOMPARE(saved.value("level").toInt(), 255);
    QCOMPARE(saved.value("fade").toDouble(), 0.0);
    QVERIFY(m_doc->extraData("live.preshow").contains("ffb040"));
    // the old time-of-day agenda is gone: the command does nothing
    QVERIFY(live.handleCommand(QStringList() << "agenda" << "get").isEmpty() ||
            !live.handleCommand(QStringList() << "agenda" << "get").startsWith("LIVE|agenda"));
    m_doc->setExtraData("live.preshow", QString());
    m_doc->setExtraData("live.script", QString());
}

void WebAccessLive_Test::scenePads()
{
    // lights like the BT270: dimmer + RGB
    auto rig = [&]() {
        QList<QLCChannel*> chans;
        chans << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour)
              << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red)
              << makeChannel("Green", QLCChannel::Intensity, QLCChannel::Green)
              << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
        return chans;
    };
    buildCustom(m_doc, 0, rig());
    buildCustom(m_doc, 4, rig());
    Fixture *out = buildCustom(m_doc, 8, rig());
    const QJsonArray scenes = QJsonDocument::fromJson(R"([{"title":"Abre","color":"ff0000","level":255,"fade":0}])").array();
    QJsonObject script{ { "title", "Pads" }, { "design", scenes }, { "out", QJsonArray{ int(out->id()) } } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Pads", nullptr, script);
    InputOutputMap *io = m_doc->inputOutputMap();
    io->setBlackout(false);
    WebAccessLive live(m_doc);
    auto frame = [&]()
    {
        QList<Universe*> unis = io->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        QByteArray v = unis.at(0)->preGMValues().left(12);
        io->releaseUniverses(false);
        return v;
    };
    auto at = [](const QByteArray &f, int ch) { return int(uchar(f.at(ch))); };
    auto state = [&](int field) { return live.handleCommand(QStringList() << "state").split('|').value(field); };

    // cue 1 on stage: red, full
    live.handleCommand(QStringList() << "cuego" << QString::number(id));
    QByteArray f = frame();
    QCOMPARE(at(f, 0), 255);
    QCOMPARE(at(f, 1), 255);

    // Tudo preto: every intensity channel of the play at 0, over the cue; no blackout
    QString msg = live.handleCommand(QStringList() << "pad" << "preto" << "0");
    QVERIFY(msg.startsWith("LIVE|pads|preto|"));
    f = frame(); f = frame();
    for (int ch = 0; ch < 8; ch++)
        QCOMPARE(at(f, ch), 0);
    QVERIFY(!io->blackout());
    QCOMPARE(state(21), QString("preto"));

    // Dança after Tudo preto lights up (autopilot on the lights of the play only)
    live.handleCommand(QStringList() << "pad" << "danca" << "0");
    f = frame();
    QCOMPARE(at(f, 0), 255);
    QVERIFY(at(f, 1) + at(f, 2) + at(f, 3) > 0);
    QCOMPARE(state(17), QString("1"));                          // autopilot on
    QCOMPARE(at(f, 8), 0);                                      // "Fora da peça" untouched

    // Calmo: the autopilot of Dança stops; blue / purple by zone
    live.handleCommand(QStringList() << "pad" << "calmo" << "0");
    QCOMPARE(state(17), QString("0"));
    QCOMPARE(state(21), QString("calmo"));

    // a recipe changed and kept in the project; bad values are fixed or dropped
    msg = live.handleCommand(QStringList() << "pad" << "save" << "venia" << R"({"color":"#00ff00","level":999,"speed":-4,"color2":"nope"})");
    QJsonArray pads = QJsonDocument::fromJson(msg.section('|', 3).toUtf8()).array();
    QJsonObject venia;
    for (const QJsonValue &v : pads)
        if (v.toObject().value("id").toString() == "venia")
            venia = v.toObject();
    QCOMPARE(venia.value("color").toString(), QString("#00ff00"));
    QCOMPARE(venia.value("level").toInt(), 255);
    QCOMPARE(venia.value("speed").toInt(), 0);
    QCOMPARE(venia.value("changed").toBool(), true);
    live.handleCommand(QStringList() << "pad" << "venia" << "0");
    f = frame();
    QCOMPARE(at(f, 2), 255);                                    // green, as saved
    QCOMPARE(at(f, 1), 0);
    live.handleCommand(QStringList() << "pad" << "reset" << "venia");
    QVERIFY(!m_doc->extraData("live.pads").contains("venia"));

    // tapping the active pad again: back to the cue (sneak), no override left
    live.handleCommand(QStringList() << "pad" << "venia" << "0");
    live.handleCommand(QStringList() << "pad" << "venia" << "0.2");
    QCOMPARE(state(21), QString());
    QTest::qWait(350);
    frame(); f = frame();
    QCOMPARE(at(f, 1), 255);                                    // red cue again
    QCOMPARE(at(f, 2), 0);

    // a GO while a pad is on: the lights go back to the play (the next cue shows)
    live.handleCommand(QStringList() << "pad" << "preto" << "0");
    frame(); f = frame();
    QCOMPARE(at(f, 1), 0);
    live.handleCommand(QStringList() << "cuerelease");
    live.handleCommand(QStringList() << "pad" << "preto" << "0");
    QTest::qWait(450);
    live.handleCommand(QStringList() << "cuego" << QString::number(id));
    QCOMPARE(state(21), QString());
    QTest::qWait(2200);
    frame(); f = frame();
    QCOMPARE(at(f, 1), 255);                                    // cue 1 red, not the black pad

    // a change by hand ends the pad: a second tap would not sneak it away
    live.handleCommand(QStringList() << "pad" << "natal" << "0");
    live.handleCommand(QStringList() << "fxset" << "all" << "color" << "0000ff");
    QCOMPARE(state(21), QString());

    // the first pad over a lit cue fades from the cue, not through black
    live.handleCommand(QStringList() << "release");
    frame(); frame();
    QTest::qWait(100);
    frame(); f = frame();
    QCOMPARE(at(f, 0), 255);                                    // cue: dimmer full
    live.handleCommand(QStringList() << "pad" << "venia" << "1");
    QTest::qWait(150);
    frame(); f = frame();
    QVERIFY2(at(f, 0) > 200, qPrintable(QString::number(at(f, 0))));   // no dip at the start
    live.handleCommand(QStringList() << "pad" << "off" << "0");

    // unknown pad / bad fade: nothing breaks
    QVERIFY(live.handleCommand(QStringList() << "pad" << "xyz" << "abc").startsWith("LIVE|pads|"));
    QVERIFY(live.handleCommand(QStringList() << "pad").startsWith("LIVE|pads|"));
    live.handleCommand(QStringList() << "cuerelease");
    m_doc->setExtraData("live.script", QString());
    m_doc->setExtraData("live.pads", QString());
}

void WebAccessLive_Test::padWaveFollowsStage()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour)
          << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *f0 = buildCustom(m_doc, 0, chans);
    QList<QLCChannel*> c1; c1 << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour) << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *f1 = buildCustom(m_doc, 2, c1);
    QList<QLCChannel*> c2; c2 << makeChannel("Dimmer", QLCChannel::Intensity, QLCChannel::NoColour) << makeChannel("Blue", QLCChannel::Intensity, QLCChannel::Blue);
    Fixture *f2 = buildCustom(m_doc, 4, c2);
    // the stage plot as the Palco tab stores it, reversed: id 2 is on the left
    const QJsonObject stage{ { "fixtures", QJsonObject{
        { QString::number(f0->id()), QJsonObject{ { "x", 0.9 }, { "y", 0.5 } } },
        { QString::number(f1->id()), QJsonObject{ { "x", 0.5 }, { "y", 0.5 } } },
        { QString::number(f2->id()), QJsonObject{ { "x", 0.1 }, { "y", 0.5 } } } } }, { "zones", QJsonArray() } };
    m_doc->setExtraData("live.stage", QString::fromUtf8(QJsonDocument(stage).toJson(QJsonDocument::Compact)));
    InputOutputMap *io = m_doc->inputOutputMap();
    WebAccessLive live(m_doc);
    live.handleCommand(QStringList() << "pad" << "onda" << "0");
    // the dimmer of each light over time: the peak must reach f2, then f1, then f0
    QList<int> peakOrder;
    int last = -1;
    for (int i = 0; i < 60 && peakOrder.count() < 3; i++)
    {
        QList<Universe*> unis = io->claimUniverses();
        live.writeDMX(m_doc->masterTimer(), unis);
        for (Universe *u : unis) u->processFaders(20);
        const QByteArray v = unis.at(0)->preGMValues();
        io->releaseUniverses(false);
        const int d[3] = { uchar(v.at(0)), uchar(v.at(2)), uchar(v.at(4)) };
        int top = 0;
        for (int k = 1; k < 3; k++)
            if (d[k] > d[top]) top = k;
        if (d[top] > 200 && top != last)
        {
            last = top;
            peakOrder.append(top);
        }
        QTest::qWait(60);
    }
    QVERIFY2(peakOrder.count() >= 3, qPrintable(QString::number(peakOrder.count())));
    // left to right on the stage = fixture 2, 1, 0 (a cyclic shift of it is fine)
    const QString seq = QString("%1%2%3").arg(peakOrder.at(0)).arg(peakOrder.at(1)).arg(peakOrder.at(2));
    QVERIFY2(QString("210210").contains(seq), qPrintable(seq));
    live.handleCommand(QStringList() << "pad" << "off" << "0");
    m_doc->setExtraData("live.stage", QString());
}

void WebAccessLive_Test::techNotes()
{
    QList<QLCChannel*> chans;
    chans << makeChannel("Red", QLCChannel::Intensity, QLCChannel::Red);
    buildCustom(m_doc, 0, chans);
    const QJsonArray scenes = QJsonDocument::fromJson(R"([
        {"title":"A","color":"ff0000","level":255,"reason":"Abre","tech":"SALA: luz CENTRO 11"},
        {"title":"B","color":"00ff00","level":255,"reason":"Fecha","tech":"<b>MICRO</b> & SOM: parar no segundo 13"}
    ])").array();
    QJsonObject script{ { "title", "Tech" }, { "design", scenes } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact)));
    const quint32 id = WebAccessLive::createDesignFunctions(m_doc, scenes, "Tech", nullptr, script);
    WebAccessLive live(m_doc);

    // the sound screen: notes of the next cues (before the play: cue 1 next)
    QJsonObject v = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cueview").mid(13).toUtf8()).object();
    QCOMPARE(v.value("next").toArray().at(0).toObject().value("tech").toString(), QString("SALA: luz CENTRO 11"));
    live.handleCommand(QStringList() << "cuego" << QString::number(id));
    v = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cueview").mid(13).toUtf8()).object();
    QCOMPARE(v.value("now").toObject().value("tech").toString(), QString("SALA: luz CENTRO 11"));
    QVERIFY(v.value("next").toArray().at(0).toObject().value("tech").toString().startsWith("<b>MICRO"));
    // the operator view: the note of the next cue
    const QJsonObject pv = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << QString::number(id)).mid(16).toUtf8()).object();
    QVERIFY(pv.value("nextTech").toString().contains("segundo 13"));
    // the printed sheet: escaped, never raw HTML
    const QString html = WebAccessLive::cueSheetHtml(m_doc, id);
    QVERIFY(html.contains(QString::fromUtf8("☐ luz CENTRO 11")));            // in the hall column
    QVERIFY(!html.contains(QString::fromUtf8("🔧 SALA:")));                   // not repeated in the 🔧 note
    QVERIFY(html.contains("&lt;b&gt;MICRO&lt;/b&gt; &amp; SOM"));
    QVERIFY(!html.contains("<b>MICRO</b>"));
    live.handleCommand(QStringList() << "cuerelease");

    // hall desk (analog faders): the SALA part of the notes, one step per ';', words kept
    const QJsonArray hall = QJsonDocument::fromJson(R"([
        {"title":"H1","color":"ff0000","reason":"a","tech":"SOM: pausa · SALA: desligar luzes; esperar → luz CENTRO 11 · MICRO: x"},
        {"title":"H2","color":"ff0000","reason":"b","tech":"MICRO: só micros"},
        {"title":"H3","color":"ff0000","reason":"c","tech":"SALA: luz <DIREITA> 6"}
    ])").array();
    QJsonObject hs{ { "title", "Hall" }, { "design", hall },
                    { "hallDesk", QJsonArray{ QJsonObject{ { "label", "?" }, { "name", "Luz de palco" } },
                                              QJsonObject{ { "label", "11" }, { "name", "Centro" } } } } };
    m_doc->setExtraData("live.script", QString::fromUtf8(QJsonDocument(hs).toJson(QJsonDocument::Compact)));
    const quint32 hid = WebAccessLive::createDesignFunctions(m_doc, hall, "Hall", nullptr, hs);
    const QJsonObject before = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << QString::number(hid)).mid(16).toUtf8()).object();
    QCOMPARE(before.value("nextHall").toArray().count(), 2);            // cue 1 is next
    QTest::qWait(450);                                                    // past the double-GO guard
    live.handleCommand(QStringList() << "cuego" << QString::number(hid));
    v = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cueview").mid(13).toUtf8()).object();
    const QJsonArray steps = v.value("now").toObject().value("hall").toArray();
    QCOMPARE(steps.count(), 2);
    QCOMPARE(steps.at(0).toString(), QString("desligar luzes"));
    QCOMPARE(steps.at(1).toString(), QString::fromUtf8("esperar → luz CENTRO 11"));
    QCOMPARE(v.value("next").toArray().at(0).toObject().value("hall").toArray().count(), 0);   // no SALA: no step
    // sound desk: SOM as written, MICRO marked, in the order of the notes
    const QJsonArray snd = v.value("now").toObject().value("sound").toArray();
    QCOMPARE(snd.count(), 2);
    QCOMPARE(snd.at(0).toString(), QString("pausa"));
    QCOMPARE(snd.at(1).toString(), QString("micro: x"));
    QCOMPARE(v.value("next").toArray().at(0).toObject().value("sound").toArray().at(0).toString(), QString::fromUtf8("micro: só micros"));
    QCOMPARE(v.value("next").toArray().at(1).toObject().value("sound").toArray().count(), 0);
    const QJsonObject hp = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << QString::number(hid)).mid(16).toUtf8()).object();
    QCOMPARE(hp.value("nowHall").toArray().count(), 2);
    QCOMPARE(hp.value("nextHall").toArray().count(), 0);
    QCOMPARE(hp.value("nowSound").toArray().count(), 2);
    QCOMPARE(hp.value("nextSound").toArray().count(), 1);
    const QString hsheet = WebAccessLive::cueSheetHtml(m_doc, hid);
    QVERIFY(hsheet.contains(QString::fromUtf8("<th>Mesa da sala</th>")));
    QVERIFY(hsheet.contains(QString::fromUtf8("☐ luz &lt;DIREITA&gt; 6")));
    QVERIFY(hsheet.contains(QString::fromUtf8("<th>Mesa de som</th>")));
    QVERIFY(hsheet.contains(QString::fromUtf8("☐ micro: só micros")));
    const QString check = live.handleCommand(QStringList() << "showcheck" << QString::number(hid));
    QVERIFY(check.contains(QString::fromUtf8("2 cues pedem para mexer na mesa da sala")));
    QVERIFY(check.contains(QString::fromUtf8("2 cues têm indicações para a mesa de som")));
    QVERIFY(check.contains(QString::fromUtf8("«Luz de palco» ainda não tem número")));
    QVERIFY(!check.contains(QString::fromUtf8("«Centro» ainda")));
    // hall cues with DMX lights on: flagged (H1 and H3 are red), H2 has no hall step
    QVERIFY(check.contains(QString::fromUtf8("Cue 1 tem indicações para a mesa da sala mas os focos DMX estão acesos")));
    QVERIFY(check.contains(QString::fromUtf8("Cue 3 tem indicações para a mesa da sala")));
    QVERIFY(!check.contains(QString::fromUtf8("Cue 2 tem indicações para a mesa da sala")));
    // in a blackout the preview shows black, and says so
    m_doc->inputOutputMap()->setBlackout(true);
    const QJsonObject bp = QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << QString::number(hid)).mid(16).toUtf8()).object();
    QVERIFY(bp.value("blackout").toBool());
    for (const QJsonValue &l : bp.value("lights").toArray())
        QCOMPARE(l.toObject().value("nowB").toDouble(), 0.0);
    m_doc->inputOutputMap()->setBlackout(false);
    // lights patched nowhere: the state says so (red banner on /live)
    QVERIFY(!m_doc->fixtures().isEmpty());
    const QStringList st = live.handleCommand(QStringList() << "state").split('|');
    QVERIFY(st.count() > 22);
    QVERIFY(st.at(22).contains(QString::fromUtf8("sem saída")));
    QVERIFY(!QJsonDocument::fromJson(live.handleCommand(QStringList() << "cuepreview" << QString::number(hid)).mid(16).toUtf8()).object().contains("blackout"));
    live.handleCommand(QStringList() << "cuerelease");
    m_doc->setExtraData("live.script", QString());
}

void WebAccessLive_Test::audioLab()
{
    // --- history: merge within a quarter tone, keep the narrowest Q ---
    AudioLabHistory h;
    QCOMPARE(h.add(2500, -20, 12, 1000), 0);
    QCOMPARE(h.add(2540, -14, 18, 2000), 0);     // 1.6 %: same feedback
    QCOMPARE(h.add(2700, -30, 10, 3000), 1);     // 8 %: another one
    QCOMPARE(h.add(5, -10, 10, 3000), -1);       // outside 20 Hz - 20 kHz
    QCOMPARE(h.add(30000, -10, 10, 3000), -1);
    QCOMPARE(h.entries().count(), 2);
    QCOMPARE(h.entries().at(0).count, 2);
    QCOMPARE(h.entries().at(0).freq, 2520.0);
    QCOMPARE(h.entries().at(0).maxDb, -14.0);
    QCOMPARE(h.entries().at(0).q, 18.0);
    QCOMPARE(h.entries().at(0).first, qint64(1000));
    QCOMPARE(h.entries().at(0).last, qint64(2000));

    // marked as corrected, then it comes back: no longer "corrected"
    QVERIFY(h.setCut(2530, true));
    QVERIFY(h.entries().at(0).cut);
    h.add(2510, -25, 0, 4000);
    QVERIFY(!h.entries().at(0).cut);
    QCOMPARE(h.entries().at(0).q, 18.0);          // Q 0 = unknown, kept
    QVERIFY(!h.setCut(4000, true));

    // save / load round trip, bad JSON = empty
    AudioLabHistory h2;
    h2.load(h.save());
    QCOMPARE(h2.entries().count(), 2);
    QCOMPARE(h2.entries().at(0).count, 3);
    QCOMPARE(h2.entries().at(1).freq, 2700.0);
    h2.load("not json");
    QCOMPARE(h2.entries().count(), 0);
    h2.load("{\"hist\":[{\"f\":1e9},{\"f\":440,\"n\":2}]}");
    QCOMPARE(h2.entries().count(), 1);
    QCOMPARE(h2.entries().at(0).count, 2);

    // most frequent first
    const QJsonArray arr = h.toJson();
    QCOMPARE(arr.count(), 2);
    QCOMPARE(arr.at(0).toObject().value("n").toInt(), 3);
    QCOMPARE(arr.at(1).toObject().value("f").toDouble(), 2700.0);

    // full: the one seen least goes
    AudioLabHistory full;
    for (int i = 0; i < AudioLabHistory::MaxEntries; i++)
        full.add(100 * std::pow(1.05, i), -20, 10, 1000 + i);
    full.add(100, -20, 10, 9000);   // the first one, seen twice
    full.add(19000, -20, 10, 9001); // new: the oldest of those seen once goes
    QCOMPARE(full.entries().count(), int(AudioLabHistory::MaxEntries));
    QVERIFY(full.indexOf(100) >= 0);
    QCOMPARE(full.indexOf(105), -1);
    QVERIFY(full.indexOf(19000) >= 0);

    // --- suspects and ringing are kept too, without changing the EQ advice ---
    {
        AudioLabHistory k;
        QCOMPARE(k.add(1000, -30, 10, 1, AudioLabHistory::Suspect), 0);
        QCOMPARE(k.entries().at(0).count, 0);
        QCOMPARE(k.entries().at(0).suspect, 1);
        k.add(1010, -28, 10, 2, AudioLabHistory::Ring);
        k.add(1005, -20, 12, 3, AudioLabHistory::Ring);
        QCOMPARE(k.entries().count(), 1);
        QCOMPARE(k.entries().at(0).ring, 2);
        QCOMPARE(k.toJson().at(0).toObject().value("kind").toString(), QString("ring"));
        QCOMPARE(k.toJson().at(0).toObject().value("cutDb").toDouble(), -3.0);
        k.setCut(1000, true);
        k.add(1000, -30, 10, 4, AudioLabHistory::Suspect);       // a suspect does not undo "corrected"
        QVERIFY(k.entries().at(0).cut);
        k.add(1000, -15, 10, 5, AudioLabHistory::Feedback);      // a feedback does
        QVERIFY(!k.entries().at(0).cut);
        QCOMPARE(k.toJson().at(0).toObject().value("kind").toString(), QString("fb"));
        k.add(3000, -40, 10, 6, AudioLabHistory::Suspect);
        QCOMPARE(k.toJson().at(1).toObject().value("kind").toString(), QString("maybe"));   // feedbacks first
        AudioLabHistory k2;
        k2.load(k.save());
        QCOMPARE(k2.entries().at(0).ring, 2);
        QCOMPARE(k2.entries().at(1).count, 0);
        QCOMPARE(k2.entries().at(1).suspect, 1);
        QCOMPARE(AudioLabHistory::kindFromString("maybe"), AudioLabHistory::Suspect);
        QCOMPARE(AudioLabHistory::kindFromString(""), AudioLabHistory::Feedback);
    }

    // --- EQ advice ---
    QCOMPARE(AudioLabHistory::nearestThirdOctave(2520), 2500.0);
    QCOMPARE(AudioLabHistory::nearestThirdOctave(290), 315.0);
    QCOMPARE(AudioLabHistory::nearestThirdOctave(8600), 8000.0);
    QJsonObject a = AudioLabHistory::advice(2520, 18, 1);
    QCOMPARE(a.value("cutDb").toDouble(), -3.0);
    QCOMPARE(a.value("q").toDouble(), 18.0);
    QCOMPARE(a.value("sweep").toDouble(), 2500.0);
    QCOMPARE(a.value("band31").toDouble(), 2500.0);
    QCOMPARE(a.value("label").toString(), QString::fromUtf8("2,52 kHz"));
    QVERIFY(a.value("note").toString().contains("MID em 2,50 kHz"));
    QCOMPARE(AudioLabHistory::advice(2520, 0, 2).value("cutDb").toDouble(), -6.0);
    QCOMPARE(AudioLabHistory::advice(2520, 0, 2).value("q").toDouble(), 10.0);  // unknown Q
    QCOMPARE(AudioLabHistory::advice(2520, 80, 5).value("q").toDouble(), 20.0); // limited
    QCOMPARE(AudioLabHistory::advice(2520, 2, 5).value("cutDb").toDouble(), -9.0);
    QVERIFY(AudioLabHistory::advice(2520, 2, 5).value("note").toString().contains("afasta o micro"));
    QVERIFY(AudioLabHistory::advice(90, 10, 1).value("note").toString().contains("HPF"));
    QVERIFY(AudioLabHistory::advice(11000, 10, 1).value("note").toString().contains("HI"));
    QCOMPARE(AudioLabHistory::advice(347, 10, 1).value("sweep").toDouble(), 350.0);
    QCOMPARE(AudioLabHistory::advice(347, 10, 1).value("label").toString(), QString("347 Hz"));

    // --- commands: frames are shared, never stored; history lives in the project ---
    WebAccessLive live(m_doc);
    m_doc->setExtraData("live.audiolab", QString());
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "get"), QString("LIVE|audio|stop"));
    const QString fr = live.handleCommand(QStringList() << "audio" << "frame" << "{\"src\":\"PC\",\"bands\":[-40,-30],\"cand\":[]}");
    QVERIFY(fr.startsWith("LIVE|audio|frame|{"));
    QCOMPARE(QJsonDocument::fromJson(fr.mid(17).toUtf8()).object().value("src").toString(), QString("PC"));
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "get"), fr);
    QVERIFY(live.handleCommand(QStringList() << "audio" << "frame" << "nope").isEmpty());       // not JSON
    QVERIFY(live.handleCommand(QStringList() << "audio" << "frame" << QString(20000, 'x')).isEmpty()); // too big
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "get"), fr);   // the last good one stays
    QVERIFY(m_doc->extraData("live.audiolab").isEmpty());
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "stop"), QString("LIVE|audio|stop"));
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "get"), QString("LIVE|audio|stop"));

    QSettings().remove("audiolab/profiles");
    auto msg = [&live](const QString &sub, const QStringList &a)
    {
        const QString r = live.handleCommand(QStringList() << "audio" << sub << a);
        return QJsonDocument::fromJson(r.mid(16).toUtf8()).object();
    };
    auto hist = [&msg](const QStringList &a) { return msg("hist", a).value("hist").toArray(); };
    QCOMPARE(hist({}).count(), 0);
    QCOMPARE(hist({ "add", "1250", "-18", "14" }).count(), 1);
    QCOMPARE(hist({ "add", "1260", "-12", "9" }).at(0).toObject().value("n").toInt(), 2);
    QCOMPARE(hist({ "add", "630", "-25", "11" }).count(), 2);
    QVERIFY(QSettings().value("audiolab/profiles").toString().contains("1255"));
    QVERIFY(hist({ "cut", "1255", "1" }).at(0).toObject().value("cut").toBool());
    QCOMPARE(hist({ "del", "630" }).count(), 1);
    QCOMPARE(hist({ "add", "5", "-10", "10" }).count(), 1);  // ignored
    // the history survives another WebAccessLive (QLC+ restarted, any project)
    {
        WebAccessLive again(m_doc);
        const QJsonArray a2 = QJsonDocument::fromJson(again.handleCommand(QStringList() << "audio" << "hist").mid(16).toUtf8()).object().value("hist").toArray();
        QCOMPARE(a2.count(), 1);
        QCOMPARE(a2.at(0).toObject().value("n").toInt(), 2);
    }

    // --- profiles: one history per mic / room ---
    QJsonObject pr = msg("prof", {});
    QCOMPARE(pr.value("profiles").toArray().count(), 1);
    QCOMPARE(pr.value("active").toString(), QString("geral"));
    pr = msg("prof", { "new", "Mic roxo", "Salão" });        // a '|' in the name splits it: only the first part
    QCOMPARE(pr.value("profiles").toArray().count(), 2);
    const QString roxo = pr.value("active").toString();
    QVERIFY(roxo != "geral");
    QCOMPARE(pr.value("profiles").toArray().at(1).toObject().value("name").toString(), QString("Mic roxo"));
    QCOMPARE(pr.value("hist").toArray().count(), 0);         // new profile: empty
    hist({ "add", "3150", "-20", "12" });
    hist({ "add", "3160", "-18", "12" });
    QCOMPARE(msg("prof", { "note", roxo, "ganho 12h; HPF ligado ", " a 2 m da coluna" }).value("profiles").toArray().at(1).toObject().value("note").toString(),
             QString("ganho 12h; HPF ligado | a 2 m da coluna"));   // the note keeps it
    pr = msg("prof", { "use", "geral" });
    QCOMPARE(pr.value("hist").toArray().count(), 1);           // Geral kept its own
    QCOMPARE(pr.value("hist").toArray().at(0).toObject().value("n").toInt(), 2);
    pr = msg("prof", { "use", roxo });
    QCOMPARE(pr.value("hist").toArray().count(), 1);
    QCOMPARE(pr.value("hist").toArray().at(0).toObject().value("cutDb").toDouble(), -6.0);
    QCOMPARE(msg("prof", { "use", "nope" }).value("active").toString(), roxo);
    QCOMPARE(msg("prof", { "new", "   " }).value("profiles").toArray().count(), 2);   // no name: refused
    // a copy starts from what the active one learnt
    pr = msg("prof", { "new", "Mic roxo palco grande", "copy" });
    QCOMPARE(pr.value("profiles").toArray().count(), 3);
    QCOMPARE(pr.value("hist").toArray().count(), 1);
    const QString copy = pr.value("active").toString();
    QCOMPARE(msg("prof", { "ren", copy, "Roxo / auditório" }).value("profiles").toArray().at(2).toObject().value("name").toString(), QString("Roxo / auditório"));
    pr = msg("prof", { "del", copy });
    QCOMPARE(pr.value("profiles").toArray().count(), 2);
    QCOMPARE(pr.value("active").toString(), QString("geral"));
    // kept on this PC: a new WebAccessLive and another project still see them
    {
        Doc other(this);
        WebAccessLive again(&other);
        const QJsonObject o = QJsonDocument::fromJson(again.handleCommand(QStringList() << "audio" << "prof" << "use" << roxo).mid(16).toUtf8()).object();
        QCOMPARE(o.value("hist").toArray().count(), 1);
        QCOMPARE(o.value("profiles").toArray().at(1).toObject().value("note").toString(), QString("ganho 12h; HPF ligado | a 2 m da coluna"));
    }
    // deleting the last one leaves an empty Geral
    msg("prof", { "del", roxo });
    pr = msg("prof", { "del", "geral" });
    QCOMPARE(pr.value("profiles").toArray().count(), 1);
    QCOMPARE(pr.value("profiles").toArray().at(0).toObject().value("name").toString(), QString("Geral"));
    QCOMPARE(pr.value("hist").toArray().count(), 0);

    // pure class: bad JSON, duplicates, limits
    AudioLabProfiles ps;
    ps.load("garbage");
    QCOMPARE(ps.profiles().count(), 1);
    ps.load("{\"active\":\"x\",\"profiles\":[{\"id\":\"a\",\"name\":\"A\"},{\"id\":\"a\",\"name\":\"dup\"},{\"id\":\"b\",\"name\":\"\"}]}");
    QCOMPARE(ps.profiles().count(), 1);
    QCOMPARE(ps.activeId(), QString("a"));
    for (int k = 0; k < AudioLabProfiles::MaxProfiles + 5; k++)
        ps.create(QString("P%1").arg(k), 1);
    QCOMPARE(ps.profiles().count(), int(AudioLabProfiles::MaxProfiles));
    QCOMPARE(ps.create(QString(100, 'x'), 1), QString());   // full

    // saved RTA curves, per profile
    {
        QJsonObject c = msg("curve", { "add", "{\"name\":\"Antes do corte\",\"sp\":[-40.4,-30,-500,90]}" });
        QCOMPARE(c.value("curves").toArray().count(), 1);
        const QJsonObject c0 = c.value("curves").toArray().at(0).toObject();
        QCOMPARE(c0.value("name").toString(), QString("Antes do corte"));
        QCOMPARE(c0.value("sp").toArray().at(0).toInt(), -40);
        QCOMPARE(c0.value("sp").toArray().at(2).toInt(), -200);   // limited
        QCOMPARE(c0.value("sp").toArray().at(3).toInt(), 20);
        QCOMPARE(msg("curve", { "add", "{\"sp\":[]}" }).value("curves").toArray().count(), 1);   // empty: refused
        QCOMPARE(msg("curve", { "add", "lixo" }).value("curves").toArray().count(), 1);
        for (int k = 0; k < 10; k++)
            c = msg("curve", { "add", "{\"sp\":[-50]}" });
        QCOMPARE(c.value("curves").toArray().count(), int(AudioLabProfiles::MaxCurves));
        QVERIFY(c.value("curves").toArray().at(0).toObject().value("name").toString() != "Antes do corte");  // oldest gone
        const QString cid = c.value("curves").toArray().at(0).toObject().value("id").toString();
        QCOMPARE(msg("curve", { "del", cid }).value("curves").toArray().count(), int(AudioLabProfiles::MaxCurves) - 1);
        // another profile has its own curves
        const QString other = msg("prof", { "new", "Outro" }).value("active").toString();
        QCOMPARE(msg("prof", {}).value("curves").toArray().count(), 0);
        msg("prof", { "del", other });
    }
    // ring-out state: shared, only in memory
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "ring"), QString("LIVE|audio|ring|{}"));
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "ring" << "set" << "{\"step\":2,\"f\":630}"), QString("LIVE|audio|ring|{\"f\":630,\"step\":2}"));
    QVERIFY(live.handleCommand(QStringList() << "audio" << "ring" << "set" << "nope").isEmpty());
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "ring"), QString("LIVE|audio|ring|{\"f\":630,\"step\":2}"));
    // generator state
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "gen"), QString("LIVE|audio|gen|{}"));
    QCOMPARE(live.handleCommand(QStringList() << "audio" << "gen" << "set" << "{\"on\":true,\"type\":\"pink\"}"), QString("LIVE|audio|gen|{\"on\":true,\"type\":\"pink\"}"));
    QVERIFY(live.handleCommand(QStringList() << "audio" << "gen" << "set" << QString(3000, 'x')).isEmpty());

    // the first build kept the history in the project: moved to Geral once
    QSettings().remove("audiolab/profiles");
    m_doc->setExtraData("live.audiolab", "{\"hist\":[{\"f\":800,\"n\":3}]}");
    QCOMPARE(hist({}).count(), 1);
    QCOMPARE(hist({}).at(0).toObject().value("n").toInt(), 3);
    m_doc->setExtraData("live.audiolab", QString());
    QCOMPARE(hist({}).count(), 1);
    QCOMPARE(hist({ "clear" }).count(), 0);
    QSettings().remove("audiolab/profiles");
    const QJsonObject adv = QJsonDocument::fromJson(live.handleCommand(QStringList() << "audio" << "advice" << "3150" << "12" << "1").mid(18).toUtf8()).object();
    QCOMPARE(adv.value("band31").toDouble(), 3150.0);
    QCOMPARE(adv.value("cutDb").toDouble(), -3.0);
    m_doc->setExtraData("live.audiolab", QString());
}
