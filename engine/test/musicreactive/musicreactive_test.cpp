/*
  Q Light Controller Plus
  musicreactive_test.cpp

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

#include <QTest>
#include <QBuffer>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>
#include <cmath>

#include "musicreactive_test.h"
#include "musicreactiveconfig.h"
#include "musicreactive.h"
#include "inputoutputmap.h"
#include "scene.h"
#include "doc.h"

typedef MusicReactiveConfig MRC;
typedef MusicReactive::Snapshot Snap;

namespace
{
Snap hitSnap(int band, double level = 1.0)
{
    Snap s;
    s.hit[band] = true;
    s.level[band] = level;
    s.volume = level;
    return s;
}

MRC::Rule makeRule(MRC::Trigger t, MRC::Action a, quint32 fid)
{
    MRC::Rule r;
    r.trigger = t;
    r.action = a;
    r.functionId = fid;
    return r;
}
}

void MusicReactive_Test::init()
{
    m_doc = new Doc(this);
}

void MusicReactive_Test::cleanup()
{
    delete m_doc;
    m_doc = nullptr;
}

Scene *MusicReactive_Test::addScene()
{
    Scene *s = new Scene(m_doc);
    m_doc->addFunction(s);
    return s;
}

/*****************************************************************************
 * Configuration
 *****************************************************************************/

void MusicReactive_Test::configXmlRoundTrip()
{
    MRC cfg;
    QVERIFY(cfg.isDefault());

    cfg.sourceKind = MRC::SystemLoopback;
    cfg.deviceId = "{0.0.0.00000000}.{abc}";
    cfg.deviceName = "Speakers";
    cfg.sensitivity = 2.5;
    cfg.autoGain = false;
    cfg.onsetThreshold = 2.0;
    cfg.syncTempo = true;
    MRC::Rule r1 = makeRule(MRC::Beat, MRC::Flash, 3);
    r1.holdMs = 80;
    MRC::Rule r2 = makeRule(MRC::Treble, MRC::Intensity, 7);
    r2.enabled = false;
    r2.minIntensity = 0.2;
    r2.maxIntensity = 0.9;
    cfg.rules << r1 << r2;
    QVERIFY(!cfg.isDefault());

    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter writer(&buffer);
    QVERIFY(cfg.saveXML(&writer));
    buffer.close();

    QXmlStreamReader reader(buffer.data());
    reader.readNextStartElement();
    MRC loaded;
    QVERIFY(loaded.loadXML(reader));

    QCOMPARE(loaded.sourceKind, MRC::SystemLoopback);
    QCOMPARE(loaded.deviceId, cfg.deviceId);
    QCOMPARE(loaded.deviceName, cfg.deviceName);
    QCOMPARE(loaded.sensitivity, 2.5);
    QCOMPARE(loaded.autoGain, false);
    QCOMPARE(loaded.onsetThreshold, 2.0);
    QCOMPARE(loaded.syncTempo, true);
    QCOMPARE(loaded.rules.count(), 2);
    QVERIFY(loaded.rules.at(0) == r1);
    QVERIFY(loaded.rules.at(1) == r2);
}

void MusicReactive_Test::configSavedWithProject()
{
    // Default settings are not written, so old projects stay unchanged
    {
        QBuffer buffer;
        buffer.open(QIODevice::WriteOnly);
        QXmlStreamWriter writer(&buffer);
        QVERIFY(m_doc->saveXML(&writer));
        QVERIFY(!buffer.data().contains("MusicReactive"));
    }

    Scene *s = addScene();
    m_doc->musicReactiveConfig().rules << makeRule(MRC::Bass, MRC::Flash, s->id());
    m_doc->musicReactiveConfig().sensitivity = 3.0;

    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    QXmlStreamWriter writer(&buffer);
    QVERIFY(m_doc->saveXML(&writer));
    buffer.close();
    QVERIFY(buffer.data().contains("MusicReactive"));

    Doc other(this);
    QXmlStreamReader reader(buffer.data());
    reader.readNextStartElement();
    QVERIFY(other.loadXML(reader, false));
    QCOMPARE(other.musicReactiveConfig().sensitivity, 3.0);
    QCOMPARE(other.musicReactiveConfig().rules.count(), 1);
    QCOMPARE(other.musicReactiveConfig().rules.first().functionId, s->id());

    // a new project starts from the defaults
    other.clearContents();
    QVERIFY(other.musicReactiveConfig().isDefault());
}

void MusicReactive_Test::configLoadClampsValues()
{
    QByteArray xml(
        "<MusicReactive>"
        "<Analyzer Sensitivity=\"1000\" AutoGain=\"1\" OnsetThreshold=\"0\"/>"
        "<Rule Trigger=\"Nope\" Action=\"Nope\" Function=\"abc\" Hold=\"999999\" Min=\"-3\" Max=\"7\"/>"
        "<Unknown/>"
        "</MusicReactive>");
    QXmlStreamReader reader(xml);
    reader.readNextStartElement();
    MRC cfg;
    QVERIFY(cfg.loadXML(reader));
    QCOMPARE(cfg.sensitivity, 10.0);
    QCOMPARE(cfg.onsetThreshold, 1.05);
    QCOMPARE(cfg.rules.count(), 1);
    QCOMPARE(cfg.rules.first().trigger, MRC::Bass);
    QCOMPARE(cfg.rules.first().action, MRC::Flash);
    QCOMPARE(cfg.rules.first().functionId, quint32(0xFFFFFFFF));
    QCOMPARE(cfg.rules.first().holdMs, 60000);
    QCOMPARE(cfg.rules.first().minIntensity, 0.0);
    QCOMPARE(cfg.rules.first().maxIntensity, 1.0);
}

/*****************************************************************************
 * Rules
 *****************************************************************************/

void MusicReactive_Test::flashStartsAndStops()
{
    Scene *s = addScene();
    MRC::Rule r = makeRule(MRC::Bass, MRC::Flash, s->id());
    r.holdMs = 100;
    m_doc->musicReactiveConfig().rules << r;

    MusicReactive mr(m_doc);
    mr.applyAnalysis(Snap(), 0);
    QVERIFY(s->stopped());

    // treble hits do not trigger a bass rule
    mr.applyAnalysis(hitSnap(2), 10);
    QVERIFY(s->stopped());

    mr.applyAnalysis(hitSnap(0), 20);
    QVERIFY(!s->stopped());

    mr.processTimeouts(119);
    QVERIFY(!s->stopped());
    mr.processTimeouts(120);
    QVERIFY(s->stopped());
}

void MusicReactive_Test::flashRetriggerExtendsHold()
{
    Scene *s = addScene();
    MRC::Rule r = makeRule(MRC::Beat, MRC::Flash, s->id());
    r.holdMs = 100;
    m_doc->musicReactiveConfig().rules << r;

    MusicReactive mr(m_doc);
    Snap beat;
    beat.beat = true;
    mr.applyAnalysis(beat, 0);
    mr.applyAnalysis(beat, 80);
    mr.processTimeouts(150);
    QVERIFY(!s->stopped());
    mr.processTimeouts(180);
    QVERIFY(s->stopped());
}

void MusicReactive_Test::toggleOnHits()
{
    Scene *s = addScene();
    m_doc->musicReactiveConfig().rules << makeRule(MRC::Mid, MRC::Toggle, s->id());

    MusicReactive mr(m_doc);
    mr.applyAnalysis(hitSnap(1), 0);
    QVERIFY(!s->stopped());
    mr.applyAnalysis(Snap(), 10);
    QVERIFY(!s->stopped());
    mr.applyAnalysis(hitSnap(1), 20);
    QVERIFY(s->stopped());
}

void MusicReactive_Test::intensityFollowsLevel()
{
    Scene *s = addScene();
    MRC::Rule r = makeRule(MRC::Bass, MRC::Intensity, s->id());
    r.minIntensity = 0.2;
    r.maxIntensity = 0.8;
    m_doc->musicReactiveConfig().rules << r;

    MusicReactive mr(m_doc);
    Snap snap;
    snap.level[0] = 0.5;
    mr.applyAnalysis(snap, 0);
    QVERIFY(!s->stopped());
    QVERIFY(std::abs(s->getAttributeValue(Function::Intensity) - 0.5) < 1e-6);

    snap.level[0] = 1.0;
    mr.applyAnalysis(snap, 10);
    QVERIFY(std::abs(s->getAttributeValue(Function::Intensity) - 0.8) < 1e-6);

    snap.level[0] = 0.0;
    mr.applyAnalysis(snap, 20);
    QVERIFY(std::abs(s->getAttributeValue(Function::Intensity) - 0.2) < 1e-6);

    // releasing gives the function back at full intensity
    mr.releaseAll();
    QVERIFY(s->stopped());
    QVERIFY(std::abs(s->getAttributeValue(Function::Intensity) - 1.0) < 1e-6);
}

void MusicReactive_Test::disabledAndMissingRules()
{
    Scene *s = addScene();
    MRC::Rule disabled = makeRule(MRC::Bass, MRC::Flash, s->id());
    disabled.enabled = false;
    m_doc->musicReactiveConfig().rules << disabled
                                       << makeRule(MRC::Bass, MRC::Flash, 12345);

    MusicReactive mr(m_doc);
    mr.applyAnalysis(hitSnap(0), 0);
    QVERIFY(s->stopped());
}

void MusicReactive_Test::releaseAllStopsEverything()
{
    Scene *a = addScene();
    Scene *b = addScene();
    Scene *manual = addScene();
    m_doc->musicReactiveConfig().rules << makeRule(MRC::Bass, MRC::Toggle, a->id())
                                       << makeRule(MRC::Volume, MRC::Flash, b->id());

    // a function started by the operator is not touched
    manual->start(m_doc->masterTimer(), FunctionParent::master());

    MusicReactive mr(m_doc);
    mr.applyAnalysis(hitSnap(0), 0);
    QVERIFY(!a->stopped());
    QVERIFY(!b->stopped());

    mr.stop();
    QVERIFY(a->stopped());
    QVERIFY(b->stopped());
    QVERIFY(!manual->stopped());
}

void MusicReactive_Test::tempoSync()
{
    m_doc->musicReactiveConfig().syncTempo = true;
    MusicReactive mr(m_doc);

    Snap snap;
    snap.bpm = 127.6;
    mr.applyAnalysis(snap, 0);
    QCOMPARE(m_doc->inputOutputMap()->beatGeneratorType(), InputOutputMap::Internal);
    QCOMPARE(m_doc->inputOutputMap()->bpmNumber(), 128);

    // implausible tempo is ignored
    snap.bpm = 12;
    mr.applyAnalysis(snap, 10);
    QCOMPARE(m_doc->inputOutputMap()->bpmNumber(), 128);

    // tempo sync off: nothing changes
    m_doc->musicReactiveConfig().syncTempo = false;
    snap.bpm = 90;
    mr.applyAnalysis(snap, 20);
    QCOMPARE(m_doc->inputOutputMap()->bpmNumber(), 128);
}

void MusicReactive_Test::samplesDriveRules()
{
    // End to end without audio hardware: a synthetic kick drives a Flash
    Scene *s = addScene();
    MRC::Rule r = makeRule(MRC::Bass, MRC::Flash, s->id());
    r.holdMs = 50;
    m_doc->musicReactiveConfig().rules << r;

    MusicReactive mr(m_doc);
    std::vector<float> silence(4410, 0.0f);
    mr.processSamples(silence.data(), int(silence.size()), 44100);
    QVERIFY(s->stopped());

    std::vector<float> kick(4410);
    for (size_t i = 0; i < kick.size(); i++)
    {
        const double t = double(i) / 44100.0;
        kick[i] = float(0.9 * (1.0 - std::exp(-t / 0.002)) * std::exp(-t * 30.0) *
                        std::sin(2.0 * 3.14159265358979 * 55.0 * t));
    }
    mr.processSamples(kick.data(), int(kick.size()), 44100);
    QVERIFY(!s->stopped());
    // the kick has decayed by the end of the block, but the bass is still
    // the dominant band
    QVERIFY(mr.lastSnapshot().level[0] > 0.0);
    QVERIFY(mr.lastSnapshot().level[0] > mr.lastSnapshot().level[2]);
}

void MusicReactive_Test::captureDevices()
{
    const QList<AudioReactiveCapture::Device> devices = AudioReactiveCapture::availableDevices();
    qDebug() << "Audio sources:";
    for (const AudioReactiveCapture::Device &d : devices)
        qDebug() << " -" << d.name << (d.kind == AudioReactiveCapture::Loopback ? "[loopback]" : "")
                 << (d.isMonitor ? "[monitor]" : "");

#if defined(Q_OS_WIN)
    // Windows: the system sound must be listed and capturable natively
    QVERIFY(AudioReactiveCapture::hasNativeLoopback());
    AudioReactiveCapture::Device loopback;
    for (const AudioReactiveCapture::Device &d : devices)
        if (d.kind == AudioReactiveCapture::Loopback)
            loopback = d;
    if (loopback.kind != AudioReactiveCapture::Loopback)
        QSKIP("No audio output device on this machine");

    AudioReactiveCapture capture;
    int frames = 0;
    connect(&capture, &AudioReactiveCapture::samplesReady,
            [&frames](const QVector<float> &mono, int) { frames += mono.size(); });
    QVERIFY2(capture.start(loopback), qPrintable(capture.errorString()));
    QTRY_VERIFY_WITH_TIMEOUT(frames > capture.sampleRate() / 4, 3000);
    capture.stop();
    QVERIFY(!capture.isRunning());
#else
    QVERIFY(!AudioReactiveCapture::hasNativeLoopback());
#endif
}

QTEST_MAIN(MusicReactive_Test)
