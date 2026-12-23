/*
  Q Light Controller Plus
  webaccesslive.cpp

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

#include <QMutexLocker>
#include <QDebug>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QJsonObject>
#include <QJsonArray>
#include <cmath>
#include <climits>
#include <QtMath>
#include <QHash>
#include <QTimer>
#include <QSettings>
#include <QDateTime>

#include "webaccesslive.h"
#include "livecommandline.h"
#include "inputoutputmap.h"
#include "qlccapability.h"
#include "genericfader.h"
#include "mastertimer.h"
#include "qlcchannel.h"
#include "fadechannel.h"
#include "universe.h"
#include "outputpatch.h"
#include "fixturegroup.h"
#include "fixture.h"
#include "chaser.h"
#include "sequence.h"
#include "scene.h"
#include "doc.h"
#include "scriptlighting.h"
#include "audiolab.h"
#include "showsync.h"

namespace
{
/** Text safe to put inside a '|' separated web socket message */
QString clean(const QString &s)
{
    QString out = s;
    out.replace('|', '/');
    out.replace('\n', ' ');
    return out;
}

bool isDimmer(const QLCChannel *ch)
{
    return ch->group() == QLCChannel::Intensity && ch->colour() == QLCChannel::NoColour;
}

bool isWhiteMix(const QLCChannel *ch)
{
    if (ch->group() != QLCChannel::Intensity)
        return false;
    switch (ch->colour())
    {
        case QLCChannel::Red:
        case QLCChannel::Green:
        case QLCChannel::Blue:
        case QLCChannel::White:
            return true;
        default:
            return false;
    }
}
}

/** Is @a id part of @a targets? An empty target set means every fixture */
static bool inTargets(const QSet<quint32> &targets, quint32 id)
{
    return targets.isEmpty() || targets.contains(id);
}

static QPointF fanCenter(const QPointF &base, int index, int count)
{
    if (count <= 1)
        return base;
    return QPointF(0.3 + 0.4 * double(index) / double(count - 1), base.y());
}

static bool hasPanTilt(const Fixture *fxi)
{
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch && (ch->group() == QLCChannel::Pan || ch->group() == QLCChannel::Tilt))
            return true;
    }
    return false;
}

WebAccessLive::WebAccessLive(Doc *doc)
    : m_doc(doc)
    , m_strobe(false)
    , m_strobeSpeed(128)
    , m_blinder(false)
    , m_moveMode(MoveNone)
    , m_moveSize(0.5)
    , m_moveSpeed(64)
    , m_moveSpread(true)
    , m_dimFxMode(DimFxNone)
    , m_dimFxSpeed(128)
    , m_dimFxBpm(true)
    , m_dirty(false)
    , m_softStrobeSpeed(128)
    , m_dynamic(false)
{
    m_cueChaser = Function::invalidId();
    m_cueClock.start();
    m_fxClock.start();
    m_cmdline.reset(new LiveCommandLine(doc, this));
    Q_ASSERT(m_doc != nullptr);
    m_doc->masterTimer()->registerDMXSource(this);

}

WebAccessLive::~WebAccessLive()
{
    delete m_autoTimer;
    delete m_panicTimer;
    delete m_startTimer;
    delete m_buildTimer;
    delete m_dropTimer;
    delete m_designJob;
    if (m_sync)
        m_sync->release();
    delete m_sync;
    m_doc->masterTimer()->unregisterDMXSource(this);

    QList<Universe*> universes = m_doc->inputOutputMap()->claimUniverses();
    QMapIterator<quint32, QSharedPointer<GenericFader> > it(m_faders);
    while (it.hasNext())
    {
        it.next();
        if (int(it.key()) < universes.count())
            universes[it.key()]->dismissFader(it.value());
    }
    m_doc->inputOutputMap()->releaseUniverses(false);
}

/*********************************************************************
 * Channel helpers
 *********************************************************************/

int WebAccessLive::strobeValue(const QLCChannel *ch, uchar speed)
{
    if (ch == nullptr)
        return -1;

    bool strobeChannel = ch->group() == QLCChannel::Shutter ||
                         ch->name().contains("strobe", Qt::CaseInsensitive);
    if (!strobeChannel)
        return -1;

    const QLCCapability *rising = nullptr;   // slow -> fast
    const QLCCapability *falling = nullptr;  // fast -> slow
    const QLCCapability *random = nullptr;

    for (const QLCCapability *cap : ch->capabilities())
    {
        switch (cap->preset())
        {
            case QLCCapability::StrobeSlowToFast:
            case QLCCapability::StrobeFreqRange:
            case QLCCapability::StrobeFrequency:
                if (rising == nullptr)
                    rising = cap;
                break;
            case QLCCapability::StrobeFastToSlow:
                if (falling == nullptr)
                    falling = cap;
                break;
            case QLCCapability::StrobeRandom:
            case QLCCapability::StrobeRandomSlowToFast:
            case QLCCapability::StrobeRandomFastToSlow:
                if (random == nullptr)
                    random = cap;
                break;
            default:
            {
                // Older definitions without presets: go by the name
                const QString name = cap->name();
                if (name.contains("strobe", Qt::CaseInsensitive) &&
                    !name.contains("open", Qt::CaseInsensitive) &&
                    !name.contains("close", Qt::CaseInsensitive) &&
                    !name.startsWith("no ", Qt::CaseInsensitive) &&
                    !name.contains("off", Qt::CaseInsensitive) &&
                    !name.contains("sem ", Qt::CaseInsensitive))
                {
                    if (name.contains("random", Qt::CaseInsensitive))
                    {
                        if (random == nullptr)
                            random = cap;
                    }
                    else if (name.contains("fast to slow", Qt::CaseInsensitive))
                    {
                        if (falling == nullptr)
                            falling = cap;
                    }
                    else if (rising == nullptr)
                    {
                        rising = cap;
                    }
                }
            }
            break;
        }
    }

    if (rising == nullptr && falling == nullptr && random == nullptr)
    {
        // A channel named "Strobe" with no capabilities: 0 = off, up = faster
        if (ch->capabilities().isEmpty() && ch->name().contains("strobe", Qt::CaseInsensitive))
            return qMax(1, int(speed));
        return -1;
    }

    if (rising != nullptr)
        return rising->min() + (int(rising->max()) - int(rising->min())) * speed / 255;
    if (falling != nullptr)
        return falling->max() - (int(falling->max()) - int(falling->min())) * speed / 255;
    return random->min() + (int(random->max()) - int(random->min())) * speed / 255;
}

int WebAccessLive::shutterOpenValue(const QLCChannel *ch)
{
    if (ch == nullptr || ch->group() != QLCChannel::Shutter)
        return -1;

    for (const QLCCapability *cap : ch->capabilities())
    {
        if (cap->preset() == QLCCapability::ShutterOpen)
            return cap->min();
    }
    for (const QLCCapability *cap : ch->capabilities())
    {
        if (cap->name().contains("open", Qt::CaseInsensitive))
            return cap->min();
    }
    return -1;
}

int WebAccessLive::wheelValue(const QLCChannel *ch, const QColor &color)
{
    if (ch == nullptr || ch->group() != QLCChannel::Colour)
        return -1;

    int best = -1;
    int bestDistance = INT_MAX;
    for (const QLCCapability *cap : ch->capabilities())
    {
        if (cap->preset() != QLCCapability::ColorMacro)
            continue;
        QColor slot = cap->resource(0).value<QColor>();
        if (!slot.isValid())
            continue;
        int dr = slot.red() - color.red();
        int dg = slot.green() - color.green();
        int db = slot.blue() - color.blue();
        int distance = dr * dr + dg * dg + db * db;
        if (distance < bestDistance)
        {
            bestDistance = distance;
            best = (int(cap->min()) + int(cap->max())) / 2;
        }
    }
    return best;
}

int WebAccessLive::macroOffValue(const QLCChannel *ch)
{
    // colour macros, auto/sound programs and mode channels win over the RGB
    // LEDs on most LED pars: with RGB we put them on "no function"
    if (ch == nullptr || ch->capabilities().isEmpty())
        return -1;
    const QLCChannel::Group group = ch->group();
    if (group != QLCChannel::Colour && group != QLCChannel::Effect && group != QLCChannel::Maintenance)
        return -1;
    const QLCCapability *first = ch->capabilities().first();
    if (first->min() != 0 || first->preset() == QLCCapability::ColorMacro ||
        first->preset() == QLCCapability::ColorDoubleMacro)
        return -1;
    static const QStringList off = { "no function", "nothing", "no effect", "off", "none", "manual",
                                     "dimmer", "rgb", "open", "blackout", "sem fun", "nenhum", "desligad" };
    const QString name = first->name().toLower();
    for (const QString &word : off)
        if (name.contains(word))
            return 0;
    return -1;
}

bool WebAccessLive::colorValues(const Fixture *fxi, const QColor &color,
                                QMap<QPair<quint32, quint32>, uchar> &values)
{
    // The colour goes to the LEDs as it is, like the QLC+ colour tool: no
    // white mixed into colours (it washes them out), the white LED only for
    // whites and pastels
    const int r = color.red(), g = color.green(), b = color.blue();
    const bool whitish = color.hsvSaturationF() < 0.25;
    const int w = whitish ? qMin(r, qMin(g, b)) : 0;

    bool hasMix = false;
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch == nullptr || ch->group() != QLCChannel::Intensity)
            continue;
        switch (ch->colour())
        {
            case QLCChannel::Red: case QLCChannel::Green: case QLCChannel::Blue:
            case QLCChannel::Cyan: case QLCChannel::Magenta: case QLCChannel::Yellow:
                hasMix = true;
            break;
            default:
            break;
        }
    }

    bool handled = false;
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch == nullptr || ch->controlByte() != QLCChannel::MSB)
            continue;

        int value = -1;
        if (ch->group() == QLCChannel::Intensity)
        {
            switch (ch->colour())
            {
                case QLCChannel::Red:     value = r; break;
                case QLCChannel::Green:   value = g; break;
                case QLCChannel::Blue:    value = b; break;
                case QLCChannel::White:   value = w; break;
                case QLCChannel::Cyan:    value = 255 - r; break;
                case QLCChannel::Magenta: value = 255 - g; break;
                case QLCChannel::Yellow:  value = 255 - b; break;
                case QLCChannel::NoColour: break;   // dimmer: left to the show
                default:                  value = 0; break; // amber, UV, lime...
            }
        }
        else if (hasMix)
        {
            // macros off; a real colour wheel (CMY moving heads) on its white slot
            value = macroOffValue(ch);
            if (value < 0 && ch->group() == QLCChannel::Colour)
                value = wheelValue(ch, QColor(Qt::white));
        }
        else
        {
            value = wheelValue(ch, color);
        }

        if (value >= 0)
        {
            values[qMakePair(fxi->id(), i)] = uchar(qBound(0, value, 255));
            handled = true;
        }
    }
    return handled;
}

void WebAccessLive::applyFullOn(QMap<QPair<quint32, quint32>, uchar> &values, const Fixture *fxi) const
{
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch == nullptr)
            continue;

        if (isDimmer(ch) || isWhiteMix(ch))
        {
            values[qMakePair(fxi->id(), i)] = 255;
        }
        else
        {
            int open = shutterOpenValue(ch);
            if (open >= 0)
                values[qMakePair(fxi->id(), i)] = uchar(open);
        }
    }
}

void WebAccessLive::applyLevel(const Fixture *fxi, uchar level, QMap<QPair<quint32, quint32>, uchar> &values) const
{
    const bool hasColor = m_colors.contains(fxi->id());
    applyLook(fxi, m_colors.value(fxi->id()), hasColor, level, values);
}

void WebAccessLive::applyLook(const Fixture *fxi, const QColor &color, bool hasColor, int level,
                              QMap<QPair<quint32, quint32>, uchar> &values)
{
    level = qBound(0, level, 255);
    // a fixture with a dimmer: dimmer = level, shutter open so light comes out
    bool hasDimmer = false;
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch == nullptr)
            continue;
        if (isDimmer(ch))
        {
            values[qMakePair(fxi->id(), i)] = uchar(level);
            hasDimmer = true;
        }
        else if (level > 0)
        {
            const int open = shutterOpenValue(ch);
            if (open >= 0 && !values.contains(qMakePair(fxi->id(), i)))
                values[qMakePair(fxi->id(), i)] = uchar(open);
        }
    }
    if (hasDimmer)
    {
        QMap<QPair<quint32, quint32>, uchar> colour;
        colorValues(fxi, hasColor ? color : QColor(Qt::white), colour);
        for (auto it = colour.cbegin(); it != colour.cend(); ++it)
            // with no colour set, white only where nothing else set the LEDs
            if (hasColor || !values.contains(it.key()))
                values[it.key()] = it.value();
        return;
    }

    // no dimmer (plain RGB par): the colour itself is scaled
    QMap<QPair<quint32, quint32>, uchar> colour;
    colorValues(fxi, hasColor ? color : QColor(Qt::white), colour);
    for (auto it = colour.cbegin(); it != colour.cend(); ++it)
    {
        const QLCChannel *ch = fxi->channel(it.key().second);
        // a colour wheel slot cannot be scaled
        if (ch != nullptr && ch->group() == QLCChannel::Intensity)
            values[it.key()] = uchar(int(it.value()) * level / 255);
        else
            values[it.key()] = it.value();
    }
}

namespace
{
/* smooth pseudo random value 0..1, the same for the same x and seed */
double hashNoise(qint64 x, quint32 seed)
{
    quint32 h = quint32(x) * 374761393u + seed * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return double(h & 0xffff) / 65535.0;
}
double smoothNoise(double x, quint32 seed)
{
    const qint64 i = qint64(std::floor(x));
    const double f = x - double(i);
    const double t = f * f * (3.0 - 2.0 * f);
    return hashNoise(i, seed) * (1.0 - t) + hashNoise(i + 1, seed) * t;
}
QColor mixColor(const QColor &a, const QColor &b, double t)
{
    t = qBound(0.0, t, 1.0);
    return QColor(qRound(a.red() + (b.red() - a.red()) * t),
                  qRound(a.green() + (b.green() - a.green()) * t),
                  qRound(a.blue() + (b.blue() - a.blue()) * t));
}
}

void WebAccessLive::fxLookValues(const Fixture *fxi, const FxLook &look, double seconds,
                                 QMap<QPair<quint32, quint32>, uchar> &values)
{
    QColor color = look.color;
    bool hasColor = color.isValid();
    double level = look.level >= 0 ? look.level : 255.0;

    /* transition */
    if (look.fadeMs > 0)
    {
        const double t = qBound(0.0, (seconds * 1000.0 - double(look.fadeStart)) / double(look.fadeMs), 1.0);
        if (look.fromColor.isValid() && hasColor)
            color = mixColor(look.fromColor, color, t);
        else if (look.fromColor.isValid() && !hasColor)
        {
            color = mixColor(look.fromColor, QColor(Qt::white), t);
            hasColor = true;
        }
        const double from = look.fromLevel >= 0 ? look.fromLevel : 0.0;
        if (look.level >= 0 || look.fromLevel >= 0)
            level = from + (level - from) * t;
    }

    /* effect on top: during a transition it comes in with it, so a pulsing
       effect does not cut the light that was there at the first frame */
    double effectIn = 1.0;
    if (look.fadeMs > 0 && look.effect != FxNone)
        effectIn = qBound(0.0, (seconds * 1000.0 - double(look.fadeStart)) / double(look.fadeMs), 1.0);
    const double levelBefore = level;
    const QColor colorBefore = color;
    const bool hadColor = hasColor;
    const double s = qBound(0, look.speed, 255) / 255.0;
    // synced to the BPM: one cycle per beat (strobe: one flash per beat)
    const double hz = look.beatHz > 0 ? look.beatHz : 0.2 + s * 3.8;   // 0.2 .. 4 per second
    const quint32 seed = fxi->id() * 2654435761u;
    const double phase = look.count > 1 ? double(look.index) / double(look.count) : 0.0;
    switch (look.effect)
    {
        case FxStrobe:
        {
            const double f = look.beatHz > 0 ? look.beatHz : 2.0 + s * 18.0;   // 2 .. 20 per second
            if (std::fmod(seconds * f, 1.0) >= (look.beatHz > 0 ? 0.15 : 0.3))
                level = 0;
        }
        break;
        case FxBreathe:
            // synced: one breath every two beats
            level *= 0.08 + 0.92 * (0.5 - 0.5 * std::cos(2.0 * M_PI * (seconds * hz * 0.5 + phase)));
        break;
        case FxRainbow:
            // synced: the whole wheel in 8 beats
            color = QColor::fromHsvF(std::fmod(seconds * hz * (look.beatHz > 0 ? 0.125 : 0.15) + phase, 1.0), 1.0, 1.0);
            hasColor = true;
        break;
        case FxCandle:
            if (!hasColor)
                color = QColor(255, 120, 30);
            hasColor = true;
            level *= 0.55 + 0.45 * smoothNoise(seconds * (4.0 + s * 10.0), seed);
        break;
        case FxFire:
        {
            const double n = smoothNoise(seconds * (5.0 + s * 12.0), seed);
            color = mixColor(QColor(255, 20, 0), QColor(255, 140, 0), smoothNoise(seconds * 3.0, seed + 7));
            hasColor = true;
            level *= 0.45 + 0.55 * n;
        }
        break;
        case FxLightning:
        {
            // dark, then two or three white flashes at random moments
            const double cycle = 7.0 - s * 5.0;      // 7 s .. 2 s
            const qint64 k = qint64(std::floor(seconds / cycle));
            const double at = (seconds - double(k) * cycle) - hashNoise(k, seed) * cycle * 0.6;
            const bool flash = (at >= 0.0 && at < 0.06) || (at >= 0.12 && at < 0.17) ||
                               (hashNoise(k, seed + 3) > 0.5 && at >= 0.28 && at < 0.34);
            color = QColor(Qt::white);
            hasColor = true;
            level = flash ? level : 0;
        }
        break;
        case FxColorJump:
        {
            // every beat (or step) the next colour of the QLC+ palette, each
            // fixture one colour ahead of the previous one
            static const QRgb palette[] = { 0xFF0000, 0xFF9900, 0xFFFF00, 0x00FF00,
                                            0x00FFFF, 0x0000FF, 0x9900FF, 0xFF00FF };
            const qint64 k = qint64(std::floor(seconds * (look.beatHz > 0 ? look.beatHz : hz * 0.5))) + look.index;
            color = QColor(palette[k % 8]);
            hasColor = true;
        }
        break;
        case FxColorWave:
        {
            // two colours that roll across the fixtures as a wave
            const QColor a = color.isValid() ? color : QColor(0, 0, 255);
            const QColor b = QColor::fromHsvF(std::fmod(a.hsvHueF() + 0.5, 1.0), 1.0, 1.0);
            const double x = 0.5 + 0.5 * std::sin(2.0 * M_PI * (seconds * hz * 0.5 - phase));
            color = mixColor(a, b, x);
            hasColor = true;
        }
        break;
        case FxPolice:
        {
            const bool red = std::fmod(seconds * hz + (look.index % 2) * 0.5, 1.0) < 0.5;
            color = red ? QColor(255, 0, 0) : QColor(0, 0, 255);
            hasColor = true;
        }
        break;
        default:
        break;
    }

    if (effectIn < 1.0)
    {
        level = levelBefore + (level - levelBefore) * effectIn;
        if (hadColor && hasColor && colorBefore.isValid() && color.isValid())
            color = mixColor(colorBefore, color, effectIn);
    }
    applyLook(fxi, color, hasColor, qRound(level), values);
}

namespace
{
using DesignValues = QMap<QPair<quint32, quint32>, uchar>;

/* one frame of a design look on every fixture: every other fixture gets the
   second colour, effects run as on the page (no BPM: QLC+ functions keep
   their own time) */
DesignValues designFrame(const QList<Fixture *> &fixtures, const QList<int> &zones,
                         const QJsonObject &sc, double seconds)
{
    DesignValues values;
    const QColor color("#" + sc.value("color").toString());
    for (int k = 0; k < fixtures.count(); k++)
    {
        WebAccessLive::FxLook look;
        // the colour of the fixture's zone; a zone with no colour of its own
        // (an old cue, or zone 3 and 4 never set) takes the first one
        const int zone = qBound(0, zones.value(k), 3);
        const QColor own("#" + sc.value(WebAccessLive::designZoneKeys().at(zone)).toString());
        look.color = own.isValid() && sc.contains(WebAccessLive::designZoneKeys().at(zone)) ? own : color;
        look.level = qBound(0, sc.value("level").toInt(255), 255);
        look.effect = qBound(0, sc.value("effect").toInt(), int(WebAccessLive::FxEffectCount) - 1);
        look.speed = qBound(0, sc.value("speed").toInt(128), 255);
        look.index = k;
        look.count = int(fixtures.count());
        WebAccessLive::fxLookValues(fixtures.at(k), look, seconds, values);
    }
    return values;
}
}

const QStringList &WebAccessLive::designZoneKeys()
{
    static const QStringList keys = { "color", "alt", "color3", "color4" };
    return keys;
}

QList<int> WebAccessLive::designZoneMap(const QList<Fixture *> &fixtures, const QJsonObject &layout)
{
    QList<int> map;
    const QJsonArray zones = layout.value("zones").toArray();
    QSet<quint32> out;
    for (const QJsonValue &v : layout.value("out").toArray())
        out.insert(quint32(v.toInt(-1)));

    for (int k = 0; k < fixtures.count(); k++)
    {
        const quint32 id = fixtures.at(k)->id();
        if (out.contains(id))
        {
            map << -1;
            continue;
        }
        if (zones.isEmpty())
        {
            map << (k % 2);   // the old rule: every other fixture
            continue;
        }
        int zone = 0;          // a fixture in no zone (a new one): zone 1
        for (int z = 0; z < qMin(4, int(zones.count())); z++)
        {
            for (const QJsonValue &f : zones.at(z).toObject().value("fixtures").toArray())
                if (quint32(f.toInt(-1)) == id)
                    zone = z;
        }
        map << zone;
    }
    return map;
}

QColor WebAccessLive::fixtureOutputColor(const Fixture *fxi, const QByteArray &dmx, double *brightness)
{
    int r = -1, g = -1, b = -1, w = 0, dimmer = -1, plain = -1;
    for (quint32 c = 0; c < fxi->channels(); c++)
    {
        const QLCChannel *ch = fxi->channel(c);
        const int addr = int(fxi->address() + c);
        if (ch == nullptr || ch->group() != QLCChannel::Intensity || addr >= dmx.size())
            continue;
        const int v = uchar(dmx.at(addr));
        switch (ch->colour())
        {
            case QLCChannel::Red: r = v; break;
            case QLCChannel::Green: g = v; break;
            case QLCChannel::Blue: b = v; break;
            case QLCChannel::White: w = v; break;
            case QLCChannel::NoColour:
                if (ch->preset() == QLCChannel::IntensityMasterDimmer || ch->preset() == QLCChannel::IntensityDimmer)
                    dimmer = qMax(dimmer, v);
                else
                    plain = qMax(plain, v);
            break;
            default: break;
        }
    }
    if (dimmer < 0)
        dimmer = plain;

    double red, green, blue;
    if (r < 0 && g < 0 && b < 0)
    {
        // a dimmer only light: white, as bright as the dimmer
        red = green = blue = 255.0;
        if (dimmer < 0)
            dimmer = w;
    }
    else
    {
        red = qMin(255, qMax(0, r) + w);
        green = qMin(255, qMax(0, g) + w);
        blue = qMin(255, qMax(0, b) + w);
    }
    const double top = qMax(red, qMax(green, blue));
    const double bright = (top / 255.0) * (dimmer < 0 ? 1.0 : dimmer / 255.0);
    if (brightness)
        *brightness = bright;
    if (top <= 0 || bright <= 0.004)
        return QColor(0, 0, 0);
    return QColor(qRound(red * 255.0 / top), qRound(green * 255.0 / top), qRound(blue * 255.0 / top));
}

QJsonObject WebAccessLive::captureDesignLook(Doc *doc, const QJsonObject &layout)
{
    QList<Fixture *> fixtures = doc->fixtures();
    std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    const QList<int> zones = designZoneMap(fixtures, layout);
    const int zoneCount = layout.value("zones").toArray().isEmpty()
                          ? 2 : qBound(1, int(layout.value("zones").toArray().count()), 4);

    // the last whole frame each universe sent out
    QList<QByteArray> output;
    for (Universe *u : doc->inputOutputMap()->claimUniverses())
        output << u->lastOutputValues();
    doc->inputOutputMap()->releaseUniverses(false);

    // the first fixture of a zone (by id) speaks for it
    QList<QColor> colors;
    QList<double> bright;
    for (int z = 0; z < zoneCount; z++)
    {
        QColor c(0, 0, 0);
        double br = 0;
        for (int k = 0; k < fixtures.count(); k++)
        {
            if (zones.at(k) != z || int(fixtures.at(k)->universe()) >= output.count())
                continue;
            c = fixtureOutputColor(fixtures.at(k), output.at(int(fixtures.at(k)->universe())), &br);
            break;
        }
        colors << c;
        bright << br;
    }

    double top = 0;
    for (double b : std::as_const(bright))
        top = qMax(top, b);

    QJsonObject look;
    for (int z = 0; z < zoneCount; z++)
    {
        // the level is the brightest zone's: the others get a darker colour
        const double scale = top > 0 ? bright.at(z) / top : 0;
        const QColor c = colors.at(z);
        look[designZoneKeys().at(z)] = QColor(qRound(c.red() * scale), qRound(c.green() * scale),
                                              qRound(c.blue() * scale)).name().mid(1);
    }
    look["level"] = qBound(0, int(qRound(top * 255)), 255);
    look["effect"] = int(FxNone);
    return look;
}

quint32 WebAccessLive::createDesignFunctions(Doc *doc, const QJsonArray &scenes, const QString &title, int *created,
                                             const QJsonObject &layout)
{
    if (created)
        *created = 0;

    QList<Fixture *> all = doc->fixtures();
    std::sort(all.begin(), all.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    // the fixtures left out of the play are not in its scenes at all
    const QList<int> allZones = designZoneMap(all, layout);
    QList<Fixture *> fixtures;
    QList<int> zones;
    for (int k = 0; k < all.count(); k++)
    {
        if (allZones.at(k) < 0)
            continue;
        fixtures << all.at(k);
        zones << allZones.at(k);
    }
    if (fixtures.isEmpty() || scenes.isEmpty())
        return Function::invalidId();

    QString name = title.simplified();
    name.replace('/', '-');
    if (name.isEmpty())
        name = QObject::tr("Peça");
    const QString folder = QString::fromUtf8("Guião/") + name;

    // a new run replaces the functions of the previous one
    QList<quint32> old;
    for (const Function *f : doc->functions())
        if (f->path(true) == folder)
            old << f->id();
    // a running function must be stopped (and the master timer done with it)
    // before it is deleted, or the timer thread uses freed memory
    for (quint32 id : std::as_const(old))
    {
        Function *f = doc->function(id);
        if (f && f->isRunning())
            f->stopAndWait();
    }
    for (quint32 id : std::as_const(old))
    {
        Function *f = doc->function(id);
        if (f && f->isRunning())
        {
            qWarning() << "[Live] function" << id << "still running, not deleted";
            f->setPath(QString());   // out of the play folder: the new run does not clash with it
            continue;
        }
        doc->deleteFunction(id);
    }

    int count = 0;
    auto add = [doc, &folder, &count](Function *f, const QString &fname) -> bool
    {
        f->setName(fname);
        if (!doc->addFunction(f))
        {
            delete f;
            return false;
        }
        f->setPath(folder);
        count++;
        return true;
    };
    auto fillScene = [&fixtures](Scene *scene, const DesignValues &values)
    {
        for (const Fixture *fxi : std::as_const(fixtures))
            scene->addFixture(fxi->id());
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            scene->setValue(it.key().first, it.key().second, it.value());
    };

    Chaser *cues = new Chaser(doc);
    cues->setRunOrder(Function::SingleShot);
    cues->setFadeInMode(Chaser::PerStep);
    cues->setFadeOutMode(Chaser::Common);
    cues->setDurationMode(Chaser::PerStep);

    for (int i = 0; i < scenes.count(); i++)
    {
        const QJsonObject sc = scenes.at(i).toObject();
        // "3 · Clímax" already carries its number
        const QString sceneTitle = sc.value("title").toString().simplified().left(40);
        static const QRegularExpression numbered(QString::fromUtf8("^\\d+\\s*[·.:-]"));
        const QString sceneName = numbered.match(sceneTitle).hasMatch()
                                  ? sceneTitle : QString("%1 %2").arg(i + 1).arg(sceneTitle);
        const int effect = sc.value("effect").toInt();
        const double s = double(qBound(0, sc.value("speed").toInt(128), 255)) / 255.0;
        const double hz = 0.2 + s * 3.8;
        quint32 stepFunction = Function::invalidId();

        // strobe on fixtures with a strobe channel: a still Scene that sets it
        bool hardwareStrobe = effect == FxStrobe;
        DesignValues strobeValues;
        if (hardwareStrobe)
        {
            QJsonObject still = sc;
            still["effect"] = int(FxNone);
            strobeValues = designFrame(fixtures, zones, still, 0.0);
            for (const Fixture *fxi : std::as_const(fixtures))
            {
                bool found = false;
                for (quint32 c = 0; c < fxi->channels(); c++)
                {
                    const int v = strobeValue(fxi->channel(c), uchar(qBound(0, sc.value("speed").toInt(128), 255)));
                    if (v >= 0)
                    {
                        strobeValues[qMakePair(fxi->id(), c)] = uchar(v);
                        found = true;
                    }
                }
                hardwareStrobe = hardwareStrobe && found;
            }
        }

        if (effect == FxNone || hardwareStrobe)
        {
            Scene *scene = new Scene(doc);
            fillScene(scene, hardwareStrobe ? strobeValues : designFrame(fixtures, zones, sc, 0.0));
            if (add(scene, sceneName))
                stepFunction = scene->id();
        }
        else
        {
            // the effect as a looping Sequence: smooth effects as a few
            // cross-faded steps, hard ones sampled finely with equal frames merged
            const bool smooth = effect == FxBreathe || effect == FxRainbow || effect == FxColorWave ||
                                effect == FxCandle || effect == FxFire;
            double period = 2.0 / hz;
            switch (effect)
            {
                case FxRainbow:   period = 1.0 / (hz * 0.15); break;
                case FxCandle:
                case FxFire:      period = 4.0; break;
                case FxPolice:    period = 1.0 / hz; break;
                case FxColorJump: period = 8.0 * 2.0 / hz; break;
                case FxStrobe:    period = 1.0 / (2.0 + s * 18.0); break;
                case FxLightning: period = 3.0 * (7.0 - s * 5.0); break;
                default: break;
            }

            QList<QPair<DesignValues, uint>> frames;   // values, ms
            if (smooth)
            {
                const int n = effect == FxCandle || effect == FxFire ? 16 : 12;
                const uint ms = uint(qMax(40.0, period * 1000.0 / n));
                for (int k = 0; k < n; k++)
                    frames << qMakePair(designFrame(fixtures, zones, sc, period * k / n), ms);
            }
            else
            {
                const double dt = effect == FxStrobe ? period / 10.0 : 0.04;
                const int n = qBound(2, int(std::ceil(period / dt)), 400);
                for (int k = 0; k < n; k++)
                {
                    const DesignValues v = designFrame(fixtures, zones, sc, period * k / n);
                    const uint ms = uint(qMax(20.0, period * 1000.0 / n));
                    if (!frames.isEmpty() && frames.last().first == v)
                        frames.last().second += ms;
                    else
                        frames << qMakePair(v, ms);
                }
                if (frames.count() > 1 && frames.first().first == frames.last().first)
                {
                    frames.first().second += frames.last().second;
                    frames.removeLast();
                }
            }

            // every step lists the same channels, as QLC+ sequences want
            QSet<QPair<quint32, quint32>> keys;
            for (const auto &f : std::as_const(frames))
                for (auto it = f.first.cbegin(); it != f.first.cend(); ++it)
                    keys.insert(it.key());
            QList<QPair<quint32, quint32>> sortedKeys = keys.values();
            std::sort(sortedKeys.begin(), sortedKeys.end());

            Scene *base = new Scene(doc);
            DesignValues zero;
            for (const auto &key : std::as_const(sortedKeys))
                zero[key] = 0;
            fillScene(base, zero);
            if (!add(base, sceneName + QObject::tr(" (base)")))
                continue;

            Sequence *seq = new Sequence(doc);
            seq->setBoundSceneID(base->id());
            seq->setRunOrder(Function::Loop);
            seq->setFadeInMode(Chaser::PerStep);
            seq->setFadeOutMode(Chaser::PerStep);
            seq->setDurationMode(Chaser::PerStep);
            for (const auto &f : std::as_const(frames))
            {
                ChaserStep step(base->id());
                step.fadeIn = smooth ? f.second : 0;
                step.hold = smooth ? 0 : f.second;
                step.duration = f.second;
                step.fadeOut = 0;
                for (const auto &key : std::as_const(sortedKeys))
                    step.values << SceneValue(key.first, key.second, f.first.value(key, 0));
                seq->addStep(step);
            }
            if (add(seq, sceneName + QObject::tr(" (efeito)")))
                stepFunction = seq->id();
        }

        if (stepFunction == Function::invalidId())
            continue;
        ChaserStep cue(stepFunction);
        // an effect (a Sequence) takes no step fade: QLC+ would apply it to
        // every step of the effect and blur it
        const Function *stepFunc = doc->function(stepFunction);
        const bool still = stepFunc != nullptr && stepFunc->type() == Function::SceneType;
        cue.fadeIn = still ? uint(qBound(0, sc.value("fade").toInt(2000), 60000)) : 0;
        cue.hold = Function::infiniteSpeed();
        cue.duration = Function::infiniteSpeed();
        cue.fadeOut = 0;
        TheatreCueEngine::Cue info;
        info.number = QString::number(cues->stepsCount() + 1);
        info.label = sc.value("title").toString().simplified().left(40);
        info.label.remove(QRegularExpression(QString::fromUtf8("^\\d+\\s*[·.:-](?![ºª])\\s*")));   // "3.º ano" keeps its number
        info.notes = sc.value("reason").toString().simplified().left(120);
        info.label.replace('|', '/');
        info.notes.replace('|', '/');
        // cascade: the zones come in one after another (negative: last zone first)
        const double cascade = qBound(-10.0, sc.value("cascade").toDouble(), 10.0);
        if (still && qAbs(cascade) >= 0.05)
        {
            int zoneCount = 1;
            for (int z : std::as_const(zones))
                zoneCount = qMax(zoneCount, z + 1);
            for (int k = 0; k < fixtures.count(); k++)
            {
                const int order = cascade > 0 ? zones.at(k) : zoneCount - 1 - zones.at(k);
                if (order > 0)
                    info.fixtureDelayMs.insert(fixtures.at(k)->id(), qRound(order * qAbs(cascade) * 1000));
            }
        }
        cue.note = TheatreCueEngine::packNote(info);
        cues->addStep(cue);
    }

    if (cues->stepsCount() == 0 || !add(cues, QString::fromUtf8("🎬 ") + name))
    {
        if (cues->id() == Function::invalidId())
            delete cues;
        if (created)
            *created = count;
        return Function::invalidId();
    }
    if (created)
        *created = count;
    return cues->id();
}

QMap<QPair<quint32, quint32>, uchar> WebAccessLive::stageValues() const
{
    QMap<QPair<quint32, quint32>, uchar> values;
    InputOutputMap *io = m_doc->inputOutputMap();
    QList<Universe *> universes = io->claimUniverses();
    for (const Fixture *fxi : m_doc->fixtures())
    {
        const quint32 u = fxi->universe();
        if (u >= quint32(universes.count()))
            continue;
        const QByteArray dmx = universes.at(int(u))->preGMValues();
        for (quint32 i = 0; i < fxi->channels(); i++)
        {
            const quint32 address = fxi->address() + i;
            if (address < quint32(dmx.size()))
                values[qMakePair(fxi->id(), i)] = uchar(dmx.at(int(address)));
        }
    }
    io->releaseUniverses(false);

    // what Live sets now wins: the universes may still be one tick behind
    const QMap<QPair<quint32, quint32>, uchar> programmer = computeValues();
    for (auto it = programmer.cbegin(); it != programmer.cend(); ++it)
        values[it.key()] = it.value();
    return values;
}

QString WebAccessLive::looksMessage() const
{
    // LIVE|looks|<fade ms>|id|rrggbb or -|level 0-255 or -1|capabilities (C colour,
    //   D dimmer, P pan/tilt)|effect|speed ...
    QString msg = QString("LIVE|looks|%1").arg(m_fxFadeMs);
    for (const Fixture *fxi : m_doc->fixtures())
    {
        QString caps;
        QMap<QPair<quint32, quint32>, uchar> probe;
        if (colorValues(fxi, Qt::red, probe))
            caps += 'C';
        for (quint32 i = 0; i < fxi->channels(); i++)
        {
            const QLCChannel *ch = fxi->channel(i);
            if (ch != nullptr && isDimmer(ch)) { caps += 'D'; break; }
        }
        if (hasPanTilt(fxi))
            caps += 'P';
        const QColor c = m_colors.value(fxi->id());
        const QPair<int, int> fx = m_effects.value(fxi->id(), qMakePair(int(FxNone), 128));
        msg += QString("|%1|%2|%3|%4|%5|%6")
                .arg(fxi->id())
                .arg(c.isValid() ? c.name().mid(1) : QString("-"))
                .arg(m_levels.contains(fxi->id()) ? int(m_levels.value(fxi->id())) : -1)
                .arg(caps)
                .arg(fx.first).arg(fx.second);
    }
    return msg;
}

void WebAccessLive::executorValues(QMap<QPair<quint32, quint32>, uchar> &values) const
{
    // memory executors: highest level wins per fixture (HTP), its colour with it
    QMap<quint32, QPair<int, QColor>> looks;
    QJsonArray memories;
    bool parsed = false;
    for (auto it = m_executors.cbegin(); it != m_executors.cend(); ++it)
    {
        const Executor &ex = it.value();
        const int master = ex.flash ? 255 : ex.level;
        if (ex.type != "memory" || master <= 0)
            continue;
        if (!parsed)
        {
            memories = QJsonDocument::fromJson(m_doc->extraData("live.mem").toUtf8()).object().value("list").toArray();
            parsed = true;
        }
        if (int(ex.ref) >= memories.count())
            continue;
        const QJsonObject fx = memories.at(int(ex.ref)).toObject().value("fx").toObject();
        for (auto f = fx.begin(); f != fx.end(); ++f)
        {
            const QJsonArray v = f.value().toArray();
            const quint32 id = f.key().toUInt();
            const int memLevel = v.at(1).toInt(-1) < 0 ? 255 : v.at(1).toInt();
            const int level = memLevel * master / 255;
            const QColor color(v.at(0).toString() == "-" ? QString() : "#" + v.at(0).toString());
            if (!looks.contains(id) || level > looks.value(id).first)
                looks[id] = qMakePair(level, color);
        }
    }
    for (auto it = looks.cbegin(); it != looks.cend(); ++it)
    {
        const Fixture *fxi = m_doc->fixture(it.key());
        if (fxi != nullptr)
            applyLook(fxi, it.value().second, it.value().second.isValid(), it.value().first, values);
    }
}

void WebAccessLive::setExecutorLevel(const QString &key, Executor &ex, int level)
{
    Q_UNUSED(key)
    level = qBound(0, level, 255);
    ex.level = level;
    if (ex.type != "function")
        return;
    Function *f = m_doc->function(ex.ref);
    if (f == nullptr)
        return;
    // start() is queued to the MasterTimer: stopped() tells what was asked,
    // isRunning() only what already happened
    if (level > 0)
    {
        if (f->stopped() || ex.overrideId < 0)
        {
            if (f->stopped())
                f->start(m_doc->masterTimer(), FunctionParent::master());
            ex.overrideId = f->requestAttributeOverride(Function::Intensity, level / 255.0);
        }
        else
            f->adjustAttribute(level / 255.0, ex.overrideId);
    }
    else
    {
        if (ex.overrideId >= 0)
            f->releaseAttributeOverride(ex.overrideId);
        ex.overrideId = -1;
        if (!f->stopped() && !ex.flash)
            f->stop(FunctionParent::master());
    }
}

QString WebAccessLive::executorStateMessage() const
{
    // LIVE|exstate|key|level|flash|running ...
    QString msg = "LIVE|exstate";
    for (auto it = m_executors.cbegin(); it != m_executors.cend(); ++it)
    {
        const Executor &ex = it.value();
        bool running = ex.level > 0 || ex.flash;
        if (ex.type == "function")
        {
            const Function *f = m_doc->function(ex.ref);
            running = f != nullptr && (f->isRunning() || !f->stopped());
        }
        else if (ex.type == "cuelist")
            running = m_cueChaser == ex.ref && m_cueEngine.currentIndex() >= 0;
        msg += QString("|%1|%2|%3|%4").arg(it.key()).arg(ex.level).arg(ex.flash ? 1 : 0).arg(running ? 1 : 0);
    }
    return msg;
}

QMap<QPair<quint32, quint32>, uchar> WebAccessLive::computeValues() const
{
    QMap<QPair<quint32, quint32>, uchar> values;

    // emergency: house light, nothing else counts
    if (m_emergency)
    {
        for (const Fixture *fxi : m_doc->fixtures())
            applyLook(fxi, QColor(Qt::white), true, 255, values);
        return values;
    }

    // executors first: the Live programmer and the tests take over from them
    executorValues(values);
    for (auto it = m_testChannels.cbegin(); it != m_testChannels.cend(); ++it)
        values[it.key()] = it.value();

    // static position (a running movement writes pan/tilt by itself)
    if (!m_position.isEmpty() && m_moveMode == MoveNone)
    {
        QList<const Fixture*> movers;
        for (const Fixture *fxi : m_doc->fixtures())
            if (hasPanTilt(fxi) && inTargets(m_posTargets, fxi->id()))
                movers.append(fxi);
        for (int i = 0; i < movers.count(); i++)
        {
            QPointF p = m_position == "leque" ? fanCenter(m_positionPoint, i, movers.count())
                                              : m_positionPoint;
            panTiltValues(movers[i], p, values);
        }
    }

    for (const Fixture *fxi : m_doc->fixtures())
    {
        if (m_colors.contains(fxi->id()))
            colorValues(fxi, m_colors.value(fxi->id()), values);

        if (m_levels.contains(fxi->id()))
            applyLevel(fxi, m_levels.value(fxi->id()), values);

        if ((m_blinder && inTargets(m_blinderTargets, fxi->id())) || m_highlight.contains(fxi->id()))
            applyFullOn(values, fxi);

        if (m_strobe == false || !inTargets(m_strobeTargets, fxi->id()))
            continue;

        // Strobe needs light coming out: dimmers to full, shutter strobing
        bool canStrobe = false;
        for (quint32 i = 0; i < fxi->channels(); i++)
        {
            int value = strobeValue(fxi->channel(i), m_strobeSpeed);
            if (value >= 0)
            {
                values[qMakePair(fxi->id(), i)] = uchar(value);
                canStrobe = true;
            }
        }
        if (canStrobe)
        {
            for (quint32 i = 0; i < fxi->channels(); i++)
            {
                const QLCChannel *ch = fxi->channel(i);
                if (ch != nullptr && isDimmer(ch))
                    values[qMakePair(fxi->id(), i)] = 255;
            }
        }
    }

    // work light: every fixture full white with open shutter, above all
    if (m_workLight)
    {
        for (const Fixture *fxi : m_doc->fixtures())
            applyFullOn(values, fxi);
    }

    return values;
}

QList<QPair<quint32, quint32> > WebAccessLive::computeSoftStrobeKeys() const
{
    QList<QPair<quint32, quint32> > keys;
    if (m_strobe == false || m_workLight)
        return keys;

    for (const Fixture *fxi : m_doc->fixtures())
    {
        if (!inTargets(m_strobeTargets, fxi->id()))
            continue;

        bool hasStrobe = false;
        QList<quint32> dimmers, mix;
        for (quint32 i = 0; i < fxi->channels(); i++)
        {
            const QLCChannel *ch = fxi->channel(i);
            if (ch == nullptr)
                continue;
            if (strobeValue(ch, 128) >= 0)
                hasStrobe = true;
            else if (isDimmer(ch))
                dimmers.append(i);
            else if (isWhiteMix(ch))
                mix.append(i);
        }
        if (hasStrobe)
            continue;

        // no strobe channel: flash the dimmer, or the colour LEDs of a
        // fixture without dimmer (plain RGB pars)
        for (quint32 i : (dimmers.isEmpty() ? mix : dimmers))
            keys.append(qMakePair(fxi->id(), i));
    }
    return keys;
}

/*********************************************************************
 * Moving heads & dimmer effects
 *********************************************************************/

QPointF WebAccessLive::movePoint(int mode, double cycles, double centerPan,
                                 double centerTilt, double size)
{
    const double a = 2.0 * M_PI * cycles;
    const double r = qBound(0.0, size, 1.0) * 0.5;
    double pan = centerPan, tilt = centerTilt;

    switch (mode)
    {
        case MoveCircle:
            pan += r * std::cos(a);
            tilt += r * std::sin(a);
        break;
        case MoveEight:
            pan += r * std::sin(a);
            tilt += r * 0.5 * std::sin(2.0 * a);
        break;
        case MoveWave:   // side to side sweep with a small lift, "ballyhoo" style
            pan += r * std::sin(a);
            tilt += r * 0.3 * std::sin(3.0 * a);
        break;
        default:
        break;
    }
    return QPointF(qBound(0.0, pan, 1.0), qBound(0.0, tilt, 1.0));
}

double WebAccessLive::dimFxLevel(int mode, double beats, int index, int count)
{
    if (count <= 0)
        return 0.0;

    const double frac = beats - std::floor(beats);
    switch (mode)
    {
        case DimFxChase:
            return (qint64(std::floor(beats)) % count) == index ? 1.0 : 0.0;
        case DimFxWave:
            return 0.5 + 0.5 * std::sin(2.0 * M_PI * (beats / 2.0 - double(index) / double(count)));
        case DimFxRandom:
        {
            // a new random third of the fixtures on every beat, same result
            // for the same beat so every tick of that beat agrees
            quint32 h = qHash(qint64(std::floor(beats)) * 7919 + index);
            return (h % 3) == 0 ? 1.0 : 0.0;
        }
        case DimFxPulse:
            return (1.0 - frac) * (1.0 - frac);   // hit on the beat, then decay
        case DimFxBounce:
        {
            // ping-pong: 1, 2, 3, 2, 1, 2...
            if (count == 1)
                return 1.0 - frac * 0.7;
            const qint64 period = 2 * (count - 1);
            const qint64 step = qint64(std::floor(beats)) % period;
            return (step < count ? step : period - step) == index ? 1.0 : 0.0;
        }
        case DimFxAlternate:
            // odd and even fixtures swap on every beat
            return ((qint64(std::floor(beats)) + index) % 2) == 0 ? 1.0 : 0.0;
        case DimFxBuild:
        {
            // fill up one fixture per beat, then all off for a beat
            const qint64 step = qint64(std::floor(beats)) % (count + 1);
            return index < step ? 1.0 : 0.0;
        }
        case DimFxSparkle:
        {
            // short random flashes, four chances per beat
            const double quarter = beats * 4.0;
            const double qf = quarter - std::floor(quarter);
            const quint32 h = qHash(qint64(std::floor(quarter)) * 31 + index * 977);
            return ((h % 3) == 0 && qf < 0.35) ? 1.0 : 0.0;
        }
        case DimFxSaw:
        {
            // a ramp that runs across the fixtures: rises, then cuts
            double x = beats / 2.0 - double(index) / double(count);
            return x - std::floor(x);
        }
        default:
            return 1.0;
    }
}

bool WebAccessLive::positionPreset(const QString &name, QPointF &point)
{
    static const QMap<QString, QPointF> presets = {
        { "centro",   QPointF(0.5, 0.5) },
        { "cima",     QPointF(0.5, 0.3) },
        { "baixo",    QPointF(0.5, 0.7) },
        { "esquerda", QPointF(0.35, 0.5) },
        { "direita",  QPointF(0.65, 0.5) },
        { "leque",    QPointF(0.5, 0.5) },   // spread per fixture, see fanCenter
    };
    if (!presets.contains(name))
        return false;
    point = presets.value(name);
    return true;
}

void WebAccessLive::panTiltValues(const Fixture *fxi, const QPointF &point,
                                  QMap<QPair<quint32, quint32>, uchar> &values)
{
    const quint16 pan = quint16(qRound(qBound(0.0, point.x(), 1.0) * 65535.0));
    const quint16 tilt = quint16(qRound(qBound(0.0, point.y(), 1.0) * 65535.0));

    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch == nullptr)
            continue;
        quint16 v;
        if (ch->group() == QLCChannel::Pan)
            v = pan;
        else if (ch->group() == QLCChannel::Tilt)
            v = tilt;
        else
            continue;
        values[qMakePair(fxi->id(), i)] =
            ch->controlByte() == QLCChannel::LSB ? uchar(v & 0xFF) : uchar(v >> 8);
    }
}

bool WebAccessLive::dynamicActive() const
{
    return m_moveMode != MoveNone || m_dimFxMode != DimFxNone || !m_effects.isEmpty() || !m_fades.isEmpty();
}

QMap<QPair<quint32, quint32>, uchar> WebAccessLive::dynamicValues(qint64 ms) const
{
    QMap<QPair<quint32, quint32>, uchar> values;
    const double seconds = double(ms) / 1000.0;

    QList<const Fixture*> movers, lights;
    // left to right as on the stage plot: a wave or a chase runs across the stage
    QList<const Fixture*> fixtures;
    for (quint32 id : m_dyn.order)
        if (const Fixture *f = m_doc->fixture(id))
            fixtures.append(f);
    if (fixtures.isEmpty())
        for (const Fixture *f : m_doc->fixtures())
            fixtures.append(f);
    for (const Fixture *fxi : std::as_const(fixtures))
    {
        if (hasPanTilt(fxi) && inTargets(m_dyn.moveTargets, fxi->id()))
            movers.append(fxi);
        if (inTargets(m_dyn.dimTargets, fxi->id()))
            lights.append(fxi);
    }

    if (m_dyn.move != MoveNone)
    {
        for (int i = 0; i < movers.count(); i++)
        {
            double phase = m_dyn.spread ? double(i) / double(movers.count()) : 0.0;
            QPointF c = m_dyn.fan ? fanCenter(m_dyn.center, i, movers.count()) : m_dyn.center;
            QPointF p = movePoint(m_dyn.move, seconds * m_dyn.moveHz + phase, c.x(), c.y(), m_dyn.size);
            panTiltValues(movers[i], p, values);
        }
    }

    if (m_dyn.dimFx != DimFxNone)
    {
        const double beats = seconds * m_dyn.beatsPerSecond;
        for (int i = 0; i < lights.count(); i++)
        {
            const Fixture *fxi = lights[i];
            // strobe and blinder own these dimmers right now
            if (m_dyn.dimBlockAll || m_dyn.dimBlocked.contains(fxi->id()))
                continue;
            const double level = dimFxLevel(m_dyn.dimFx, beats, i, lights.count());

            QList<quint32> dimmers, mix;
            for (quint32 c = 0; c < fxi->channels(); c++)
            {
                const QLCChannel *ch = fxi->channel(c);
                if (ch == nullptr || ch->controlByte() != QLCChannel::MSB)
                    continue;
                if (isDimmer(ch))
                    dimmers.append(c);
                else if (isWhiteMix(ch))
                    mix.append(c);
            }

            if (!dimmers.isEmpty())
            {
                for (quint32 c : dimmers)
                    values[qMakePair(fxi->id(), c)] = uchar(qRound(level * 255.0));
            }
            else if (!mix.isEmpty())
            {
                // no dimmer: scale the colour LEDs (the live colour, or white)
                QMap<QPair<quint32, quint32>, uchar> colour;
                if (m_dyn.colors.contains(fxi->id()))
                    colorValues(fxi, m_dyn.colors.value(fxi->id()), colour);
                for (quint32 c : mix)
                {
                    int base = colour.value(qMakePair(fxi->id(), c), 255);
                    values[qMakePair(fxi->id(), c)] = uchar(qRound(level * base));
                }
            }
        }
    }

    // Lights tab: effects and transitions, on their own clock
    if (!m_dyn.looks.isEmpty())
    {
        const double fxSeconds = double(m_fxClock.elapsed()) / 1000.0;
        for (auto it = m_dyn.looks.cbegin(); it != m_dyn.looks.cend(); ++it)
        {
            const Fixture *fxi = m_doc->fixture(it.key());
            if (fxi != nullptr && !m_dyn.dimBlocked.contains(it.key()) && !m_dyn.dimBlockAll)
                fxLookValues(fxi, it.value(), fxSeconds, values);
        }
    }

    return values;
}

double WebAccessLive::softStrobeHz(uchar speed)
{
    // the MasterTimer runs at 50Hz: above ~12Hz flashes would merge
    return 1.0 + double(speed) * 11.0 / 255.0;
}

bool WebAccessLive::softStrobeLit(qint64 ms, uchar speed)
{
    double period = 1000.0 / softStrobeHz(speed);
    double phase = std::fmod(double(ms), period) / period;
    return phase < 0.35;   // short flash, long dark: reads as a strobe
}

void WebAccessLive::rebuild()
{
    QMap<QPair<quint32, quint32>, uchar> values = computeValues();
    QList<QPair<quint32, quint32> > softKeys = computeSoftStrobeKeys();
    if (m_emergency)
        softKeys.clear();

    DynParams dyn;
    dyn.move = m_moveMode;
    dyn.size = m_moveSize;
    dyn.moveHz = 0.05 + double(m_moveSpeed) * 0.95 / 255.0;    // up to 1 turn/s
    dyn.spread = m_moveSpread;
    dyn.fan = m_position == "leque";
    dyn.center = m_position.isEmpty() ? QPointF(0.5, 0.5) : m_positionPoint;
    dyn.dimFx = m_dimFxMode;
    dyn.moveTargets = m_moveTargets;
    dyn.dimTargets = m_dimTargets;
    for (const QSet<quint32> *targets : { m_strobe ? &m_strobeTargets : nullptr,
                                          m_blinder ? &m_blinderTargets : nullptr })
    {
        if (targets == nullptr)
            continue;
        if (targets->isEmpty())
            dyn.dimBlockAll = true;
        dyn.dimBlocked.unite(*targets);
    }
    int bpm = m_doc->inputOutputMap()->bpmNumber();
    dyn.beatsPerSecond = (m_dimFxBpm && bpm > 0) ? double(bpm) / 60.0
                                                 : 0.5 + double(m_dimFxSpeed) * 7.5 / 255.0;
    dyn.colors = m_colors;

    // transitions that are over are only the static look now
    const qint64 nowMs = m_fxClock.elapsed();
    for (auto it = m_fades.begin(); it != m_fades.end(); )
    {
        if (nowMs - it.value().fadeStart > it.value().fadeMs)
            it = m_fades.erase(it);
        else
            ++it;
    }
    QMap<int, int> perEffect;
    // effects that travel (wave, chase...) go left to right as on the stage plot
    const QList<const Fixture *> ordered = orderedFixtures();
    for (const Fixture *f : ordered)
        dyn.order.append(f->id());
    for (const Fixture *fxi : ordered)
    {
        const quint32 id = fxi->id();
        const bool fx = m_effects.contains(id);
        if (!fx && !m_fades.contains(id))
            continue;
        FxLook look = m_fades.value(id);
        look.color = m_colors.value(id);
        look.level = m_levels.contains(id) ? int(m_levels.value(id)) : -1;
        if (fx)
        {
            look.effect = m_effects.value(id).first;
            look.speed = m_effects.value(id).second;
            look.beatHz = (m_fxSync && bpm > 0) ? double(bpm) / 60.0 : 0.0;
            look.index = perEffect.value(look.effect);
            perEffect[look.effect]++;
        }
        dyn.looks.insert(id, look);
    }
    for (auto it = dyn.looks.begin(); it != dyn.looks.end(); ++it)
        it.value().count = qMax(1, perEffect.value(it.value().effect));

    bool dynamic = dynamicActive() && !m_emergency;

    // how many fixtures the phone holds (shown with "give back to QLC+")
    QSet<quint32> held;
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        held.insert(it.key().first);
    for (auto it = dyn.looks.cbegin(); it != dyn.looks.cend(); ++it)
        held.insert(it.key());
    if (dynamic || !softKeys.isEmpty())
    {
        if (m_dimFxMode != DimFxNone && !m_dimTargets.isEmpty())
            held.unite(m_dimTargets);
        else if (m_dimFxMode != DimFxNone || m_strobe || m_blinder || m_moveMode != MoveNone)
            for (const Fixture *f : m_doc->fixtures())
                held.insert(f->id());
    }
    m_heldCount = int(held.count());

    QMutexLocker locker(&m_mutex);
    m_values = values;
    m_padOverride = m_pad.isEmpty() ? QSet<quint32>() : m_padTargets;
    m_workLightActive = m_workLight;
    m_dyn = dyn;
    if (dynamic && !m_dynamic)
        m_dynamicClock.start();
    m_dynamic = dynamic;
    if (!softKeys.isEmpty() && m_softStrobeKeys.isEmpty())
        m_softStrobeClock.start();
    m_softStrobeKeys = softKeys;
    m_softStrobeSpeed = m_strobeSpeed;
    m_dirty = true;
}

/*********************************************************************
 * State changes
 *********************************************************************/

void WebAccessLive::setStrobe(bool on, int speed)
{
    if (on && !m_strobe)
        m_strobeTargets = m_selection;
    m_strobe = on;
    if (speed >= 0)
        m_strobeSpeed = uchar(qBound(0, speed, 255));
    rebuild();
}

void WebAccessLive::setBlinder(bool on)
{
    if (on)
        m_blinderTargets = m_selection;
    m_blinder = on;
    rebuild();
}

void WebAccessLive::setHighlight(quint32 fxi, bool on)
{
    if (on)
        m_highlight.insert(fxi);
    else
        m_highlight.remove(fxi);
    rebuild();
}

void WebAccessLive::setTestChannel(quint32 fxi, quint32 ch, int value)
{
    if (value < 0)
        m_testChannels.remove(qMakePair(fxi, ch));
    else
        m_testChannels[qMakePair(fxi, ch)] = uchar(qBound(0, value, 255));
    rebuild();
}

void WebAccessLive::setColor(const QString &hex)
{
    QColor color(hex.startsWith('#') ? hex : "#" + hex);

    // the colour (or "off") goes to the selected fixtures only
    QList<quint32> targets;
    if (m_selection.isEmpty())
    {
        for (const Fixture *fxi : m_doc->fixtures())
            targets.append(fxi->id());
    }
    else
    {
        targets = m_selection.values();
    }

    for (quint32 id : targets)
    {
        if (color.isValid())
            m_colors[id] = color;
        else
            m_colors.remove(id);
    }
    rebuild();
}

void WebAccessLive::releaseAll()
{
    m_pad.clear();
    stopAutoAndBuild();
    m_strobe = false;
    m_blinder = false;
    m_colors.clear();
    m_levels.clear();
    m_allLevel = -1;
    m_effects.clear();
    m_fades.clear();
    m_position.clear();
    m_moveMode = MoveNone;
    m_dimFxMode = DimFxNone;
    m_strobeTargets.clear();
    m_blinderTargets.clear();
    m_posTargets.clear();
    m_moveTargets.clear();
    m_dimTargets.clear();
    m_highlight.clear();
    m_testChannels.clear();
    rebuild();
}


/*********************************************************************
 * Autopilot and build/drop
 *********************************************************************/

const QStringList &WebAccessLive::autoPalette()
{
    // the QLC+ colours of the Live page, in hue order (white kept out:
    // it is what the drop flashes)
    static const QStringList palette = {
        "ff0000", "ff9900", "ffff00", "00ff00", "00ffff", "0000ff", "9900ff", "ff00ff" };
    return palette;
}

static quint32 autoHash(quint32 x)
{
    x ^= x >> 16; x *= 0x7feb352dU;
    x ^= x >> 15; x *= 0x846ca68bU;
    x ^= x >> 16;
    return x;
}

WebAccessLive::AutoLook WebAccessLive::autoLook(quint32 seed, int step, const QString &style,
                                               int prevColor)
{
    const QStringList &pal = autoPalette();
    const int n = pal.count();
    const quint32 h = autoHash(seed * 2654435761U + quint32(step) * 40503U + 17U);

    QString st = style;
    if (st == "mix")
        st = (step / 4) % 2 == 0 ? "festa" : "calmo";   // 4 looks of each, in turn

    AutoLook look;
    // never the same main colour twice in a row
    int idx = int(h % quint32(n));
    if (prevColor >= 0 && prevColor < n)
        idx = (prevColor + 1 + int(h % quint32(n - 1))) % n;
    look.colorIndex = idx;
    look.a = QColor("#" + pal.at(idx));

    if (st == "calmo")
    {
        // neighbour colours and slow, soft movement
        const int side = (h >> 8) & 1 ? 1 : n - 1;
        look.b = QColor("#" + pal.at((idx + side) % n));
        static const int calm[] = { DimFxWave, DimFxNone, DimFxWave, DimFxSaw };
        look.dimFx = calm[(h >> 12) % 4];
    }
    else
    {
        // contrasting colours (3 to 5 steps away on the wheel) and punchy effects
        look.b = QColor("#" + pal.at((idx + 3 + int((h >> 8) % 3)) % n));
        static const int party[] = { DimFxChase, DimFxBounce, DimFxAlternate,
                                     DimFxPulse, DimFxSparkle, DimFxChase };
        look.dimFx = party[(h >> 12) % 6];
    }
    return look;
}

int WebAccessLive::autoPeriodMs(int bpm, int bars)
{
    bpm = qBound(20, bpm, 300);
    bars = qBound(1, bars, 32);
    return int(qRound64(60000.0 / bpm * 4 * bars));
}

int WebAccessLive::buildStrobeSpeed(qint64 ms, int bpm)
{
    // from a slow flicker to the fastest strobe over 8 beats
    const double total = 60000.0 / qBound(20, bpm, 300) * 8;
    const double t = qBound(0.0, double(ms) / total, 1.0);
    return int(qRound(40 + 215 * t * t));
}

void WebAccessLive::autoNext()
{
    if (m_autoTargets.isEmpty())
    {
        for (const Fixture *fxi : m_doc->fixtures())
            m_autoTargets.append(fxi->id());
        std::sort(m_autoTargets.begin(), m_autoTargets.end());
    }
    if (m_autoTargets.isEmpty())
        return;

    const AutoLook look = autoLook(m_autoSeed, m_autoStep++, m_autoStyle, m_autoPrevColor);
    m_autoPrevColor = look.colorIndex;

    QStringList even, odd;
    for (int i = 0; i < m_autoTargets.count(); i++)
        (i % 2 == 0 ? even : odd) << QString::number(m_autoTargets.at(i));

    // per fixture effects of the Lights tab would fight the look
    handleCommand({ "fxset", QStringList(even + odd).join(','), "effect", "0" });
    // lit even when the show keeps the dimmers down (a level chosen by hand stays)
    QStringList unlit;
    for (quint32 id : m_autoTargets)
        if (!m_levels.contains(id))
            unlit << QString::number(id);
    if (!unlit.isEmpty())
        handleCommand({ "fxset", unlit.join(','), "level", "255" });
    handleCommand({ "fxset", even.join(','), "color", look.a.name().mid(1) });
    if (!odd.isEmpty())
        handleCommand({ "fxset", odd.join(','), "color", look.b.name().mid(1) });

    m_dimTargets.clear();
    for (quint32 id : m_autoTargets)
        m_dimTargets.insert(id);
    m_dimFxMode = look.dimFx;
    m_dimFxBpm = true;
    rebuild();
}

void WebAccessLive::setAuto(bool on, int bars, const QString &style, const QString &targets)
{
    if (bars > 0)
        m_autoBars = qBound(1, bars, 32);
    if (style == "festa" || style == "calmo" || style == "mix")
        m_autoStyle = style;

    if (!on)
    {
        if (m_autoTimer)
            m_autoTimer->stop();
        m_autoOn = false;
        return;
    }

    if (m_autoTimer == nullptr)
    {
        m_autoTimer = new QTimer();
        m_autoTimer->setSingleShot(true);
        QObject::connect(m_autoTimer, &QTimer::timeout, [this]()
        {
            if (!m_autoOn)
                return;
            autoNext();
            // the period follows the tempo (TAP or Music Reactive) at every change
            m_autoTimer->start(autoPeriodMs(m_doc->inputOutputMap()->bpmNumber(), m_autoBars));
        });
    }

    // the lights it plays on: "all", a list of ids, or the DJ selection
    QList<quint32> chosen;
    if (targets == "all")
    {
        for (const Fixture *fxi : m_doc->fixtures())
            chosen.append(fxi->id());
    }
    else if (!targets.isEmpty())
    {
        for (const QString &id : targets.split(',', Qt::SkipEmptyParts))
            if (m_doc->fixture(id.toUInt()) != nullptr)
                chosen.append(id.toUInt());
    }
    else if (!m_autoOn)
    {
        for (quint32 id : m_selection)
            chosen.append(id);
    }
    std::sort(chosen.begin(), chosen.end());

    if (!m_autoOn || (!chosen.isEmpty() && chosen != m_autoTargets))
    {
        if (!m_autoOn)
        {
            m_autoSeed = quint32(QDateTime::currentMSecsSinceEpoch());
            m_autoStep = 0;
        }
        m_autoOn = true;
        m_autoTargets = chosen;     // empty: every fixture (filled by autoNext)
        autoNext();
    }
    m_autoTimer->start(autoPeriodMs(m_doc->inputOutputMap()->bpmNumber(), m_autoBars));
}

void WebAccessLive::setBuild(bool on)
{
    const int bpm = m_doc->inputOutputMap()->bpmNumber();
    if (on)
    {
        if (m_buildOn)
            return;
        if (m_dropTimer)
            m_dropTimer->stop();
        m_buildOn = true;
        m_buildClock.start();
        // a strobe on dark fixtures shows nothing: no colour yet = a look first
        if (m_colors.isEmpty() && m_levels.isEmpty() && m_allLevel <= 0)
        {
            if (!m_autoOn)
                m_autoTargets.clear();
            autoNext();
        }
        setBlinder(false);
        setStrobe(true, buildStrobeSpeed(0, bpm));
        if (m_buildTimer == nullptr)
        {
            m_buildTimer = new QTimer();
            m_buildTimer->setInterval(100);
            QObject::connect(m_buildTimer, &QTimer::timeout, [this]()
            {
                if (!m_buildOn)
                    return;
                setStrobe(true, buildStrobeSpeed(m_buildClock.elapsed(),
                                                 m_doc->inputOutputMap()->bpmNumber()));
            });
        }
        m_buildTimer->start();
        return;
    }

    if (!m_buildOn)
        return;
    // DROP: strobe off, everything full for one beat, then a new look
    m_buildOn = false;
    if (m_buildTimer)
        m_buildTimer->stop();
    setStrobe(false, -1);
    setBlinder(true);
    autoNext();
    if (m_autoOn && m_autoTimer)
        m_autoTimer->start(autoPeriodMs(bpm, m_autoBars));   // the phrase starts on the drop

    if (m_dropTimer == nullptr)
    {
        m_dropTimer = new QTimer();
        m_dropTimer->setSingleShot(true);
        QObject::connect(m_dropTimer, &QTimer::timeout, [this]() { setBlinder(false); });
    }
    m_dropTimer->start(qMax(150, 60000 / qBound(20, bpm, 300)));
}

void WebAccessLive::stopAutoAndBuild()
{
    m_autoOn = false;
    m_buildOn = false;
    if (m_autoTimer)
        m_autoTimer->stop();
    if (m_buildTimer)
        m_buildTimer->stop();
    if (m_dropTimer)
        m_dropTimer->stop();
}

/*********************************************************************
 * DMX output
 *********************************************************************/

void WebAccessLive::writeDMX(MasterTimer *timer, QList<Universe*> universes)
{
    Q_UNUSED(timer)

    QMutexLocker locker(&m_mutex);
    if (m_dirty == false && m_softStrobeKeys.isEmpty() && m_dynamic == false &&
        m_cueEngine.isActive() == false && m_sneakFrom.isEmpty() && m_preValues.isEmpty())
        return;

    auto write = [this, &universes](quint32 fxiId, quint32 channelIndex, uchar value, bool merge = false)
    {
        Fixture *fixture = m_doc->fixture(fxiId);
        if (fixture == nullptr)
            return;

        quint32 absAddress = fixture->channelAddress(channelIndex);
        if (absAddress == QLCChannel::invalid())
            return;

        quint32 universeIndex = absAddress >> 9;
        if (int(universeIndex) >= universes.count())
            return;

        Universe *universe = universes[universeIndex];
        QSharedPointer<GenericFader> fader = m_faders.value(universeIndex);
        if (fader.isNull())
        {
            fader = universe->requestFader(Universe::Flashing);
            m_faders[universeIndex] = fader;
        }

        // Override: the live value wins even on HTP channels (colour LEDs),
        // so a colour or a strobe "off" really shows. A plain dimmer level is
        // merged instead (the highest wins): the phone adds light, it never
        // takes the lights away from QLC+
        fader->updateChannel(m_doc, universe, fixture->id(), channelIndex, [value, merge](FadeChannel &fc)
        {
            if (merge)
                fc.removeFlag(FadeChannel::Override);
            else
                fc.addFlag(FadeChannel::Override);
            fc.setCurrent(value);
            fc.setTarget(value);
        });
    };

    if (m_dirty)
    {
        m_dirty = false;

        // LTP channels (strobe, colour macro, pan/tilt...) keep their last
        // value when nobody writes them: the ones the Live lets go of go back
        // to the channel default, or a fixture would keep strobing after a
        // release. A running scene writes them again in the same tick
        for (const QPair<quint32, quint32> &key : std::as_const(m_ownedKeys))
        {
            if (m_values.contains(key))
                continue;
            const Fixture *fxi = m_doc->fixture(key.first);
            const QLCChannel *ch = fxi ? fxi->channel(key.second) : nullptr;
            if (ch == nullptr || ch->group() == QLCChannel::Intensity)
                continue;
            if (int(fxi->universe()) < universes.count())
                universes[fxi->universe()]->write(int(fxi->address() + key.second),
                                                  ch->defaultValue(), true);
        }
        m_ownedKeys.clear();
        for (auto kit = m_values.cbegin(); kit != m_values.cend(); ++kit)
            m_ownedKeys.insert(kit.key());

        // Start from scratch every time something changes: released channels
        // go back to whatever the rest of the show is doing
        QMapIterator<quint32, QSharedPointer<GenericFader> > it(m_faders);
        while (it.hasNext())
        {
            it.next();
            if (int(it.key()) < universes.count())
                universes[it.key()]->dismissFader(it.value());
        }
        m_faders.clear();

        QMapIterator<QPair<quint32, quint32>, uchar> vit(m_values);
        while (vit.hasNext())
        {
            vit.next();
            const Fixture *fxi = m_doc->fixture(vit.key().first);
            const QLCChannel *ch = fxi ? fxi->channel(vit.key().second) : nullptr;
            // a scene pad is the look: its dimmers rule too (else "Tudo preto"
            // or a soft pad could not take light away from a cue)
            write(vit.key().first, vit.key().second, vit.value(),
                  !m_emergency && ch != nullptr && isDimmer(ch) && !m_padOverride.contains(vit.key().first));
        }
    }

    // theatre cues sit under the Live overrides; a cue that plays a function
    // (a looping Sequence...) leaves the channels to that function
    TheatreCueEngine::Values cueValues;
    if (m_cueEngine.isActive() && currentCueIsFunction())
    {
        if (!m_lastCueKeys.isEmpty())
        {
            m_lastCueKeys.clear();
            m_dirty = true;
        }
    }
    else if (m_cueEngine.isActive())
    {
        TheatreCueEngine::Values cues = m_cueEngine.tick(m_cueClock.elapsed());
        cueValues = cues;
        QSet<QPair<quint32, quint32> > keys;
        for (auto cit = cues.cbegin(); cit != cues.cend(); ++cit)
        {
            keys.insert(cit.key());
            if (!m_values.contains(cit.key()))
                write(cit.key().first, cit.key().second, cit.value());
        }
        // a channel the cues released would stay frozen in the fader:
        // rebuild it on the next tick so it goes back to the show
        for (const QPair<quint32, quint32> &key : std::as_const(m_lastCueKeys))
        {
            if (!keys.contains(key))
            {
                m_dirty = true;
                break;
            }
        }
        m_lastCueKeys = keys;
    }
    else if (!m_lastCueKeys.isEmpty())
    {
        m_lastCueKeys.clear();
    }

    if (m_dynamic)
    {
        QMap<QPair<quint32, quint32>, uchar> dyn = dynamicValues(m_dynamicClock.elapsed());
        QMapIterator<QPair<quint32, quint32>, uchar> dit(dyn);
        while (dit.hasNext())
        {
            dit.next();
            // the work light keeps its intensity and colour
            if (!m_values.contains(dit.key()) || !m_workLightActive)
                write(dit.key().first, dit.key().second, dit.value());
        }
    }

    if (!m_softStrobeKeys.isEmpty())
    {
        uchar value = softStrobeLit(m_softStrobeClock.elapsed(), m_softStrobeSpeed) ? 255 : 0;
        for (const QPair<quint32, quint32> &key : std::as_const(m_softStrobeKeys))
            write(key.first, key.second, value);
    }

    // pre-show look: blended over what the show (the cue on stage) wants, so
    // fading it out reveals the cue instead of going through black
    if (!m_preValues.isEmpty())
    {
        const double alpha = preshowAlpha(m_cueClock.elapsed());
        for (auto it = m_preValues.cbegin(); it != m_preValues.cend(); ++it)
        {
            if (m_values.contains(it.key()))
                continue;   // the phone controls it
            const Fixture *fxi = m_doc->fixture(it.key().first);
            const QLCChannel *ch = fxi ? fxi->channel(it.key().second) : nullptr;
            if (ch == nullptr)
                continue;
            const int under = cueValues.contains(it.key()) ? cueValues.value(it.key())
                            : ch->group() == QLCChannel::Intensity ? 0 : ch->defaultValue();
            // only the light fades; a mode/shutter channel switches at once
            const bool fades = ch->group() == QLCChannel::Intensity;
            const int v = fades ? qRound(under + (it.value() - under) * alpha)
                                : (alpha > 0.001 ? it.value() : under);
            write(it.key().first, it.key().second, uchar(qBound(0, v, 255)));
        }
        if (!m_preTarget && alpha <= 0.0)
        {
            m_preValues.clear();
            m_dirty = true;
        }
    }

    // sneak: what the phone was showing fades into what the show (the cue on
    // stage) wants, then the channels are handed back
    if (!m_sneakFrom.isEmpty())
    {
        const double t = m_sneakMs <= 0 ? 1.0
                       : qBound(0.0, double(m_cueClock.elapsed() - m_sneakStart) / m_sneakMs, 1.0);
        for (auto it = m_sneakFrom.cbegin(); it != m_sneakFrom.cend(); ++it)
        {
            if (m_values.contains(it.key()))
                continue;   // the phone took it again
            const Fixture *fxi = m_doc->fixture(it.key().first);
            const QLCChannel *ch = fxi ? fxi->channel(it.key().second) : nullptr;
            if (ch == nullptr)
                continue;
            const int target = cueValues.contains(it.key()) ? cueValues.value(it.key())
                             : ch->group() == QLCChannel::Intensity ? 0 : ch->defaultValue();
            write(it.key().first, it.key().second, uchar(qRound(it.value() + (target - it.value()) * t)));
        }
        if (t >= 1.0)
        {
            m_sneakFrom.clear();
            m_dirty = true;
        }
    }
}

/*********************************************************************
 * Messages
 *********************************************************************/

QString WebAccessLive::stateMessage() const
{
    InputOutputMap *io = m_doc->inputOutputMap();
    static const char *moves[] = { "none", "circle", "eight", "wave" };
    static const char *dimfx[] = { "none", "chase", "wave", "random", "pulse",
                                   "bounce", "alternate", "build", "sparkle", "saw" };
    QStringList sel;
    for (quint32 id : m_selection)
        sel << QString::number(id);
    std::sort(sel.begin(), sel.end());
    return QString("LIVE|state|%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12|%13|%14|%15|%16|%17|%18|%19")
            .arg(io->blackout() ? 1 : 0)
            .arg(io->grandMasterValue())
            .arg(io->bpmNumber())
            .arg(m_strobe ? 1 : 0)
            .arg(m_strobeSpeed)
            .arg(m_blinder ? 1 : 0)
            .arg(colorState())
            .arg(m_position.isEmpty() ? QString("off") : m_position)
            .arg(QString(moves[m_moveMode]))
            .arg(QString(dimfx[m_dimFxMode]))
            .arg(sel.isEmpty() ? QString("all") : sel.join(','))
            .arg(m_emergency ? 1 : 0)
            .arg(m_allLevel)
            .arg(m_fxSync ? 1 : 0)
            .arg(m_heldCount)
            .arg(m_autoOn ? 1 : 0)
            .arg(m_autoBars)
            .arg(m_autoStyle)
            .arg(m_buildOn ? 1 : 0)
            + "|" + m_pad
            + "|" + clean(outputProblem());
}

QString WebAccessLive::outputProblem() const
{
    // a universe with lights that sends nowhere: no patch, or the interface
    // (USB-DMX cable) is not there any more. Shown as a red banner on /live
    QSet<quint32> used;
    for (Fixture *fxi : m_doc->fixtures())
        used.insert(fxi->universe());
    InputOutputMap *io = m_doc->inputOutputMap();
    QStringList problems;
    for (quint32 u : used)
    {
        if (u >= io->universesCount())
            continue;
        bool ok = false, patched = false;
        for (int i = 0; i < io->outputPatchesCount(u); i++)
        {
            OutputPatch *op = io->outputPatch(u, i);
            if (op == nullptr || !op->isPatched())
                continue;
            patched = true;
            if (op->outputName() != KOutputNone && !op->outputName().isEmpty())
                ok = true;
        }
        if (!ok)
            problems << (patched ? QString::fromUtf8("universo %1: a interface DMX não está ligada").arg(u + 1)
                                 : QString::fromUtf8("universo %1 sem saída (Entradas/Saídas)").arg(u + 1));
    }
    std::sort(problems.begin(), problems.end());
    return problems.join(", ");
}

QString WebAccessLive::functionsMessage() const
{
    QString msg = "LIVE|functions";
    for (const Function *f : m_doc->functions())
    {
        msg += QString("|%1|%2|%3|%4")
                .arg(f->id())
                .arg(Function::typeToString(f->type()))
                .arg(clean(f->name()))
                .arg(f->isRunning() ? 1 : 0);
    }
    return msg;
}

QString WebAccessLive::colorState() const
{
    // the colour of the selection when it is uniform, "mix" or "off" otherwise
    QList<quint32> ids = m_selection.isEmpty() ? m_colors.keys() : m_selection.values();
    QString common;
    for (quint32 id : ids)
    {
        QString name = m_colors.contains(id) ? m_colors.value(id).name().mid(1) : QString("off");
        if (common.isEmpty())
            common = name;
        else if (common != name)
            return "mix";
    }
    return common.isEmpty() ? QString("off") : common;
}

QString WebAccessLive::groupsMessage() const
{
    QString msg = "LIVE|groups";
    for (const FixtureGroup *grp : m_doc->fixtureGroups())
    {
        QStringList ids;
        for (quint32 id : grp->fixtureList())
            ids << QString::number(id);
        msg += QString("|%1|%2|%3").arg(grp->id()).arg(clean(grp->name())).arg(ids.join(','));
    }
    return msg;
}

QString WebAccessLive::diagnosticsMessage() const
{
    // what the operator needs to know when "a light does not come on"
    InputOutputMap *io = m_doc->inputOutputMap();
    QJsonArray universes, problems, fixtures;
    auto problem = [&problems](const QString &level, const QString &text)
    {
        problems.append(QJsonObject{ { "level", level }, { "text", text } });
    };

    QMap<quint32, QList<const Fixture*> > byUniverse;
    for (const Fixture *fxi : m_doc->fixtures())
    {
        byUniverse[fxi->universe()].append(fxi);
        fixtures.append(QJsonObject{
            { "id", int(fxi->id()) }, { "name", fxi->name() },
            { "universe", int(fxi->universe()) + 1 },
            { "start", int(fxi->address()) + 1 },
            { "end", int(fxi->address() + fxi->channels()) } });

        if (fxi->address() + fxi->channels() > 512)
            problem("error", QString("%1 passa o fim do universo %2 (vai até ao canal %3 de 512).")
                    .arg(fxi->name()).arg(fxi->universe() + 1).arg(fxi->address() + fxi->channels()));
    }

    const QStringList names = io->universeNames();
    for (quint32 u = 0; u < io->universesCount(); u++)
    {
        QJsonArray outputs;
        for (int i = 0; i < io->outputPatchesCount(u); i++)
        {
            OutputPatch *op = io->outputPatch(u, i);
            if (op != nullptr && op->pluginName() != "None" && !op->outputName().isEmpty())
                outputs.append(QJsonObject{ { "plugin", op->pluginName() }, { "output", op->outputName() } });
        }
        const int count = byUniverse.value(u).count();
        universes.append(QJsonObject{
            { "index", int(u) + 1 }, { "name", u < quint32(names.count()) ? names.at(u) : QString() },
            { "outputs", outputs }, { "fixtures", count } });

        if (count > 0 && outputs.isEmpty())
            problem("error", QString("O universo %1 tem %2 luz(es) mas nenhuma saída configurada: "
                                     "liga-o ao cabo/interface em Entradas/Saídas.").arg(u + 1).arg(count));
    }

    // overlapping addresses in the same universe
    for (auto it = byUniverse.cbegin(); it != byUniverse.cend(); ++it)
    {
        QList<const Fixture*> list = it.value();
        std::sort(list.begin(), list.end(), [](const Fixture *a, const Fixture *b) { return a->address() < b->address(); });
        for (int i = 0; i + 1 < list.count(); i++)
        {
            for (int j = i + 1; j < list.count(); j++)
            {
                const Fixture *a = list[i], *b = list[j];
                if (b->address() >= a->address() + a->channels())
                    break;
                problem("warning", QString("Endereços sobrepostos no universo %1: %2 (%3-%4) e %5 (%6-%7).")
                        .arg(it.key() + 1)
                        .arg(a->name()).arg(a->address() + 1).arg(a->address() + a->channels())
                        .arg(b->name()).arg(b->address() + 1).arg(b->address() + b->channels()));
            }
        }
    }

    if (io->blackout())
        problem("warning", "O BLACKOUT está ligado: nada sai para as luzes.");
    if (io->grandMasterValue() < 255)
        problem("info", QString("O Grand Master está a %1%.").arg(qRound(io->grandMasterValue() / 2.55)));
    if (m_doc->fixtures().isEmpty())
        problem("info", "O projeto ainda não tem luzes (fixtures).");

    QJsonObject root{ { "universes", universes }, { "problems", problems }, { "fixtures", fixtures } };
    return "LIVE|diag|" + QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

QString WebAccessLive::dmxMessage(quint32 universe) const
{
    // the 512 values actually sent to the interface, as hex
    InputOutputMap *io = m_doc->inputOutputMap();
    if (universe >= io->universesCount())
        return QString();

    QByteArray values;
    QList<Universe*> universes = io->claimUniverses();
    if (int(universe) < universes.count())
        values = universes[universe]->lastOutputValues();
    io->releaseUniverses(false);
    if (io->blackout())
        values.fill(0);   // HTP channels are 0 on the wire; shown all black, plain and clear

    values = values.left(512);
    values.append(QByteArray(512 - values.size(), 0));
    return QString("LIVE|dmx|%1|%2").arg(universe).arg(QString::fromLatin1(values.toHex()));
}

QString WebAccessLive::fixturesMessage() const
{
    QString msg = "LIVE|fixtures";
    for (const Fixture *fxi : m_doc->fixtures())
    {
        bool canStrobe = false;
        for (quint32 i = 0; i < fxi->channels() && !canStrobe; i++)
            canStrobe = strobeValue(fxi->channel(i), 128) >= 0;

        msg += QString("|%1|%2|%3|%4|%5")
                .arg(fxi->id())
                .arg(clean(fxi->name()))
                .arg(fxi->universe() + 1)
                .arg(fxi->address() + 1)
                .arg(canStrobe ? 1 : 0);
    }
    return msg;
}

QString WebAccessLive::fixtureChannelsMessage(quint32 fxiId) const
{
    const Fixture *fxi = m_doc->fixture(fxiId);
    if (fxi == nullptr)
        return QString();

    QString msg = QString("LIVE|channels|%1").arg(fxiId);
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        int value = m_testChannels.value(qMakePair(fxiId, i), 0);
        msg += QString("|%1|%2").arg(ch ? clean(ch->name()) : QString::number(i + 1)).arg(value);
    }
    return msg;
}

QString WebAccessLive::chaserStep(quint32 fid, bool forward)
{
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    if (chaser == nullptr)
        return QString();

    if (chaser->isRunning() == false)
    {
        chaser->start(m_doc->masterTimer(), FunctionParent::master());
    }
    else
    {
        ChaserAction action;
        action.m_action = forward ? ChaserNextStep : ChaserPreviousStep;
        action.m_masterIntensity = 1.0;
        action.m_stepIntensity = 1.0;
        action.m_fadeMode = Chaser::FromFunction;
        action.m_stepIndex = -1;
        chaser->setAction(action);
    }
    return QString("LIVE|step|%1").arg(fid);
}

/*********************************************************************
 * Commands
 *********************************************************************/

QString WebAccessLive::handleCommand(const QStringList &args)
{
    if (args.isEmpty())
        return QString();

    const QString cmd = args.at(0);
    auto arg = [&args](int i) { return i < args.count() ? args.at(i) : QString(); };
    InputOutputMap *io = m_doc->inputOutputMap();

    // the lights are changed by hand: no pad is "on" any more (a second tap
    // must not sneak these changes away), the dimmers merge with the show again
    if (!m_pad.isEmpty() && (cmd == "fxset" || cmd == "color" || cmd == "auto" || cmd == "dimfx" ||
                             cmd == "move" || cmd == "strobe" || cmd == "blinder" || cmd == "alllevel"))
    {
        m_pad.clear();
        m_padTargets.clear();
    }

    if (cmd == "state")
        return stateMessage();
    else if (cmd == "blackout")
    {
        stopPanic(false);
        io->setBlackout(arg(1).toInt() != 0);
    }
    else if (cmd == "blackoutToggle")
    {
        if (m_panicTimer && m_panicTimer->isActive())
            stopPanic(false);   // the panic is cancelled, the lights stay as they are
        else
            io->toggleBlackout();
    }
    else if (cmd == "panic")
    {
        // QLab-style panic: a gentle fade to black; pressed again = black now
        if (m_panicTimer && m_panicTimer->isActive())
            stopPanic(true);
        else if (!io->blackout())
        {
            m_panicMs = qBound(0, int(arg(1).toDouble() * 1000), 30000);
            m_panicFromGm = io->grandMasterValue();
            m_panicStart = m_cueClock.elapsed();
            if (m_panicMs == 0)
                stopPanic(true);
            else
            {
                if (m_panicTimer == nullptr)
                {
                    m_panicTimer = new QTimer();
                    m_panicTimer->setInterval(25);
                    QObject::connect(m_panicTimer, &QTimer::timeout, [this]()
                    {
                        const double t = double(m_cueClock.elapsed() - m_panicStart) / qMax(1, m_panicMs);
                        if (t >= 1.0)
                            stopPanic(true);
                        else   // quadratic: the end of the fade is gentle
                            m_doc->inputOutputMap()->setGrandMasterValue(uchar(qRound(m_panicFromGm * (1 - t) * (1 - t))));
                    });
                }
                m_panicTimer->start();
            }
        }
        return stateMessage();
    }
    else if (cmd == "sneak")
    {
        // Eos-style sneak: the phone's looks fade back to the show in N s
        QMap<QPair<quint32, quint32>, uchar> from;
        {
            QMutexLocker locker(&m_mutex);
            from = m_values;
            // a sneak during a sneak starts from where it is now
            for (auto it = m_sneakFrom.cbegin(); it != m_sneakFrom.cend(); ++it)
                if (!from.contains(it.key()))
                    from.insert(it.key(), it.value());
        }
        const bool workLight = m_workLight;
        releaseAll();
        QMutexLocker locker(&m_mutex);
        if (workLight)
            for (const QPair<quint32, quint32> &k : m_values.keys())
                from.remove(k);
        m_sneakFrom = from;
        m_sneakStart = m_cueClock.elapsed();
        m_sneakMs = qBound(0, int(arg(1).toDouble() * 1000), 60000);
        locker.unlock();
        return stateMessage();
    }
    else if (cmd == "gm")
        io->setGrandMasterValue(uchar(qBound(0, arg(1).toInt(), 255)));
    else if (cmd == "bpm")
    {
        int bpm = qBound(20, arg(1).toInt(), 300);
        if (io->beatGeneratorType() != InputOutputMap::Internal)
            io->setBeatGeneratorType(InputOutputMap::Internal);
        io->setBpmNumber(bpm);
        rebuild();   // dimmer effects follow the new tempo
    }
    else if (cmd == "strobe")
        setStrobe(arg(1).toInt() != 0, arg(2).isEmpty() ? -1 : arg(2).toInt());
    else if (cmd == "blinder")
        setBlinder(arg(1).toInt() != 0);
    else if (cmd == "color")
        setColor(arg(1));
    else if (cmd == "cuemanualgo")
    {
        // GO by hand: the first move of the fader starts the next cue waiting
        // for it, then the fader drives the crossfade up to 100%
        const qint64 now = m_cueClock.elapsed();
        const int level = qBound(0, arg(2).toInt(), 100);
        bool manual;
        {
            QMutexLocker locker(&m_mutex);
            manual = m_cueEngine.isManual();
        }
        if (!manual)
        {
            if (level > 20)
                return QString();   // a finished drag, not a new one
            bool previous;
            {
                QMutexLocker locker(&m_mutex);
                previous = m_cueEngine.manualMode();
                m_cueEngine.setManualMode(true);
            }
            const QString reply = cueCommand("cuego", QStringList() << "cuego" << arg(1));
            {
                QMutexLocker locker(&m_mutex);
                m_cueEngine.setManualMode(previous);
                manual = m_cueEngine.isManual();
            }
            trackRehearsal();
            if (!manual)
                return reply;
        }
        {
            QMutexLocker locker(&m_mutex);
            m_cueEngine.setManualLevel(level, now);
        }
        trackRehearsal();
        return QString();
    }
    else if (cmd == "pad")
        return padCommand(args);

    else if (cmd == "padget")
        return padsMessage();
    else if (cmd == "preshow")
    {
        // preshow|on|#color|level|fadeSecs   preshow|off|fadeSecs   preshow|get
        // preshow|save|{"color","level","fade"}: the choice kept in the project
        if (arg(1) == "on")
            setPreshow(true, arg(2), arg(3).isEmpty() ? m_preLevel : arg(3).toInt(),
                       int(qBound(0.0, arg(4).toDouble(), 120.0) * 1000));
        else if (arg(1) == "off")
            setPreshow(false, QString(), 0, int(qBound(0.0, arg(2).isEmpty() ? 3.0 : arg(2).toDouble(), 120.0) * 1000));
        else if (arg(1) == "save")
        {
            const QJsonObject in = QJsonDocument::fromJson(args.mid(2).join("|").toUtf8()).object();
            const QColor c(in.value("color").toString());
            const QJsonObject o{ { "color", c.isValid() ? c.name() : QString("#1a3cff") },
                                 { "level", qBound(0, in.value("level").toInt(100), 255) },
                                 { "fade", qBound(0.0, in.value("fade").toDouble(5), 120.0) } };
            m_doc->setExtraData("live.preshow", QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
        }
        return preshowMessage();
    }
    else if (cmd == "cueview")
        return cueViewMessage();
    else if (cmd == "audio")
        return audioCommand(args);
    else if (cmd == "cuestart")
    {
        // cuestart|fid|fadeSecs|waitSecs: pressed again while counting = cancel
        if (m_startGoAt != 0)
        {
            if (m_startTimer)
                m_startTimer->stop();
            m_startGoAt = 0;
            return cueStateMessage();
        }
        const quint32 fid = arg(1).toUInt();
        if (qobject_cast<Chaser*>(m_doc->function(fid)) == nullptr)
            return QString();
        const int fadeMs = qBound(0, int(arg(2).toDouble() * 1000), 30000);
        const int waitMs = qBound(0, int(arg(3).toDouble() * 1000), 60000);
        if (m_intEndMs != 0)
            intervalCommand(QStringList() << "interval" << "stop");
        int lead = 0;
        if (m_workLight)
        {
            // the work light fades out (a sneak of just its channels)
            QMap<QPair<quint32, quint32>, uchar> from;
            {
                QMutexLocker locker(&m_mutex);
                from = m_values;
            }
            m_workLight = false;
            rebuild();
            QMutexLocker locker(&m_mutex);
            for (const QPair<quint32, quint32> &k : m_values.keys())
                from.remove(k);
            for (auto it = from.cbegin(); it != from.cend(); ++it)
                m_sneakFrom.insert(it.key(), it.value());
            m_sneakStart = m_cueClock.elapsed();
            m_sneakMs = fadeMs;
            lead = fadeMs;
        }
        if (m_preTarget)
        {
            setPreshow(false, QString(), 0, fadeMs);
            lead = fadeMs;
        }
        m_startList = fid;
        m_startGoAt = m_cueClock.elapsed() + lead + waitMs;
        if (m_startTimer == nullptr)
        {
            m_startTimer = new QTimer();
            m_startTimer->setSingleShot(true);
            QObject::connect(m_startTimer, &QTimer::timeout, [this]()
            {
                if (m_startGoAt == 0)
                    return;
                m_startGoAt = 0;
                m_doc->inputOutputMap()->setBlackout(false);
                cueCommand("cuegoto", QStringList() << "cuegoto" << QString::number(m_startList) << "0");
                trackRehearsal();
            });
        }
        m_startTimer->start(lead + waitMs);
        return cueStateMessage();
    }
    else if (cmd == "interval")
        return intervalCommand(args);
    else if (cmd == "showlog")
        return showLogMessage(arg(1).toUInt());
    else if (cmd == "cuepreview")
        return cuePreviewMessage(arg(1).toUInt());
    else if (cmd.startsWith("cue"))
    {
        QString reply = cueCommand(cmd, args);
        trackRehearsal();
        return reply;
    }
    else if (cmd == "rehearsal")
        return rehearsalCommand(args);
    else if (cmd == "showcheck")
        return showCheckMessage(arg(1).toUInt());
    else if (cmd == "stageget" || cmd == "scriptget" || cmd == "memget" || cmd == "execget")
    {
        // stage plot / script notes / memories / executor pages, stored in the project as JSON
        const QString key = cmd == "stageget" ? "stage" : (cmd == "scriptget" ? "script" : (cmd == "memget" ? "mem" : "exec"));
        QString json = m_doc->extraData(QString("live.") + key);
        return QString("LIVE|%1load|%2").arg(key, json.isEmpty() ? QString("{}") : json);
    }
    else if (cmd == "stageset" || cmd == "scriptset" || cmd == "memset" || cmd == "execset")
    {
        const QString key = cmd == "stageset" ? "stage" : (cmd == "scriptset" ? "script" : (cmd == "memset" ? "mem" : "exec"));
        // the JSON may contain '|': it arrives split, put it back together
        const QString json = args.mid(1).join('|');
        const int maxSize = key != "script" ? 512 * 1024 : 4 * 1024 * 1024;
        QJsonParseError error;
        QJsonDocument parsed = QJsonDocument::fromJson(json.toUtf8(), &error);
        if (json.size() > maxSize || error.error != QJsonParseError::NoError || !parsed.isObject())
            return QString("LIVE|%1error").arg(key);
        const QString compact = QString::fromUtf8(parsed.toJson(QJsonDocument::Compact));
        m_doc->setExtraData(QString("live.") + key, compact == "{}" ? QString() : compact);
        // "LIVE|stage|" / "LIVE|script|" replies go to every open tablet
        return QString("LIVE|%1|%2").arg(key, compact);
    }
    else if (cmd == "select")
    {
        // select|all or select|<fixture id>,<fixture id>,...
        m_selection.clear();
        if (arg(1) != "all")
        {
            for (const QString &id : arg(1).split(',', Qt::SkipEmptyParts))
            {
                bool ok = false;
                quint32 fid = id.toUInt(&ok);
                if (ok && m_doc->fixture(fid) != nullptr)
                    m_selection.insert(fid);
            }
        }
    }
    else if (cmd == "groups")
        return groupsMessage();
    else if (cmd == "diag")
        return diagnosticsMessage();
    else if (cmd == "dmx")
        return dmxMessage(arg(1).toUInt());
    else if (cmd == "store")
    {
        // store|<name>: the current static look becomes a new Scene.
        // Running movements/dimmer effects are frozen at this instant;
        // the software strobe cannot be stored (it has no DMX value)
        QMap<QPair<quint32, quint32>, uchar> values = stageValues();
        bool lit = false;
        for (uchar v : std::as_const(values))
            lit = lit || v > 0;
        if (!lit)
            values.clear();
        if (m_dynamic)
        {
            QMap<QPair<quint32, quint32>, uchar> dyn;
            {
                QMutexLocker locker(&m_mutex);
                dyn = dynamicValues(m_dynamicClock.elapsed());
            }
            for (auto it = dyn.cbegin(); it != dyn.cend(); ++it)
                values[it.key()] = it.value();
        }
        if (values.isEmpty())
            return QString("LIVE|stored|0|0");

        Scene *scene = new Scene(m_doc);
        QString name = arg(1).trimmed();
        scene->setName(name.isEmpty() ? QString("Live %1").arg(m_doc->functions().count() + 1) : name.left(64));
        for (auto it = values.cbegin(); it != values.cend(); ++it)
            scene->setValue(it.key().first, it.key().second, it.value());

        if (m_doc->addFunction(scene) == false)
        {
            delete scene;
            return QString("LIVE|stored|0|0");
        }
        return QString("LIVE|stored|%1|%2").arg(scene->id()).arg(values.count());
    }
    else if (cmd == "pos")
    {
        // pos|<preset> or pos|off
        QPointF point;
        if (positionPreset(arg(1), point))
        {
            m_position = arg(1);
            m_positionPoint = point;
            m_posTargets = m_selection;
        }
        else
        {
            m_position.clear();
        }
        rebuild();
    }
    else if (cmd == "move")
    {
        // move|none/circle/eight/wave|size 0-255|speed 0-255|spread 0/1
        static const QMap<QString, int> modes = {
            { "none", MoveNone }, { "circle", MoveCircle }, { "eight", MoveEight }, { "wave", MoveWave } };
        int mode = modes.value(arg(1), MoveNone);
        if (mode != MoveNone && m_moveMode == MoveNone)
            m_moveTargets = m_selection;   // speed/size changes keep the targets
        m_moveMode = mode;
        if (!arg(2).isEmpty())
            m_moveSize = qBound(0, arg(2).toInt(), 255) / 255.0;
        if (!arg(3).isEmpty())
            m_moveSpeed = qBound(0, arg(3).toInt(), 255);
        if (!arg(4).isEmpty())
            m_moveSpread = arg(4).toInt() != 0;
        rebuild();
    }
    else if (cmd == "dimfx")
    {
        // dimfx|none/chase/wave/random/pulse|speed 0-255|bpm sync 0/1
        static const QMap<QString, int> modes = {
            { "none", DimFxNone }, { "chase", DimFxChase }, { "wave", DimFxWave },
            { "random", DimFxRandom }, { "pulse", DimFxPulse }, { "bounce", DimFxBounce },
            { "alternate", DimFxAlternate }, { "build", DimFxBuild }, { "sparkle", DimFxSparkle },
            { "saw", DimFxSaw } };
        int mode = modes.value(arg(1), DimFxNone);
        if (mode != DimFxNone && m_dimFxMode == DimFxNone)
            m_dimTargets = m_selection;
        m_dimFxMode = mode;
        if (!arg(2).isEmpty())
            m_dimFxSpeed = qBound(0, arg(2).toInt(), 255);
        if (!arg(3).isEmpty())
            m_dimFxBpm = arg(3).toInt() != 0;
        rebuild();
    }
    else if (cmd == "highlight")
        setHighlight(arg(1).toUInt(), arg(2).toInt() != 0);
    else if (cmd == "channel")
        setTestChannel(arg(1).toUInt(), arg(2).toUInt(), arg(3).toInt());
    else if (cmd == "release")
        releaseAll();
    else if (cmd == "auto")
    {
        // auto|on/off/next|<bars>|<festa/calmo/mix>|<all or ids>: the lights change look by themselves
        if (arg(1) == "next")
        {
            if (!m_autoOn)
                m_autoTargets.clear();
            autoNext();
            if (m_autoOn && m_autoTimer)
                m_autoTimer->start(autoPeriodMs(io->bpmNumber(), m_autoBars));
        }
        else
            setAuto(arg(1) == "on" || arg(1) == "1", arg(2).toInt(), arg(3), arg(4));
        return stateMessage();
    }
    else if (cmd == "build")
    {
        // build|1 while held (strobe speeds up), build|0 = DROP
        setBuild(arg(1) == "1" || arg(1) == "on");
        return stateMessage();
    }
    else if (cmd == "syncshows" || cmd == "sync")
    {
        // the /player page on the sound PC: the Show follows its music
        if (m_sync == nullptr)
            m_sync = new ShowSync(m_doc);
        return cmd == "syncshows" ? m_sync->showsMessage() : m_sync->handle(args);
    }
    else if (cmd == "scriptdesign")
    {
        // scriptdesign|local/ai|text: a look per scene of the script (or of a
        // short prompt). No text = the script of the Guião tab
        QString text = args.mid(2).join('/');
        if (text.trimmed().isEmpty())
            text = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8())
                       .object().value("text").toString();
        if (text.trimmed().isEmpty())
            return "LIVE|design|" + QString::fromUtf8(QJsonDocument(QJsonObject{
                { "error", QObject::tr("Escreve um prompt ou cola o guião primeiro") } }).toJson(QJsonDocument::Compact));
        if (arg(1) == "ai")
        {
            if (m_designJob == nullptr)
                m_designJob = new ScriptDesignJob();
            QString error;
            QJsonObject result = m_designJob->start(text, &error) ? m_designJob->result()
                                                                 : QJsonObject{ { "error", error }, { "source", "ai" } };
            return "LIVE|design|" + QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
        }
        const QJsonObject result = ScriptLighting::toJson(ScriptLighting::design(text),
                                                          ScriptLighting::isPrompt(text) ? "prompt" : "script");
        return "LIVE|design|" + QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    }
    else if (cmd == "designcapture")
    {
        // designcapture|<cue index>: what the stage shows now becomes that cue
        QJsonObject script = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
        QJsonArray design = script.value("design").toArray();
        const int index = arg(1).toInt();
        if (index < 0 || index >= design.count())
            return QString("LIVE|scripterror");
        QJsonObject sc = design.at(index).toObject();
        const QJsonObject look = captureDesignLook(m_doc, script);
        for (auto it = look.constBegin(); it != look.constEnd(); ++it)
            sc[it.key()] = it.value();
        design[index] = sc;
        script["design"] = design;
        const QString compact = QString::fromUtf8(QJsonDocument(script).toJson(QJsonDocument::Compact));
        m_doc->setExtraData("live.script", compact);
        m_doc->setModified();
        return QString("LIVE|script|%1").arg(compact);
    }
    else if (cmd == "designcreate")
    {
        // designcreate: the scenes of the Guião tab become QLC+ functions
        const QJsonObject saved = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
        int created = 0;
        const quint32 id = createDesignFunctions(m_doc, saved.value("design").toArray(), saved.value("title").toString(),
                                                 &created, saved);
        if (id == Function::invalidId())
            return QString("LIVE|designcreated|error|%1").arg(QObject::tr("Não há cenas para criar (ou não há luzes no projeto)"));
        return QString("LIVE|designcreated|%1|%2").arg(id).arg(created);
    }
    else if (cmd == "designget")
    {
        const QJsonObject result = m_designJob ? m_designJob->result() : QJsonObject();
        return "LIVE|design|" + QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    }
    else if (cmd == "giveback")
    {
        // everything the phone holds goes back to QLC+: lights, effects,
        // executors and the house light
        if (m_emergency)
            handleCommand({ "emergency", "0" });
        handleCommand({ "exrelease" });
        releaseAll();
        return stateMessage();
    }
    else if (cmd == "functions")
        return functionsMessage();
    else if (cmd == "toggle")
    {
        Function *f = m_doc->function(arg(1).toUInt());
        if (f == nullptr)
            return QString();
        if (f->isRunning())
            f->stop(FunctionParent::master());
        else
            f->start(m_doc->masterTimer(), FunctionParent::master());
        return QString("LIVE|function|%1|%2").arg(f->id()).arg(f->isRunning() ? 0 : 1);
    }
    else if (cmd == "flash")
    {
        // like a console flash button: full while held, back when released
        Function *f = m_doc->function(arg(1).toUInt());
        if (f == nullptr)
            return QString();
        if (arg(2).toInt() != 0)
            f->flash(m_doc->masterTimer(), true, false);
        else
            f->unFlash(m_doc->masterTimer());
        return QString();
    }
    else if (cmd == "go")
        return chaserStep(arg(1).toUInt(), true);
    else if (cmd == "back")
        return chaserStep(arg(1).toUInt(), false);
    else if (cmd == "stopAll")
        m_doc->masterTimer()->stopAllFunctions();
    else if (cmd == "fixtures")
        return fixturesMessage();
    else if (cmd == "looks")
        return looksMessage();
    else if (cmd == "cmdline")
    {
        // console command line: the text may contain '|', put it back together
        const LiveCommandLine::Result r = m_cmdline->execute(args.mid(1).join('|'));
        return m_cmdline->resultMessage(r);
    }
    else if (cmd == "cmdsuggest")
        return m_cmdline->suggestMessage(args.mid(1).join('|'));
    else if (cmd == "cmdhelp")
        return QString("LIVE|cmdhelp|") + LiveCommandLine::help().join('|');
    else if (cmd == "fxsync")
    {
        // fxsync|0/1: strobe, breathe, rainbow and police of the Lights tab follow the BPM
        m_fxSync = arg(1) != "0";
        rebuild();
        return stateMessage();
    }
    else if (cmd == "alllevel")
    {
        // "All fixtures" fader: lights every fixture at this level (white
        // where no colour was chosen). 0 gives the levels back to the show.
        const int level = qBound(0, arg(1).toInt(), 255);
        if (level == 0)
        {
            m_levels.clear();
            m_fades.clear();
            m_allLevel = -1;
            rebuild();
        }
        else
        {
            handleCommand({ "fxset", "all", "level", QString::number(level) });
            m_allLevel = level;
        }
        return stateMessage();
    }
    else if (cmd == "emergency")
    {
        // house light: every fixture full white, blackout off, grand master up
        InputOutputMap *io = m_doc->inputOutputMap();
        const bool on = arg(1) != "0";
        if (on && !m_emergency)
        {
            m_preEmergencyGm = io->grandMasterValue();
            m_preEmergencyBlackout = io->blackout();
            io->setBlackout(false);
            io->setGrandMasterValue(255);
        }
        else if (!on && m_emergency)
        {
            io->setGrandMasterValue(m_preEmergencyGm);
            io->setBlackout(m_preEmergencyBlackout);
        }
        m_emergency = on;
        rebuild();
        return stateMessage();
    }
    else if (cmd == "exfader" || cmd == "exflash" || cmd == "exgo")
    {
        // ex...|page:slot|type|ref|value
        const QString key = arg(1);
        const QString type = arg(2);
        if (key.isEmpty() || (type != "function" && type != "memory" && type != "cuelist"))
            return QString();
        Executor &ex = m_executors[key];
        if (ex.type != type || ex.ref != arg(3).toUInt())
        {
            // the slot was assigned something else: let the old one go
            if (ex.type == "function")
                setExecutorLevel(key, ex, 0);
            ex = Executor();
            ex.type = type;
            ex.ref = arg(3).toUInt();
        }
        if (cmd == "exfader")
            setExecutorLevel(key, ex, arg(4).toInt());
        else if (cmd == "exflash")
        {
            ex.flash = arg(4) != "0";
            if (type == "function")
            {
                Function *f = m_doc->function(ex.ref);
                if (f != nullptr)
                {
                    if (ex.flash)
                        f->flash(m_doc->masterTimer(), true, false);
                    else
                        f->unFlash(m_doc->masterTimer());
                }
            }
        }
        else // GO
        {
            if (type == "cuelist")
                handleCommand({ "cuego", QString::number(ex.ref) });
            else
                setExecutorLevel(key, ex, ex.level > 0 ? 0 : 255);
        }
        rebuild();
        return executorStateMessage();
    }
    else if (cmd == "exstate")
        return executorStateMessage();
    else if (cmd == "exrelease")
    {
        for (auto it = m_executors.begin(); it != m_executors.end(); ++it)
        {
            it.value().flash = false;
            setExecutorLevel(it.key(), it.value(), 0);
        }
        m_executors.clear();
        rebuild();
        return executorStateMessage();
    }
    else if (cmd == "fxfade")
    {
        // transition time of the Lights tab, in ms (0 = instant)
        m_fxFadeMs = qBound(0, arg(1).toInt(), 60000);
        return looksMessage();
    }
    else if (cmd == "fxset")
    {
        // fxset|<id,id,...>|color|<rrggbb or off>   or   fxset|<ids>|level|<0-255 or -1>
        // acts on these fixtures only: the DJ selection of other tablets is untouched
        QList<quint32> ids;
        for (const QString &id : arg(1).split(',', Qt::SkipEmptyParts))
        {
            bool ok = false;
            const quint32 fid = id.toUInt(&ok);
            if (ok && m_doc->fixture(fid) != nullptr)
                ids.append(fid);
        }
        if (arg(1) == "all")
            for (const Fixture *fxi : m_doc->fixtures())
                ids.append(fxi->id());

        // a transition starts from what the fixture shows now
        auto startFade = [this](quint32 id)
        {
            if (m_fxFadeMs <= 0)
                return;
            FxLook from;
            from.fromColor = m_colors.value(id);
            from.fromLevel = m_levels.contains(id) ? int(m_levels.value(id)) : -1;
            from.fadeStart = m_fxClock.elapsed();
            from.fadeMs = m_fxFadeMs;
            m_fades[id] = from;
        };

        if (arg(2) == "color")
        {
            const QString hex = arg(3);
            const QColor color(hex.startsWith('#') ? hex : "#" + hex);
            for (quint32 id : ids)
            {
                startFade(id);
                if (color.isValid())
                    m_colors[id] = color;
                else
                    m_colors.remove(id);
            }
        }
        else if (arg(2) == "level")
        {
            const int level = arg(3).toInt();
            for (quint32 id : ids)
            {
                startFade(id);
                if (level < 0)
                    m_levels.remove(id);
                else
                    m_levels[id] = uchar(qBound(0, level, 255));
            }
        }
        else if (arg(2) == "look")
        {
            // fxset|ids|look|<rrggbb or off>|<level or -1>|<effect>|<speed>: a memory, in one go
            const QColor color(arg(3).startsWith('#') ? arg(3) : "#" + arg(3));
            const int level = arg(4).isEmpty() ? -1 : arg(4).toInt();
            const int effect = qBound(0, arg(5).toInt(), int(FxEffectCount) - 1);
            const int speed = arg(6).isEmpty() ? 128 : qBound(0, arg(6).toInt(), 255);
            for (quint32 id : ids)
            {
                startFade(id);
                if (color.isValid())
                    m_colors[id] = color;
                else
                    m_colors.remove(id);
                if (level < 0)
                    m_levels.remove(id);
                else
                    m_levels[id] = uchar(qBound(0, level, 255));
                if (effect == FxNone)
                    m_effects.remove(id);
                else
                    m_effects[id] = qMakePair(effect, speed);
            }
        }
        else if (arg(2) == "effect")
        {
            // fxset|ids|effect|<0 none, 1 strobe, 2 breathe, 3 rainbow, 4 candle, 5 fire, 6 lightning, 7 police>|<speed>
            const int effect = qBound(0, arg(3).toInt(), int(FxEffectCount) - 1);
            const int speed = arg(4).isEmpty() ? 128 : qBound(0, arg(4).toInt(), 255);
            for (quint32 id : ids)
            {
                if (effect == FxNone)
                    m_effects.remove(id);
                else
                    m_effects[id] = qMakePair(effect, speed);
            }
        }
        else if (arg(2) == "release")
        {
            for (quint32 id : ids)
            {
                m_colors.remove(id);
                m_levels.remove(id);
                m_highlight.remove(id);
                m_effects.remove(id);
                m_fades.remove(id);
            }
        }
        rebuild();
        return looksMessage();
    }
    else if (cmd == "fxchannels")
        return fixtureChannelsMessage(arg(1).toUInt());
    else
        return QString();

    return stateMessage();
}

/*********************************************************************
 * Theatre cue stack
 *********************************************************************/

QVector<TheatreCueEngine::Cue> WebAccessLive::loadCues(quint32 fid) const
{
    QVector<TheatreCueEngine::Cue> cues;
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    if (chaser == nullptr)
        return cues;

    const QList<ChaserStep> steps = chaser->steps();
    for (int i = 0; i < steps.count(); i++)
    {
        const ChaserStep &step = steps.at(i);
        TheatreCueEngine::Cue cue;
        TheatreCueEngine::unpackNote(step.note, i, cue);
        cue.fadeInMs = int(qMin(step.fadeIn, uint(INT_MAX)));
        cue.fadeOutMs = int(qMin(step.fadeOut, uint(INT_MAX)));
        cue.followMs = step.hold == Function::infiniteSpeed() ? -1 : int(qMin(step.hold, uint(INT_MAX)));

        // sequences keep values in the step, chasers in a Scene
        QList<SceneValue> values = step.values;
        if (values.isEmpty())
        {
            Scene *scene = qobject_cast<Scene*>(m_doc->function(step.fid));
            if (scene != nullptr)
                values = scene->values();
        }
        for (const SceneValue &sv : values)
            cue.values[qMakePair(sv.fxi, sv.channel)] = sv.value;
        cues.append(cue);
    }
    return cues;
}

QVector<quint32> WebAccessLive::cueFunctions(quint32 fid) const
{
    QVector<quint32> list;
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    if (chaser == nullptr)
        return list;
    for (const ChaserStep &step : chaser->steps())
    {
        Function *f = m_doc->function(step.fid);
        const bool still = !step.values.isEmpty() || f == nullptr || qobject_cast<Scene*>(f) != nullptr;
        list.append(still ? Function::invalidId() : step.fid);
    }
    return list;
}

bool WebAccessLive::currentCueIsFunction() const
{
    const int index = m_cueEngine.currentIndex();
    return index >= 0 && index < m_cueFunctions.count() && m_cueFunctions.at(index) != Function::invalidId();
}

void WebAccessLive::syncCueFunction()
{
    quint32 wanted = Function::invalidId();
    int fadeIn = 0;
    {
        QMutexLocker locker(&m_mutex);
        const int index = m_cueEngine.currentIndex();
        if (index >= 0 && index < m_cueFunctions.count())
            wanted = m_cueFunctions.at(index);
        const QVector<TheatreCueEngine::Cue> cues = m_cueEngine.cues();
        if (index >= 0 && index < cues.count())
            fadeIn = cues.at(index).fadeInMs;
    }
    // the same id but not running: a play created again reused the id of
    // the function it deleted
    if (wanted == m_cueFunctionRunning &&
        (m_doc->function(wanted) == nullptr || m_doc->function(wanted)->isRunning()))
        return;

    if (Function *old = m_doc->function(m_cueFunctionRunning))
        if (old->isRunning())
            old->stop(FunctionParent::master());
    m_cueFunctionRunning = wanted;
    if (Function *f = m_doc->function(wanted))
    {
        // the cue fade is the way into a still look. A chaser or sequence
        // would apply an override fade to every one of its steps and smear
        // an effect (colour jumps turned into a slow rainbow): those start
        // with their own step times
        const bool still = f->type() == Function::SceneType;
        f->start(m_doc->masterTimer(), FunctionParent::master(), 0,
                 still ? uint(qMax(0, fadeIn)) : Function::defaultSpeed());
    }
}

void WebAccessLive::reloadCues()
{
    QVector<TheatreCueEngine::Cue> cues = loadCues(m_cueChaser);
    QVector<quint32> functions = cueFunctions(m_cueChaser);
    QMutexLocker locker(&m_mutex);
    m_cueEngine.setCues(cues);
    m_cueFunctions = functions;
}

int WebAccessLive::cueIndex() const
{
    QMutexLocker locker(&m_mutex);
    return m_cueEngine.currentIndex();
}

int WebAccessLive::recordCue(quint32 fid, const QString &number, const QString &label,
                             int inMs, int outMs, int followMs, const QString &notes,
                             int delayMs)
{
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    if (chaser == nullptr || number.trimmed().isEmpty())
        return -1;

    TheatreCueEngine sheet;
    sheet.setCues(loadCues(fid));

    TheatreCueEngine::Cue cue;
    cue.number = number.trimmed();
    cue.label = label;
    cue.notes = notes;
    cue.fadeInMs = qMax(0, inMs);
    cue.fadeOutMs = qMax(0, outMs);
    cue.followMs = followMs;
    cue.delayMs = qMax(0, delayMs);

    int existing = sheet.indexOf(cue.number);
    int index = existing >= 0 ? existing : sheet.insertIndex(cue.number);

    // tracking: only what differs from the state the previous cue leaves
    TheatreCueEngine::Values before = sheet.trackedState(index - 1);
    // the cue is what the audience sees now, whoever set it (scenes, VC,
    // Simple Desk, Live): with tracking only the differences are kept
    TheatreCueEngine::Values programmer = stageValues();
    TheatreCueEngine::Values changes;
    for (auto it = programmer.cbegin(); it != programmer.cend(); ++it)
    {
        if (!before.contains(it.key()) || before.value(it.key()) != it.value())
            changes[it.key()] = it.value();
    }

    ChaserStep step;
    step.fadeIn = uint(cue.fadeInMs);
    step.fadeOut = uint(cue.fadeOutMs);
    step.hold = followMs < 0 ? Function::infiniteSpeed() : uint(followMs);
    step.duration = step.fadeIn + (followMs < 0 ? 0 : step.hold);
    step.note = TheatreCueEngine::packNote(cue);

    if (existing >= 0)
    {
        // re-record: merge the changes into the cue's scene
        ChaserStep old = chaser->steps().at(existing);
        Scene *scene = qobject_cast<Scene*>(m_doc->function(old.fid));
        if (scene == nullptr)
            return -1;
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            scene->setValue(it.key().first, it.key().second, it.value());
        step.fid = old.fid;
        chaser->replaceStep(step, existing);
    }
    else
    {
        Scene *scene = new Scene(m_doc);
        scene->setName(QString("Cue %1 %2").arg(cue.number, label).trimmed().left(64));
        for (auto it = changes.cbegin(); it != changes.cend(); ++it)
            scene->setValue(it.key().first, it.key().second, it.value());
        if (m_doc->addFunction(scene) == false)
        {
            delete scene;
            return -1;
        }
        step.fid = scene->id();
        chaser->addStep(step, index);
    }

    if (fid == m_cueChaser)
        reloadCues();
    return index;
}

QString WebAccessLive::cuesMessage(quint32 fid) const
{
    QString msg = QString("LIVE|cues|%1").arg(fid);
    for (const TheatreCueEngine::Cue &cue : loadCues(fid))
    {
        msg += QString("|%1|%2|%3|%4|%5|%6|%7")
                .arg(clean(cue.number), clean(cue.label))
                .arg(cue.fadeInMs).arg(cue.fadeOutMs).arg(cue.followMs)
                .arg(clean(cue.notes))
                .arg(cue.delayMs);
    }
    return msg;
}

QString WebAccessLive::cueInfoMessage(quint32 fid, int index) const
{
    // blind preview: the full tracked look of a cue, without playing it
    TheatreCueEngine sheet;
    sheet.setCues(loadCues(fid));
    if (index < 0 || index >= sheet.cues().count())
        return QString();

    const TheatreCueEngine::Values state = sheet.trackedState(index);
    const TheatreCueEngine::Values own = sheet.cues().at(index).values;
    QString msg = QString("LIVE|cueinfo|%1|%2").arg(fid).arg(index);
    for (auto it = state.cbegin(); it != state.cend(); ++it)
    {
        const Fixture *fxi = m_doc->fixture(it.key().first);
        if (fxi == nullptr)
            continue;
        const QLCChannel *ch = fxi->channel(it.key().second);
        msg += QString("|%1|%2|%3|%4")
                .arg(clean(fxi->name()))
                .arg(ch ? clean(ch->name()) : QString::number(it.key().second + 1))
                .arg(it.value())
                .arg(own.contains(it.key()) ? 1 : 0);
    }
    return msg;
}

QString WebAccessLive::cueStateMessage() const
{
    QMutexLocker locker(&m_mutex);
    return QString("LIVE|cuestate|%1|%2|%3|%4|%5|%6|%7|%8|%9")
            .arg(m_cueChaser == Function::invalidId() ? QString("none") : QString::number(m_cueChaser))
            .arg(m_cueEngine.currentIndex())
            .arg(m_cueEngine.progress(m_cueClock.elapsed()))
            .arg(m_cueEngine.isPaused() ? 1 : 0)
            .arg(m_cueEngine.manualMode() ? 1 : 0)
            .arg(m_cueEngine.isManual() ? 1 : 0)
            .arg(m_workLight ? 1 : 0)
            .arg(m_rehOn ? 1 : 0)
            .arg(m_cueEngine.quickFades() ? 1 : 0)
            + QString("|%1|%2|%3").arg(m_intEndMs ? QString::number(intervalLeft()) : QString())
                                   .arg(m_intTotal).arg(m_intLight ? 1 : 0)
            + QString("|%1").arg(m_startGoAt ? QString::number(qMax<qint64>(0, (m_startGoAt - m_cueClock.elapsed() + 999) / 1000))
                                             : QString())
            + QString("|%1").arg(m_preTarget ? 1 : 0);
}

namespace
{
/** "go to cue in N s": empty, invalid or negative = the cue's own fade */
int gotoFadeMs(const QString &text)
{
    bool ok = false;
    const double secs = text.trimmed().replace(',', '.').toDouble(&ok);
    if (!ok || secs < 0 || secs != secs)
        return -1;
    return int(qMin(secs, 600.0) * 1000);
}
}

QString WebAccessLive::cueCommand(const QString &cmd, const QStringList &args)
{
    auto arg = [&args](int i) { return i < args.count() ? args.at(i) : QString(); };
    const quint32 fid = arg(1).toUInt();
    const qint64 now = m_cueClock.elapsed();

    // the operator took over during the "Começar peça" countdown: it must not
    // jump back to cue 1 afterwards
    // the play starts: the pre-show look gives way to the cue
    if (m_preTarget && (cmd == "cuego" || cmd == "cuegoto" || cmd == "cuegotonum"))
        setPreshow(false, QString(), 0, 3000);
    // a GO hands the lights back from a scene pad (like the pre-show): the
    // next cue is what the operator wants to see
    if (!m_pad.isEmpty() && (cmd == "cuego" || cmd == "cuegoto" || cmd == "cuegotonum"))
        padCommand(QStringList() << "pad" << "off" << "2");

    if (m_startGoAt != 0 && (cmd == "cuego" || cmd == "cueback" || cmd == "cuegoto" ||
                             cmd == "cuegotonum" || cmd == "cuerelease"))
    {
        m_startGoAt = 0;
        if (m_startTimer)
            m_startTimer->stop();
    }

    if (cmd == "cuenew")
    {
        // cuenew|<name>: an empty cue list (a Chaser with per step times)
        Chaser *chaser = new Chaser(m_doc);
        QString name = arg(1).trimmed();
        chaser->setName(name.isEmpty() ? QString("Peça") : name.left(64));
        chaser->setFadeInMode(Chaser::PerStep);
        chaser->setFadeOutMode(Chaser::PerStep);
        chaser->setDurationMode(Chaser::PerStep);
        chaser->setRunOrder(Function::SingleShot);
        if (m_doc->addFunction(chaser) == false)
        {
            delete chaser;
            return QString();
        }
        return QString("LIVE|cuelist|%1").arg(chaser->id());
    }
    else if (cmd == "cues")
        return cuesMessage(fid);
    else if (cmd == "cueresume")
        return resumeMessage(fid);
    else if (cmd == "cuestate")
        return cueStateMessage();
    else if (cmd == "cuerelease")
    {
        QSettings().remove("live/resume");   // stopped on purpose: nothing to resume
        {
            QMutexLocker locker(&m_mutex);
            m_cueEngine.release();
            m_dirty = true;   // rebuilds the fader: released channels go back to the show
        }
        syncCueFunction();
    }
    else if (cmd == "cuerecord")
    {
        // cuerecord|fid|number|label|inMs|outMs|followMs|notes
        if (recordCue(fid, arg(2), arg(3), arg(4).toInt(), arg(5).toInt(),
                      arg(6).isEmpty() ? -1 : arg(6).toInt(), arg(7), arg(8).toInt()) < 0)
            return QString("LIVE|cueerror|%1").arg(fid);
        return cuesMessage(fid);
    }
    else if (cmd == "cuehold")
    {
        QMutexLocker locker(&m_mutex);
        if (m_cueEngine.isPaused())
            m_cueEngine.resume(now);
        else
            m_cueEngine.pause(now);
    }
    else if (cmd == "cuemanualmode")
    {
        QMutexLocker locker(&m_mutex);
        m_cueEngine.setManualMode(arg(1).toInt() != 0);
    }
    else if (cmd == "cuemanual")
    {
        QMutexLocker locker(&m_mutex);
        m_cueEngine.setManualLevel(arg(1).toInt(), now);
    }
    else if (cmd == "cueinfo")
        return cueInfoMessage(fid, arg(2).toInt());
    else if (cmd == "cueworklight")
    {
        m_workLight = arg(1).toInt() != 0;
        rebuild();
    }
    else if (cmd == "cueupdate")
    {
        // record the Live programmer into the cue on stage, same times
        int current = cueIndex();
        QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
        if (fid != m_cueChaser || current < 0 || current >= cues.count())
            return QString("LIVE|cueerror|%1").arg(fid);
        const TheatreCueEngine::Cue &c = cues.at(current);
        if (recordCue(fid, c.number, c.label, c.fadeInMs, c.fadeOutMs, c.followMs, c.notes, c.delayMs) < 0)
            return QString("LIVE|cueerror|%1").arg(fid);
        return cuesMessage(fid);
    }
    else if (cmd == "cueedit" || cmd == "cuedelete")
    {
        Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
        int index = arg(2).toInt();
        if (chaser == nullptr || index < 0 || index >= chaser->stepsCount())
            return QString();

        ChaserStep step = chaser->steps().at(index);
        if (cmd == "cuedelete")
        {
            chaser->removeStep(index);
            Scene *scene = qobject_cast<Scene*>(m_doc->function(step.fid));
            bool usedElsewhere = false;
            for (const ChaserStep &other : chaser->steps())
                usedElsewhere |= other.fid == step.fid;
            if (scene && !usedElsewhere && scene->name().startsWith("Cue ") &&
                (!scene->isRunning() || scene->stopAndWait()))
                m_doc->deleteFunction(scene->id());
        }
        else
        {
            // cueedit|fid|index|number|label|inMs|outMs|followMs|notes
            TheatreCueEngine::Cue cue;
            {
                TheatreCueEngine::Cue old;   // the cascade made by the Guião stays
                TheatreCueEngine::unpackNote(step.note, index, old);
                cue.fixtureDelayMs = old.fixtureDelayMs;
            }
            cue.number = arg(3).trimmed().isEmpty() ? QString::number(index + 1) : arg(3).trimmed();
            cue.label = arg(4);
            cue.notes = arg(8);
            cue.delayMs = qMax(0, arg(9).toInt());
            step.fadeIn = uint(qMax(0, arg(5).toInt()));
            step.fadeOut = uint(qMax(0, arg(6).toInt()));
            int follow = arg(7).isEmpty() ? -1 : arg(7).toInt();
            step.hold = follow < 0 ? Function::infiniteSpeed() : uint(follow);
            step.duration = step.fadeIn + (follow < 0 ? 0 : step.hold);
            step.note = TheatreCueEngine::packNote(cue);

            // keep the list sorted when the number changes
            chaser->removeStep(index);
            TheatreCueEngine sheet;
            sheet.setCues(loadCues(fid));
            chaser->addStep(step, sheet.insertIndex(cue.number));
        }
        if (fid == m_cueChaser)
            reloadCues();
        return cuesMessage(fid);
    }
    else
    {
        // playback commands select the cue list they act on
        if (qobject_cast<Chaser*>(m_doc->function(fid)) == nullptr)
            return QString();
        // a play created again (Guião → Criar no QLC+) keeps its cue list id
        // and often the same function ids, with new looks in them: compare
        // what the cues hold, not only which functions they name
        QVector<quint32> functions = cueFunctions(fid);
        QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
        bool changed = fid != m_cueChaser;
        if (!changed)
        {
            QMutexLocker locker(&m_mutex);
            changed = functions != m_cueFunctions || cues != m_cueEngine.cues();
        }
        if (changed)
        {
            // another cue list starts from the top; the same one, created
            // again, stays on its cue and plays that cue's new look
            const bool other = fid != m_cueChaser;
            m_cueChaser = fid;
            {
                QMutexLocker locker(&m_mutex);
                if (other)
                    m_cueEngine.release();
                m_cueEngine.setCues(cues);
                m_cueFunctions = functions;
            }
            syncCueFunction();
        }

        QMutexLocker locker(&m_mutex);
        if (cmd == "cuego")
        {
            // two tablets or a double tap must not skip a cue
            if (now - m_lastGoMs < 400)
                return QString();
            m_lastGoMs = now;
            m_cueEngine.go(now);
        }
        else if (cmd == "cuegotonum")
        {
            int index = m_cueEngine.indexOf(arg(2).trimmed());
            if (index < 0)
                return QString("LIVE|cueerror|%1").arg(fid);
            m_cueEngine.gotoCue(index, now, gotoFadeMs(arg(3)));
        }
        else if (cmd == "cueback")
            m_cueEngine.back(now);
        else if (cmd == "cuegoto")
            m_cueEngine.gotoCue(arg(2).toInt(), now, gotoFadeMs(arg(3)));
        else if (cmd != "cueselect")
            return QString();
        const int at = m_cueEngine.currentIndex();
        locker.unlock();
        syncCueFunction();
        if (cmd != "cueselect")
            rememberCue(fid, at);
    }

    return cueStateMessage();
}

void WebAccessLive::rememberCue(quint32 fid, int index)
{
    // outside the project: still there if QLC+ closes without saving
    const Function *f = m_doc->function(fid);
    QSettings settings;
    if (f == nullptr || index < 0)
    {
        settings.remove("live/resume");
        return;
    }
    QJsonObject o;
    o["list"] = f->name();
    o["index"] = index;
    o["at"] = double(QDateTime::currentMSecsSinceEpoch());
    settings.setValue("live/resume", QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

QString WebAccessLive::resumeMessage(quint32 fid) const
{
    // a cue list opened again after QLC+ closed in the middle of a play
    const Function *f = m_doc->function(fid);
    const QJsonObject o = QJsonDocument::fromJson(QSettings().value("live/resume").toString().toUtf8()).object();
    const qint64 age = QDateTime::currentMSecsSinceEpoch() - qint64(o.value("at").toDouble());
    const int index = o.value("index").toInt(-1);
    const QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
    if (f == nullptr || o.value("list").toString() != f->name() || index < 0 || index >= cues.count() ||
        age < 0 || age > 12LL * 3600 * 1000 || (fid == m_cueChaser && cueIndex() >= 0))
        return QString("LIVE|cueresume|%1|-1").arg(fid);
    return QString("LIVE|cueresume|%1|%2|%3|%4|%5").arg(fid).arg(index)
        .arg(cues.at(index).number, cues.at(index).label).arg(age / 60000);
}

/*********************************************************************
 * Cue sheet (to print)
 *********************************************************************/
namespace
{
QString htmlEsc(const QString &s)
{
    return s.toHtmlEscaped();
}

/** Plain colour name: the sheet must read well printed in black and white */
QString colourName(const QString &hex)
{
    struct Named { const char *hex; const char *name; };
    static const Named names[] = {
        { "ff0000", "vermelho" }, { "ff9900", "laranja" }, { "ffcc00", "âmbar" }, { "ffff00", "amarelo" },
        { "00ff00", "verde" }, { "00ffff", "ciano" }, { "0000ff", "azul" }, { "9900ff", "roxo" },
        { "ff00ff", "magenta" }, { "ffffff", "branco" }, { "ff66aa", "rosa" }, { "000000", "off" } };
    const QColor c(QString("#") + hex);
    if (!c.isValid())
        return QString();
    if (qMax(c.red(), qMax(c.green(), c.blue())) < 20)
        return QString("off");
    int best = 0;
    double bestDist = 1e18;
    for (int i = 0; i < int(sizeof(names) / sizeof(names[0])) - 1; i++)
    {
        // compare the hue mix, not the brightness: a dim red is still red
        const QColor n(QString("#") + names[i].hex);
        const double k = 255.0 / qMax(1, qMax(c.red(), qMax(c.green(), c.blue())));
        const double dr = c.red() * k - n.red(), dg = c.green() * k - n.green(), db = c.blue() * k - n.blue();
        const double d = dr * dr + dg * dg + db * db;
        if (d < bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return QString::fromUtf8(names[best].name);
}

/** The hall-light steps of a cue: the "SALA:" part of its technical notes
 *  ("SOM: pausa · SALA: luz DIREITA 6"), one step per ';', words untouched.
 *  QLC+ does not drive these lights: a reminder for the operator */
QStringList hallSteps(const QString &tech)
{
    QStringList steps;
    for (const QString &part : tech.split(QString::fromUtf8(" · "), Qt::SkipEmptyParts))
    {
        const QString p = part.trimmed();
        if (!p.startsWith("SALA:", Qt::CaseInsensitive))
            continue;
        for (const QString &step : p.mid(5).split(';', Qt::SkipEmptyParts))
            if (!step.trimmed().isEmpty())
                steps << step.trimmed();
    }
    return steps;
}

/** The parts of the notes that have no desk box of their own (VÍDEO, free
 *  text): SALA, SOM and MICRO are shown as steps instead */
QString otherTech(const QString &tech)
{
    QStringList keep;
    for (const QString &part : tech.split(QString::fromUtf8(" · "), Qt::SkipEmptyParts))
    {
        const QString p = part.trimmed();
        if (p.startsWith("SALA:", Qt::CaseInsensitive) || p.startsWith("SOM:", Qt::CaseInsensitive)
            || p.startsWith("MICRO:", Qt::CaseInsensitive))
            continue;
        if (!p.isEmpty())
            keep << p;
    }
    return keep.join(QString::fromUtf8(" · "));
}

/** The sound-desk steps of a cue: "SOM:" parts as written, "MICRO:" parts
 *  marked "micro:", in the order of the notes, one step per ';'.
 *  QLC+ does not play the sound: a reminder for the sound operator */
QStringList soundSteps(const QString &tech)
{
    QStringList steps;
    for (const QString &part : tech.split(QString::fromUtf8(" · "), Qt::SkipEmptyParts))
    {
        const QString p = part.trimmed();
        QString prefix;
        int skip = 0;
        if (p.startsWith("SOM:", Qt::CaseInsensitive))
            skip = 4;
        else if (p.startsWith("MICRO:", Qt::CaseInsensitive))
            { skip = 6; prefix = "micro: "; }
        else
            continue;
        for (const QString &step : p.mid(skip).split(';', Qt::SkipEmptyParts))
            if (!step.trimmed().isEmpty())
                steps << prefix + step.trimmed();
    }
    return steps;
}

QString fxName(int fx)
{
    static const char *names[] = { "", "strobe", "respirar", "arco-íris", "vela", "fogo", "relâmpago",
                                   "polícia", "saltar cores", "onda de cor" };
    return fx > 0 && fx < int(sizeof(names) / sizeof(names[0])) ? QString::fromUtf8(names[fx]) : QString();
}

/** The Guião scenes of @a chaser when the list was made from them, else empty */
QJsonArray designOfList(Doc *doc, const Chaser *chaser, QJsonObject *script = nullptr)
{
    if (chaser == nullptr)
        return QJsonArray();
    const QJsonObject sc = QJsonDocument::fromJson(doc->extraData("live.script").toUtf8()).object();
    QString name = sc.value("title").toString().simplified();
    name.replace('/', '-');
    if (name.isEmpty())
        name = QObject::tr("Peça");
    const QJsonArray design = sc.value("design").toArray();
    if (chaser->name() != QString::fromUtf8("🎬 ") + name || design.count() != chaser->stepsCount())
        return QJsonArray();
    if (script)
        *script = sc;
    return design;
}

QString secsText(double secs)
{
    if (secs <= 0)
        return QString();
    const int s = qRound(secs);
    return s >= 60 ? QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0')) : QString("%1 s").arg(s);
}
}

QString WebAccessLive::cueSheetHtml(Doc *doc, quint32 fid)
{
    Chaser *chaser = qobject_cast<Chaser*>(doc->function(fid));
    const QJsonObject script = QJsonDocument::fromJson(doc->extraData("live.script").toUtf8()).object();
    const QJsonObject reh = QJsonDocument::fromJson(doc->extraData("live.rehearsal").toUtf8()).object()
                                .value(chaser ? chaser->name() : QString()).toObject();
    const QJsonObject rehCues = reh.value("cues").toObject();

    // the Guião of the project, when this list was made from it
    QJsonArray design = script.value("design").toArray();
    QString title = chaser ? chaser->name() : QString::fromUtf8("Folha de cues");
    if (chaser)
    {
        QString name = script.value("title").toString().simplified();
        name.replace('/', '-');
        if (name.isEmpty())
            name = QObject::tr("Peça");
        if (chaser->name() == QString::fromUtf8("🎬 ") + name && design.count() == chaser->stepsCount())
            title = name;
        else
            design = QJsonArray();
    }
    else
        design = QJsonArray();

    // zones: names and lights
    QStringList zoneNames;
    QStringList zoneLights;
    int designZones = 0;
    if (!design.isEmpty())
    {
        QList<Fixture *> all = doc->fixtures();
        std::sort(all.begin(), all.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
        const QList<int> map = designZoneMap(all, script);
        const QJsonArray zones = script.value("zones").toArray();
        designZones = zones.isEmpty() ? 2 : qMin(4, int(zones.count()));
        for (int z = 0; z < designZones; z++)
        {
            const QString n = zones.isEmpty() ? QString() : zones.at(z).toObject().value("name").toString().simplified();
            zoneNames << (n.isEmpty() ? QString("Zona %1").arg(z + 1) : n);
            QStringList lights;
            for (int k = 0; k < all.count(); k++)
                if (map.at(k) == z)
                    lights << all.at(k)->name();
            zoneLights << lights.join(", ");
        }
        QStringList outLights;
        for (int k = 0; k < all.count(); k++)
            if (map.at(k) < 0)
                outLights << all.at(k)->name();
        if (!outLights.isEmpty())
        {
            zoneNames << QString::fromUtf8("Fora da peça");
            zoneLights << outLights.join(", ");
        }
    }

    QString h;
    h += "<!DOCTYPE html><html lang=\"pt\"><head><meta charset=\"utf-8\">"
         "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
    h += "<title>" + htmlEsc(title) + " - folha de cues</title><style>"
         "body{font:13px/1.35 -apple-system,Segoe UI,Roboto,Arial,sans-serif;color:#111;margin:18px;background:#fff}"
         "h1{font-size:20px;margin:0 0 2px}.sub{color:#555;margin-bottom:10px}"
         "table{border-collapse:collapse;width:100%}th,td{border:1px solid #999;padding:4px 6px;vertical-align:top;text-align:left}"
         "th{background:#eee;font-size:11px;text-transform:uppercase}tr{page-break-inside:avoid}"
         "td.n{font-weight:800;font-size:16px;text-align:center;width:34px}"
         "thead th:nth-child(2){width:11%}thead th:nth-child(3){width:20%}"
         "table.desks{table-layout:fixed}table.desks .z{white-space:normal}"
         "table.desks thead th:nth-child(1){width:34px}table.desks thead th:nth-child(2){width:10%}"
         "table.desks thead th:nth-child(3){width:17%}table.desks thead th:nth-child(4){width:12%}"
         "table.desks thead th:nth-child(5){width:6%}table.desks thead th:nth-child(6){width:12%}"
         "table.desks thead th:nth-child(7){width:25%}table.desks thead th:nth-child(8){width:4%}"
         "table.desks thead th:nth-child(9){width:5%}table.desks thead th:nth-child(11){width:24px}"
         ".sw{display:inline-block;width:13px;height:13px;border:1px solid #333;vertical-align:-2px;margin-right:3px;"
         "-webkit-print-color-adjust:exact;print-color-adjust:exact}"
         ".z{white-space:nowrap;display:block}.deixa{font-style:italic}.note{display:block;color:#333}"
         ".tech{font-weight:600}.done{color:#888;text-decoration:line-through}.legend td{border:none;padding:1px 8px 1px 0}"
         ".bar{position:sticky;top:0;background:#fff;padding:6px 0;margin-bottom:8px}"
         ".bar button{font-size:15px;padding:8px 14px}"
         "@media print{.bar{display:none}body{margin:0}@page{size:A4;margin:12mm}}"
         "</style></head><body>";
    h += QString::fromUtf8("<div class=\"bar\"><button onclick=\"print()\">🖨 Imprimir / PDF</button></div>");
    h += "<h1>" + htmlEsc(title) + "</h1>";
    const int count = chaser ? chaser->stepsCount() : 0;
    h += "<div class=\"sub\">" + QString::fromUtf8("Folha de cues · %1 cues · %2").arg(count)
             .arg(QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm"));
    const QJsonArray runs = reh.value("runs").toArray();
    if (!runs.isEmpty())
    {
        const QJsonObject last = runs.last().toObject();
        h += QString::fromUtf8(" · último ensaio: %1 (%2)").arg(secsText(last.value("secs").toDouble()),
                                                                 htmlEsc(last.value("at").toString()));
    }
    h += "</div>";

    if (!zoneNames.isEmpty())
    {
        h += "<table class=\"legend\" style=\"width:auto;margin-bottom:10px\">";
        for (int z = 0; z < zoneNames.count(); z++)
            h += "<tr><td><b>" + htmlEsc(zoneNames.at(z)) + "</b></td><td>" + htmlEsc(zoneLights.at(z)) + "</td></tr>";
        h += "</table>";
    }

    h += design.isEmpty() ? QString("<table>") : QString("<table class=\"desks\">");
    h += QString::fromUtf8("<thead><tr><th>Cue</th><th>Nome</th><th>Deixa (GO quando…)</th>");
    if (!design.isEmpty())
        h += QString::fromUtf8("<th>Cores</th><th>Efeito</th><th>Mesa da sala</th><th>Mesa de som</th>");
    h += QString::fromUtf8("<th>Fade</th><th>Tempo</th><th>Notas</th><th>✓</th></tr></thead><tbody>");

    const QList<ChaserStep> steps = chaser ? chaser->steps() : QList<ChaserStep>();
    for (int i = 0; i < steps.count(); i++)
    {
        TheatreCueEngine::Cue cue;
        TheatreCueEngine::unpackNote(steps.at(i).note, i, cue);
        const QJsonObject sc = design.isEmpty() ? QJsonObject() : design.at(i).toObject();
        const QJsonObject rc = rehCues.value(cue.number).toObject();

        h += "<tr><td class=\"n\">" + htmlEsc(cue.number) + "</td><td><b>" + htmlEsc(cue.label) + "</b></td>";
        const QString deixa = design.isEmpty() ? QString() : sc.value("reason").toString();
        h += "<td class=\"deixa\">" + htmlEsc(deixa) + "</td>";
        if (!design.isEmpty())
        {
            h += "<td>";
            const int zones = qMax(1, designZones);
            for (int z = 0; z < zones; z++)
            {
                QString hex = sc.value(designZoneKeys().at(z)).toString().remove('#');
                if (hex.isEmpty())
                    hex = sc.value("color").toString().remove('#');
                h += "<span class=\"z\"><span class=\"sw\" style=\"background:#" + htmlEsc(hex) + "\"></span>" +
                     htmlEsc(colourName(hex));
                if (zones > 1)
                    h += " <small>(" + htmlEsc(zoneNames.at(z)) + ")</small>";
                h += "</span>";
            }
            const int level = sc.value("level").toInt(255);
            if (level < 250)
                h += QString::fromUtf8("<small>nível %1%</small>").arg(qRound(level * 100.0 / 255));
            h += "</td>";
            const int fx = sc.value("effect").toInt();
            h += "<td>" + fxName(fx) + "</td><td>";
            for (const QString &step : hallSteps(sc.value("tech").toString()))
                h += QString::fromUtf8("<span class=\"z\" style=\"white-space:normal\">☐ ") + htmlEsc(step) + "</span>";
            h += "</td><td>";
            for (const QString &step : soundSteps(sc.value("tech").toString()))
                h += QString::fromUtf8("<span class=\"z\" style=\"white-space:normal\">☐ ") + htmlEsc(step) + "</span>";
            h += "</td>";
        }
        QString fade = steps.at(i).fadeIn > 0 && steps.at(i).fadeIn != Function::infiniteSpeed()
                       ? QString("%1 s").arg(steps.at(i).fadeIn / 1000.0, 0, 'g', 3) : QString("0");
        if (!design.isEmpty() && qAbs(sc.value("cascade").toDouble()) >= 0.05)
            fade += QString::fromUtf8("<br><small>cascata %1 s</small>").arg(sc.value("cascade").toDouble(), 0, 'g', 3);
        if (steps.at(i).hold != Function::infiniteSpeed())
            fade += QString::fromUtf8("<br><small>segue %1 s</small>").arg(steps.at(i).hold / 1000.0, 0, 'g', 3);
        h += "<td>" + fade + "</td>";
        QString t = secsText(rc.value("last").toDouble());
        if (rc.value("n").toInt() > 1)
            t += QString::fromUtf8("<br><small>média %1</small>").arg(secsText(rc.value("avg").toDouble()));
        h += "<td>" + t + "</td><td>";
        if (!cue.notes.isEmpty() && cue.notes != deixa)
            h += "<span class=\"note\">" + htmlEsc(cue.notes) + "</span>";
        if (!design.isEmpty() && !otherTech(sc.value("tech").toString()).isEmpty())
            h += QString::fromUtf8("<span class=\"note tech\">🔧 ") + htmlEsc(otherTech(sc.value("tech").toString())) + "</span>";
        for (const QJsonValue &n : rc.value("notes").toArray())
        {
            const QJsonObject o = n.toObject();
            h += QString("<span class=\"note%1\">") .arg(o.value("done").toBool() ? " done" : "") +
                 QString::fromUtf8("📝 ") + htmlEsc(o.value("t").toString()) + "</span>";
        }
        h += "</td><td style=\"width:22px\"></td></tr>";
    }
    if (steps.isEmpty())
        h += QString::fromUtf8("<tr><td colspan=\"9\">Sem cues.</td></tr>");
    h += "</tbody></table></body></html>";
    return h;
}

/*********************************************************************
 * Rehearsal mode
 *********************************************************************/
QJsonObject WebAccessLive::rehearsalData() const
{
    return QJsonDocument::fromJson(m_doc->extraData("live.rehearsal").toUtf8()).object();
}

void WebAccessLive::setRehearsalData(const QJsonObject &data)
{
    m_doc->setExtraData("live.rehearsal", data.isEmpty() ? QString()
                        : QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
}

void WebAccessLive::trackRehearsal()
{
    trackShow();
    if (!m_rehOn)
        return;
    int index;
    qint64 start;
    quint32 list;
    {
        QMutexLocker locker(&m_mutex);
        index = m_cueEngine.currentIndex();
        start = m_cueEngine.currentStartMs();
        list = m_cueChaser;
    }
    if (list != m_rehList)
    {
        // another list started now: its cue is timed from here
        m_rehList = list;
        m_rehIndex = index;
        m_rehCueStart = index >= 0 ? start : -1;
        return;
    }
    if (index == m_rehIndex)
        return;

    // only a normal GO (or a follow) to the next cue counts: a jump or a
    // BACK while rehearsing is not the real length of the cue
    const Function *f = m_doc->function(list);
    if (f != nullptr && m_rehIndex >= 0 && index == m_rehIndex + 1 && m_rehCueStart >= 0 &&
        start - m_rehCueStart >= 500)
    {
        const QVector<TheatreCueEngine::Cue> cues = loadCues(list);
        if (m_rehIndex < cues.count())
        {
            const double secs = qRound((start - m_rehCueStart) / 100.0) / 10.0;
            QJsonObject data = rehearsalData();
            QJsonObject l = data.value(f->name()).toObject();
            QJsonObject cs = l.value("cues").toObject();
            QJsonObject c = cs.value(cues.at(m_rehIndex).number).toObject();
            const int n = qMin(c.value("n").toInt(), 19);
            c["label"] = cues.at(m_rehIndex).label;
            c["last"] = secs;
            c["avg"] = qRound((c.value("avg").toDouble() * n + secs) / (n + 1) * 10) / 10.0;
            c["n"] = n + 1;
            cs[cues.at(m_rehIndex).number] = c;
            l["cues"] = cs;
            data[f->name()] = l;
            setRehearsalData(data);
            m_rehAdvanced++;
        }
    }
    m_rehIndex = index;
    m_rehCueStart = index >= 0 ? start : -1;
}

QString WebAccessLive::rehearsalMessage(quint32 fid)
{
    trackRehearsal();
    const Function *f = m_doc->function(fid);
    QJsonObject o;
    o["on"] = m_rehOn;
    {
        QMutexLocker locker(&m_mutex);
        o["quick"] = m_cueEngine.quickFades();
    }
    o["list"] = double(fid);
    o["run"] = m_rehOn ? qRound((m_cueClock.elapsed() - m_rehRunStart) / 1000.0) : 0;
    o["advanced"] = m_rehAdvanced;
    o["data"] = f ? rehearsalData().value(f->name()).toObject() : QJsonObject();
    return QString("LIVE|rehearsal|") + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString WebAccessLive::rehearsalCommand(const QStringList &args)
{
    // rehearsal|on|fid  off|fid  quick|fid|0/1  note|fid|index|text
    // done|fid|number|i|0/1  del|fid|number|i  clear|fid  get|fid
    auto arg = [&args](int i) { return i < args.count() ? args.at(i) : QString(); };
    const QString sub = arg(1);
    const quint32 fid = arg(2).toUInt();
    const Function *f = m_doc->function(fid);
    trackRehearsal();

    if (sub == "on")
    {
        if (!m_rehOn)
        {
            m_rehOn = true;
            m_rehRunStart = m_cueClock.elapsed();
            m_rehAdvanced = 0;
            QMutexLocker locker(&m_mutex);
            m_rehList = m_cueChaser;
            m_rehIndex = m_cueEngine.currentIndex();
            m_rehCueStart = -1;   // the cue on stage now started before: not timed
        }
    }
    else if (sub == "off")
    {
        if (m_rehOn && m_rehAdvanced > 0 && f != nullptr)
        {
            QJsonObject data = rehearsalData();
            QJsonObject l = data.value(f->name()).toObject();
            QJsonArray runs = l.value("runs").toArray();
            QJsonObject run;
            run["at"] = QDateTime::currentDateTime().toString("dd/MM HH:mm");
            run["secs"] = qRound((m_cueClock.elapsed() - m_rehRunStart) / 1000.0);
            run["cues"] = m_rehAdvanced;
            runs.append(run);
            while (runs.count() > 10)
                runs.removeFirst();
            l["runs"] = runs;
            data[f->name()] = l;
            setRehearsalData(data);
        }
        m_rehOn = false;
        QMutexLocker locker(&m_mutex);
        m_cueEngine.setQuickFades(false);   // the show always has its fades
    }
    else if (sub == "quick")
    {
        QMutexLocker locker(&m_mutex);
        m_cueEngine.setQuickFades(m_rehOn && arg(3).toInt() != 0);
    }
    else if (sub == "note" && f != nullptr)
    {
        int index = arg(3).toInt();
        if (index < 0)
        {
            QMutexLocker locker(&m_mutex);
            index = m_cueChaser == fid ? m_cueEngine.currentIndex() : -1;
        }
        const QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
        const QString text = args.mid(4).join("|").simplified().left(200);
        if (index >= 0 && index < cues.count() && !text.isEmpty())
        {
            QJsonObject data = rehearsalData();
            QJsonObject l = data.value(f->name()).toObject();
            QJsonObject cs = l.value("cues").toObject();
            QJsonObject c = cs.value(cues.at(index).number).toObject();
            c["label"] = cues.at(index).label;
            QJsonArray notes = c.value("notes").toArray();
            QJsonObject n;
            n["t"] = text;
            n["at"] = QDateTime::currentDateTime().toString("dd/MM HH:mm");
            n["done"] = false;
            notes.append(n);
            c["notes"] = notes;
            cs[cues.at(index).number] = c;
            l["cues"] = cs;
            data[f->name()] = l;
            setRehearsalData(data);
        }
    }
    else if ((sub == "done" || sub == "del") && f != nullptr)
    {
        QJsonObject data = rehearsalData();
        QJsonObject l = data.value(f->name()).toObject();
        QJsonObject cs = l.value("cues").toObject();
        QJsonObject c = cs.value(arg(3)).toObject();
        QJsonArray notes = c.value("notes").toArray();
        const int i = arg(4).toInt();
        if (i >= 0 && i < notes.count())
        {
            if (sub == "del")
                notes.removeAt(i);
            else
            {
                QJsonObject n = notes.at(i).toObject();
                n["done"] = arg(5).toInt() != 0;
                notes[i] = n;
            }
            c["notes"] = notes;
            cs[arg(3)] = c;
            l["cues"] = cs;
            data[f->name()] = l;
            setRehearsalData(data);
        }
    }
    else if (sub == "clear" && f != nullptr)
    {
        QJsonObject data = rehearsalData();
        data.remove(f->name());
        setRehearsalData(data);
    }
    return rehearsalMessage(fid);
}

/*********************************************************************
 * Stage preview (now / next) and pre-show check
 *********************************************************************/
QString WebAccessLive::cuePreviewMessage(quint32 fid)
{
    QList<Fixture *> fixtures = m_doc->fixtures();
    std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });

    // what the lights really show: in a blackout the interface gets black,
    // so the preview is black too (not the frame behind the blackout)
    const bool blackout = m_doc->inputOutputMap()->blackout();
    QList<QByteArray> output;
    for (Universe *u : m_doc->inputOutputMap()->claimUniverses())
        output << (blackout ? QByteArray(u->lastOutputValues().size(), char(0)) : u->lastOutputValues());
    m_doc->inputOutputMap()->releaseUniverses(false);

    int current = -1;
    {
        QMutexLocker locker(&m_mutex);
        if (m_cueChaser == fid)
            current = m_cueEngine.currentIndex();
    }
    const QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
    const int next = current + 1;
    const Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    QJsonObject script;
    const QJsonArray design = designOfList(m_doc, chaser, &script);

    // the next look: the Guião colours of its zones, or the cue values on
    // top of what is on stage now (cues only carry what they change)
    QList<QByteArray> nextOut = output;
    QList<int> zoneMap;
    QJsonObject nextScene;
    if (next < cues.count())
    {
        if (!design.isEmpty())
        {
            nextScene = design.at(next).toObject();
            zoneMap = designZoneMap(fixtures, script);
        }
        else
        {
            for (auto it = cues.at(next).values.cbegin(); it != cues.at(next).values.cend(); ++it)
            {
                const Fixture *fxi = m_doc->fixture(it.key().first);
                if (fxi == nullptr || int(fxi->universe()) >= nextOut.count())
                    continue;
                const int addr = int(fxi->address() + it.key().second);
                QByteArray &u = nextOut[int(fxi->universe())];
                if (addr < u.size())
                    u[addr] = char(it.value());
            }
        }
    }

    QJsonArray lights;
    for (int k = 0; k < fixtures.count(); k++)
    {
        const Fixture *fxi = fixtures.at(k);
        if (int(fxi->universe()) >= output.count())
            continue;
        double nowB = 0, nextB = 0;
        const QColor now = fixtureOutputColor(fxi, output.at(int(fxi->universe())), &nowB);
        QColor nx(0, 0, 0);
        if (next < cues.count())
        {
            if (!nextScene.isEmpty())
            {
                const int z = zoneMap.value(k, -1);
                if (z < 0)
                {
                    nx = now;   // out of the play: the cue list does not touch it
                    nextB = nowB;
                }
                else
                {
                    QString hex = nextScene.value(designZoneKeys().at(qMin(z, 3))).toString();
                    if (hex.isEmpty())
                        hex = nextScene.value("color").toString();
                    nx = QColor(QString("#") + hex.remove('#'));
                    const double v = qMax(nx.redF(), qMax(nx.greenF(), nx.blueF()));
                    nextB = nx.isValid() ? v * nextScene.value("level").toInt(255) / 255.0 : 0;
                    if (!nx.isValid() || v <= 0.004)
                        nx = QColor(0, 0, 0);
                    else
                        nx = QColor::fromRgbF(nx.redF() / v, nx.greenF() / v, nx.blueF() / v);
                }
            }
            else
                nx = fixtureOutputColor(fxi, nextOut.at(int(fxi->universe())), &nextB);
        }
        lights.append(QJsonObject{ { "id", int(fxi->id()) }, { "name", fxi->name() },
                                   { "now", now.name() }, { "nowB", qRound(nowB * 100) / 100.0 },
                                   { "next", nx.name() }, { "nextB", qRound(nextB * 100) / 100.0 } });
    }

    QJsonObject o{ { "list", double(fid) }, { "index", current }, { "count", int(cues.count()) }, { "lights", lights } };
    if (blackout)
        o["blackout"] = true;
    if (next < cues.count())
    {
        o["nextNumber"] = cues.at(next).number;
        o["nextLabel"] = cues.at(next).label;
        o["nextCue"] = design.isEmpty() ? cues.at(next).notes : nextScene.value("reason").toString();
        o["nextFx"] = fxName(nextScene.value("effect").toInt());
        o["nextTech"] = nextScene.value("tech").toString();
        o["nextHall"] = QJsonArray::fromStringList(hallSteps(o["nextTech"].toString()));
        o["nextSound"] = QJsonArray::fromStringList(soundSteps(o["nextTech"].toString()));
        o["nextFade"] = cues.at(next).fadeInMs;
    }
    if (current >= 0 && current < cues.count() && !design.isEmpty())
    {
        o["nowFx"] = fxName(design.at(current).toObject().value("effect").toInt());
        o["nowHall"] = QJsonArray::fromStringList(hallSteps(design.at(current).toObject().value("tech").toString()));
        o["nowSound"] = QJsonArray::fromStringList(soundSteps(design.at(current).toObject().value("tech").toString()));
    }
    return "LIVE|cuepreview|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

QString WebAccessLive::showCheckMessage(quint32 fid)
{
    QJsonArray items;
    auto add = [&items](const QString &level, const QString &cue, const QString &text)
    {
        items.append(QJsonObject{ { "level", level }, { "cue", cue }, { "text", text } });
    };

    // the rig: outputs, addresses, blackout, grand master
    const QJsonObject diag = QJsonDocument::fromJson(diagnosticsMessage().mid(10).toUtf8()).object();
    for (const QJsonValue &p : diag.value("problems").toArray())
        add(p.toObject().value("level").toString(), QString(), p.toObject().value("text").toString());

    const Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(fid));
    if (chaser == nullptr)
    {
        add("error", QString(), QString::fromUtf8("Escolhe uma cue list."));
        return "LIVE|showcheck|" + QString::fromUtf8(QJsonDocument(items).toJson(QJsonDocument::Compact));
    }
    const QVector<TheatreCueEngine::Cue> cues = loadCues(fid);
    if (cues.isEmpty())
        add("error", QString(), QString::fromUtf8("A cue list não tem cues."));

    QJsonObject script;
    const QJsonArray design = designOfList(m_doc, chaser, &script);
    {
        // the Guião changed after the last "Criar no QLC+"?
        const QJsonObject saved = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
        QString name = saved.value("title").toString().simplified();
        name.replace('/', '-');
        if (chaser->name() == QString::fromUtf8("🎬 ") + (name.isEmpty() ? QObject::tr("Peça") : name))
        {
            const QJsonArray sd = saved.value("design").toArray();
            bool differs = sd.count() != cues.count();
            for (int i = 0; !differs && i < sd.count(); i++)
            {
                QString t = sd.at(i).toObject().value("title").toString().simplified();
                t.remove(QRegularExpression(QString::fromUtf8("^\\d+\\s*[·.:-](?![ºª])\\s*")));
                differs = !t.left(40).startsWith(cues.at(i).label.left(20));
            }
            if (differs)
                add("warning", QString(), QString::fromUtf8("O Guião mudou depois do último «Criar no QLC+»: "
                                                            "carrega em Criar no QLC+ para as cues ficarem iguais ao guião."));
        }
    }

    QSet<QString> numbers;
    const QList<ChaserStep> steps = chaser->steps();
    for (int i = 0; i < cues.count(); i++)
    {
        const TheatreCueEngine::Cue &c = cues.at(i);
        const QString n = c.number;
        if (numbers.contains(n))
            add("error", n, QString::fromUtf8("Número de cue repetido: o «IR para» pode ir para a cue errada."));
        numbers.insert(n);

        const Function *f = i < steps.count() ? m_doc->function(steps.at(i).fid) : nullptr;
        const bool plainScene = f == nullptr || f->type() == Function::SceneType;
        if (c.values.isEmpty() && plainScene)
            add("warning", n, QString::fromUtf8("Cue vazia: o GO não muda nenhuma luz."));
        else if (i > 0 && plainScene && c.values == cues.at(i - 1).values &&
                 (design.isEmpty() || design.at(i).toObject().value("effect").toInt() ==
                                      design.at(i - 1).toObject().value("effect").toInt()))
            add("info", n, QString::fromUtf8("Igual à cue anterior: no GO as luzes não mudam (se é para marcar o sítio, ok)."));
        if (c.fadeInMs > 15000)
            add("info", n, QString::fromUtf8("Fade muito longo (%1 s).").arg(c.fadeInMs / 1000.0, 0, 'g', 3));
        if (c.followMs >= 0 && i == cues.count() - 1)
            add("info", n, QString::fromUtf8("A última cue tem follow, mas não há cue a seguir."));
        if (!design.isEmpty() && design.at(i).toObject().value("reason").toString().trimmed().isEmpty())
            add("warning", n, QString::fromUtf8("Sem deixa: escreve quando é o GO."));
        if (!design.isEmpty())
        {
            const QJsonObject sc = design.at(i).toObject();
            if (sc.value("effect").toInt() == 1 && sc.value("speed").toDouble() > 8)
                add("warning", n, QString::fromUtf8("Strobe rápido: avisa o público (fotossensibilidade)."));
        }
    }

    // the hall faders (outside QLC+): how many cues ask for them, labels still unknown
    if (!design.isEmpty())
    {
        int hallCues = 0, soundCues = 0;
        for (const QJsonValue &v : design)
        {
            if (!hallSteps(v.toObject().value("tech").toString()).isEmpty())
                hallCues++;
            if (!soundSteps(v.toObject().value("tech").toString()).isEmpty())
                soundCues++;
        }
        // a cue that asks for the hall lights keeps the DMX lights black: two kinds
        // of light at once confuse the operator and the stage
        for (int i = 0; i < design.count(); i++)
        {
            const QJsonObject sc = design.at(i).toObject();
            if (hallSteps(sc.value("tech").toString()).isEmpty())
                continue;
            const bool black = sc.value("level").toInt(255) == 0
                               || (sc.value("color").toString().remove('#') == "000000"
                                   && (sc.value("alt").toString().isEmpty() || sc.value("alt").toString().remove('#') == "000000"));
            if (!black)
                add("warning", QString::number(i + 1), QString::fromUtf8("Cue %1 tem indicações para a mesa da sala mas os focos DMX estão acesos: põe a cena em preto para não misturar as luzes.").arg(i + 1));
        }
        if (soundCues > 0)
            add("info", QString(), QString::fromUtf8("%1 cues têm indicações para a mesa de som (SOM/MICRO): aparecem no modo espetáculo e no /deixas com ✓.").arg(soundCues));
        if (hallCues > 0)
            add("info", QString(), QString::fromUtf8("%1 cues pedem para mexer na mesa da sala (luzes analógicas): aparecem no modo espetáculo com ✓.").arg(hallCues));
        for (const QJsonValue &v : script.value("hallDesk").toArray())
        {
            const QJsonObject o = v.toObject();
            if (o.value("label").toString().trimmed().isEmpty() || o.value("label").toString().contains('?'))
                add("warning", QString(), QString::fromUtf8("Mesa da sala: «%1» ainda não tem número/fader (está «?»).")
                                              .arg(o.value("name").toString()));
        }
    }

    // rehearsal notes still open
    const QJsonObject reh = rehearsalData().value(chaser->name()).toObject().value("cues").toObject();
    for (auto it = reh.constBegin(); it != reh.constEnd(); ++it)
        for (const QJsonValue &nv : it.value().toObject().value("notes").toArray())
            if (!nv.toObject().value("done").toBool())
                add("warning", it.key(), QString::fromUtf8("Nota de ensaio por resolver: «%1»").arg(nv.toObject().value("t").toString()));

    if (m_doc->isModified())
        add("warning", QString(), QString::fromUtf8("O projeto tem alterações por gravar: grava no QLC+ (Ctrl+S) antes da peça."));

    if (items.isEmpty())
        add("ok", QString(), QString::fromUtf8("Tudo certo. Bom espetáculo!"));
    return "LIVE|showcheck|" + QString::fromUtf8(QJsonDocument(items).toJson(QJsonDocument::Compact));
}

/*********************************************************************
 * Show log
 *********************************************************************/
namespace
{
QString mmssText(double secs)
{
    const bool neg = secs < 0;
    const int s = qRound(qAbs(secs));
    QString t = s >= 3600 ? QString("%1:%2:%3").arg(s / 3600).arg((s / 60) % 60, 2, 10, QChar('0')).arg(s % 60, 2, 10, QChar('0'))
                          : QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
    return neg ? "-" + t : t;
}

/** "Ato I – Sala da festa" → "Ato I" (the act a cue belongs to) */
QString actOf(const QString &label)
{
    static const QRegularExpression act(QString::fromUtf8("^((?:Ato|Acto|Cena|Parte|Quadro|Prólogo|Epílogo|Intervalo)\\b[^–—:-]*)"),
                                        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = act.match(label.trimmed());
    return m.hasMatch() ? m.captured(1).trimmed() : QString();
}
}

void WebAccessLive::trackShow()
{
    int index;
    qint64 start;
    quint32 list;
    {
        QMutexLocker locker(&m_mutex);
        index = m_cueEngine.currentIndex();
        start = m_cueEngine.currentStartMs();
        list = m_cueChaser;
    }

    auto save = [this]()
    {
        const Function *f = m_doc->function(m_showList);
        if (f == nullptr || m_show.isEmpty())
            return;
        QJsonObject data = QJsonDocument::fromJson(m_doc->extraData("live.showlog").toUtf8()).object();
        QJsonArray shows = data.value(f->name()).toArray();
        if (m_showSlot < 0 || m_showSlot >= shows.count())
        {
            shows.append(m_show);
            m_showSlot = shows.count() - 1;
        }
        else
            shows[m_showSlot] = m_show;
        while (shows.count() > 10)
        {
            shows.removeFirst();
            m_showSlot--;
        }
        data[f->name()] = shows;
        m_doc->setExtraData("live.showlog", QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
    };
    auto finish = [this, &save]()
    {
        if (m_show.isEmpty())
            return;
        m_show["secs"] = qRound((m_cueClock.elapsed() - m_showStartMs) / 100.0) / 10.0;
        m_show["done"] = true;
        if (m_show.value("events").toArray().count() < 2)
        {
            // a single GO is a test, not a performance: forget it
            const Function *f = m_doc->function(m_showList);
            if (f != nullptr && m_showSlot >= 0)
            {
                QJsonObject data = QJsonDocument::fromJson(m_doc->extraData("live.showlog").toUtf8()).object();
                QJsonArray shows = data.value(f->name()).toArray();
                if (m_showSlot < shows.count())
                    shows.removeAt(m_showSlot);
                if (shows.isEmpty())
                    data.remove(f->name());
                else
                    data[f->name()] = shows;
                m_doc->setExtraData("live.showlog", data.isEmpty() ? QString()
                                    : QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
            }
        }
        else
            save();
        m_show = QJsonObject();
        m_showSlot = -1;
        m_showStartMs = -1;
    };

    if (list != m_showList)
    {
        finish();
        m_showList = list;
        m_showIndex = -1;
    }
    if (index == m_showIndex)
        return;
    if (index < 0)
    {
        finish();
        m_showIndex = -1;
        return;
    }

    const QVector<TheatreCueEngine::Cue> cues = loadCues(list);
    if (index >= cues.count())
        return;
    if (m_show.isEmpty())
    {
        m_showStartMs = start;
        m_show = QJsonObject{ { "start", QDateTime::currentDateTime().toString("dd/MM/yyyy HH:mm") },
                              { "rehearsal", m_rehOn }, { "secs", 0 }, { "events", QJsonArray() } };
        m_showSlot = -1;
    }
    const QString how = m_showIndex < 0 || index == m_showIndex + 1 ? "go"
                        : index == m_showIndex - 1 ? "back" : "jump";
    const double at = qRound(qMax<qint64>(0, start - m_showStartMs) / 100.0) / 10.0;
    QJsonArray events = m_show.value("events").toArray();
    events.append(QJsonObject{ { "n", cues.at(index).number }, { "label", cues.at(index).label },
                               { "at", at }, { "how", how } });
    m_show["events"] = events;
    m_show["secs"] = at;
    if (m_rehOn)
        m_show["rehearsal"] = true;
    m_showIndex = index;
    save();
}

QString WebAccessLive::showLogMessage(quint32 fid)
{
    trackShow();
    const Function *f = m_doc->function(fid);
    QJsonArray list;
    if (f != nullptr)
    {
        const QJsonArray shows = QJsonDocument::fromJson(m_doc->extraData("live.showlog").toUtf8()).object()
                                     .value(f->name()).toArray();
        for (int k = 0; k < shows.count(); k++)
        {
            const QJsonObject s = shows.at(k).toObject();
            int gos = 0, backs = 0, jumps = 0;
            double pause = 0;
            for (const QJsonValue &v : s.value("events").toArray())
            {
                const QJsonObject e = v.toObject();
                if (e.contains("interval"))
                    pause += e.value("interval").toDouble();
                else if (e.value("how").toString() == "go")
                    gos++;
                else if (e.value("how").toString() == "back")
                    backs++;
                else
                    jumps++;
            }
            const bool live = (k == m_showSlot && m_showList == fid && !m_show.isEmpty());
            list.append(QJsonObject{ { "k", k }, { "start", s.value("start") }, { "rehearsal", s.value("rehearsal") },
                                     { "secs", live ? (m_cueClock.elapsed() - m_showStartMs) / 1000.0 : s.value("secs").toDouble() },
                                     { "gos", gos }, { "backs", backs }, { "jumps", jumps }, { "interval", pause },
                                     { "live", live } });
        }
    }
    return QString("LIVE|showlog|%1|").arg(fid) + QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

QString WebAccessLive::showLogHtml(Doc *doc, quint32 fid, int which)
{
    const Function *f = doc->function(fid);
    const QJsonArray shows = f ? QJsonDocument::fromJson(doc->extraData("live.showlog").toUtf8()).object()
                                     .value(f->name()).toArray() : QJsonArray();
    const QJsonObject reh = f ? QJsonDocument::fromJson(doc->extraData("live.rehearsal").toUtf8()).object()
                                    .value(f->name()).toObject().value("cues").toObject() : QJsonObject();
    if (which < 0 || which >= shows.count())
        which = shows.count() - 1;
    const QJsonObject show = which >= 0 ? shows.at(which).toObject() : QJsonObject();
    QString title = f ? f->name() : QString::fromUtf8("Registo");
    title.remove(QString::fromUtf8("🎬 "));

    QString h = "<!DOCTYPE html><html lang=\"pt\"><head><meta charset=\"utf-8\">"
                "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
    h += "<title>" + title.toHtmlEscaped() + " - registo</title><style>"
         "body{font:13px/1.35 -apple-system,Segoe UI,Roboto,Arial,sans-serif;color:#111;margin:18px;background:#fff}"
         "h1{font-size:20px;margin:0 0 2px}h2{font-size:15px;margin:16px 0 6px}.sub{color:#555;margin-bottom:10px}"
         ".kpi{display:flex;flex-wrap:wrap;gap:8px;margin:10px 0}.kpi div{border:1px solid #bbb;border-radius:8px;padding:6px 10px;min-width:90px}"
         ".kpi b{display:block;font-size:18px}"
         "table{border-collapse:collapse;width:100%}th,td{border:1px solid #aaa;padding:3px 6px;text-align:left;vertical-align:top}"
         "th{background:#eee;font-size:11px;text-transform:uppercase}tr{page-break-inside:avoid}td.r{text-align:right;font-variant-numeric:tabular-nums}"
         ".slow{background:#ffe3e0}.fast{background:#e2f3ff}.int td{background:#fff6d6;font-style:italic}.back{color:#a33}"
         ".bar button{font-size:15px;padding:8px 14px}.bar{margin-bottom:8px}@media print{.bar{display:none}body{margin:0}@page{size:A4;margin:12mm}}"
         "</style></head><body>";
    h += QString::fromUtf8("<div class=\"bar\"><button onclick=\"print()\">🖨 Imprimir / PDF</button></div>");
    h += "<h1>" + title.toHtmlEscaped() + "</h1>";
    if (show.isEmpty())
    {
        h += QString::fromUtf8("<p>Ainda não há registos: dá GO na peça e o registo começa sozinho.</p></body></html>");
        return h;
    }
    const bool isReh = show.value("rehearsal").toBool();
    h += "<div class=\"sub\">" + QString::fromUtf8(isReh ? "Registo de ensaio" : "Registo do espetáculo") +
         " · " + show.value("start").toString().toHtmlEscaped() +
         (show.value("done").toBool() ? QString() : QString::fromUtf8(" · <b>a decorrer</b>")) + "</div>";

    // durations: each cue lasts until the next cue, intervals apart
    const QJsonArray events = show.value("events").toArray();
    const double total = show.value("secs").toDouble();
    struct Row { QJsonObject e; double dur; };
    QList<Row> rows;
    double pause = 0;
    int gos = 0, backs = 0, jumps = 0;
    for (int i = 0; i < events.count(); i++)
    {
        const QJsonObject e = events.at(i).toObject();
        if (e.contains("interval"))
        {
            pause += e.value("interval").toDouble();
            rows.append({ e, e.value("interval").toDouble() });
            continue;
        }
        double next = total;
        double inside = 0;
        for (int j = i + 1; j < events.count(); j++)
        {
            const QJsonObject o = events.at(j).toObject();
            if (o.contains("interval"))
            {
                inside += o.value("interval").toDouble();
                continue;
            }
            next = o.value("at").toDouble();
            break;
        }
        rows.append({ e, qMax(0.0, next - e.value("at").toDouble() - inside) });
        const QString how = e.value("how").toString();
        (how == "go" ? gos : how == "back" ? backs : jumps)++;
    }

    h += "<div class=\"kpi\">";
    h += QString::fromUtf8("<div>Duração total<b>%1</b></div>").arg(mmssText(total));
    if (pause > 0)
        h += QString::fromUtf8("<div>Sem intervalo<b>%1</b></div><div>Intervalo<b>%2</b></div>").arg(mmssText(total - pause), mmssText(pause));
    h += QString::fromUtf8("<div>GOs<b>%1</b></div>").arg(gos);
    if (backs)
        h += QString::fromUtf8("<div>BACKs<b>%1</b></div>").arg(backs);
    if (jumps)
        h += QString::fromUtf8("<div>Saltos<b>%1</b></div>").arg(jumps);
    h += "</div>";

    // per act
    QStringList acts;
    QMap<QString, double> actSecs;
    QString act;
    for (const Row &r : std::as_const(rows))
    {
        if (r.e.contains("interval"))
            continue;
        const QString a = actOf(r.e.value("label").toString());
        if (!a.isEmpty())
            act = a;
        const QString key = act.isEmpty() ? QString::fromUtf8("Início") : act;
        if (!acts.contains(key))
            acts << key;
        actSecs[key] += r.dur;
    }
    if (acts.count() > 1)
    {
        h += QString::fromUtf8("<h2>Por ato</h2><table style=\"width:auto\"><tr><th>Ato</th><th>Duração</th></tr>");
        for (const QString &a : std::as_const(acts))
            h += "<tr><td>" + a.toHtmlEscaped() + "</td><td class=\"r\">" + mmssText(actSecs.value(a)) + "</td></tr>";
        h += "</table>";
    }

    h += QString::fromUtf8("<h2>Cue a cue</h2><table><thead><tr><th>Cue</th><th>Nome</th><th>Às</th><th>Durou</th>"
                           "<th>Ensaio (média)</th><th>Diferença</th></tr></thead><tbody>");
    for (const Row &r : std::as_const(rows))
    {
        if (r.e.contains("interval"))
        {
            h += QString::fromUtf8("<tr class=\"int\"><td></td><td>⏸ Intervalo (previsto %1)</td><td class=\"r\">%2</td><td class=\"r\">%3</td><td></td><td></td></tr>")
                     .arg(mmssText(r.e.value("planned").toDouble()), mmssText(r.e.value("at").toDouble()), mmssText(r.dur));
            continue;
        }
        const QString n = r.e.value("n").toString();
        const double avg = reh.value(n).toObject().value("avg").toDouble();
        QString cls, diff;
        if (avg > 0 && r.dur > 0)
        {
            const double d = r.dur - avg;
            diff = (d >= 0 ? "+" : "") + mmssText(d);
            if (qAbs(d) >= qMax(5.0, avg * 0.25))
                cls = d > 0 ? "slow" : "fast";
        }
        const QString how = r.e.value("how").toString();
        QString label = r.e.value("label").toString().toHtmlEscaped();
        if (how == "back")
            label += QString::fromUtf8(" <span class=\"back\">(BACK)</span>");
        else if (how == "jump")
            label += QString::fromUtf8(" <span class=\"back\">(salto)</span>");
        h += QString("<tr class=\"%1\"><td class=\"r\"><b>%2</b></td><td>%3</td><td class=\"r\">%4</td><td class=\"r\">%5</td>"
                     "<td class=\"r\">%6</td><td class=\"r\">%7</td></tr>")
                 .arg(cls, n.toHtmlEscaped(), label, mmssText(r.e.value("at").toDouble()), mmssText(r.dur),
                      avg > 0 ? mmssText(avg) : QString(), diff);
    }
    h += QString::fromUtf8("</tbody></table><p class=\"sub\">A vermelho: demorou bem mais do que nos ensaios; a azul: bem menos.</p></body></html>");
    return h;
}

/*********************************************************************
 * Interval / countdown
 *********************************************************************/
int WebAccessLive::intervalLeft() const
{
    if (m_intEndMs == 0)
        return INT_MIN;
    const qint64 left = m_intEndMs - QDateTime::currentMSecsSinceEpoch();
    return int(left >= 0 ? (left + 999) / 1000 : left / 1000);
}

QString WebAccessLive::intervalCommand(const QStringList &args)
{
    // interval|start|secs|light   add|secs   stop
    const QString sub = args.value(1);
    const qint64 nowEpoch = QDateTime::currentMSecsSinceEpoch();
    if (sub == "start")
    {
        const int secs = qBound(1, args.value(2).toInt(), 24 * 3600);
        if (m_intEndMs == 0)
            m_intStartMs = nowEpoch;
        m_intEndMs = nowEpoch + qint64(secs) * 1000;
        m_intTotal = secs;
        const bool light = args.value(3).toInt() != 0;
        if (light && !m_intLight)
        {
            m_intPrevWorkLight = m_workLight;
            m_workLight = true;
            rebuild();
        }
        else if (!light && m_intLight)
        {
            m_workLight = m_intPrevWorkLight;
            rebuild();
        }
        m_intLight = light;
    }
    else if (sub == "add" && m_intEndMs != 0)
    {
        const int secs = args.value(2).toInt();
        m_intEndMs = qMax(nowEpoch, m_intEndMs + qint64(secs) * 1000);
        m_intTotal = qMax(0, m_intTotal + secs);
    }
    else if (sub == "stop" && m_intEndMs != 0)
    {
        trackShow();
        if (!m_show.isEmpty())
        {
            // the interval goes into the show log
            const double real = (nowEpoch - m_intStartMs) / 1000.0;
            QJsonArray events = m_show.value("events").toArray();
            const double at = qMax(0.0, (m_cueClock.elapsed() - m_showStartMs) / 1000.0 - real);
            events.append(QJsonObject{ { "interval", qRound(real * 10) / 10.0 }, { "planned", m_intTotal },
                                       { "at", qRound(at * 10) / 10.0 } });
            m_show["events"] = events;
            const Function *f = m_doc->function(m_showList);
            if (f != nullptr)
            {
                QJsonObject data = QJsonDocument::fromJson(m_doc->extraData("live.showlog").toUtf8()).object();
                QJsonArray shows = data.value(f->name()).toArray();
                if (m_showSlot >= 0 && m_showSlot < shows.count())
                {
                    shows[m_showSlot] = m_show;
                    data[f->name()] = shows;
                    m_doc->setExtraData("live.showlog", QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)));
                }
            }
        }
        if (m_intLight)
        {
            m_workLight = m_intPrevWorkLight;
            rebuild();
        }
        m_intEndMs = 0;
        m_intTotal = 0;
        m_intLight = false;
    }
    return cueStateMessage();
}

void WebAccessLive::stopPanic(bool toBlack)
{
    if (m_panicTimer == nullptr || !m_panicTimer->isActive())
        return;
    m_panicTimer->stop();
    InputOutputMap *io = m_doc->inputOutputMap();
    if (toBlack)
        io->setBlackout(true);
    // the grand master goes back up behind the blackout: BLACKOUT off brings the show back
    io->setGrandMasterValue(uchar(m_panicFromGm));
}

/*********************************************************************
 * Cue view for the sound operator
 *********************************************************************/
QString WebAccessLive::cueViewMessage()
{
    trackRehearsal();
    int index;
    int progress;
    quint32 list;
    qint64 cueStart;
    bool paused;
    {
        QMutexLocker locker(&m_mutex);
        index = m_cueEngine.currentIndex();
        list = m_cueChaser;
        progress = m_cueEngine.progress(m_cueClock.elapsed());
        cueStart = m_cueEngine.currentStartMs();
        paused = m_cueEngine.isPaused();
    }
    Chaser *chaser = qobject_cast<Chaser*>(m_doc->function(list));
    if (chaser == nullptr)
    {
        // nothing loaded yet: the list of the Guião
        const QJsonObject sc = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
        QString name = sc.value("title").toString().simplified();
        name.replace('/', '-');
        if (name.isEmpty())
            name = QObject::tr("Peça");
        for (Function *f : m_doc->functions())
            if (f->type() == Function::ChaserType && f->name() == QString::fromUtf8("🎬 ") + name)
                chaser = qobject_cast<Chaser*>(f);
        index = -1;
        list = chaser ? chaser->id() : 0xFFFFFFFF;
    }
    QJsonObject o;
    o["blackout"] = m_doc->inputOutputMap()->blackout();
    o["rehearsal"] = m_rehOn;
    o["preshow"] = m_preTarget;
    o["interval"] = m_intEndMs ? intervalLeft() : QJsonValue();
    o["startIn"] = m_startGoAt ? double(qMax<qint64>(0, (m_startGoAt - m_cueClock.elapsed() + 999) / 1000)) : QJsonValue();
    if (chaser == nullptr)
        return "LIVE|cueview|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));

    const QVector<TheatreCueEngine::Cue> cues = loadCues(list);
    const QJsonArray design = designOfList(m_doc, chaser);
    QString title = chaser->name();
    title.remove(QString::fromUtf8("🎬 "));
    o["title"] = title;
    o["index"] = index;
    o["count"] = int(cues.count());
    o["progress"] = index >= 0 ? progress : 0;
    o["paused"] = paused;
    o["inCue"] = index >= 0 ? double(qMax<qint64>(0, m_cueClock.elapsed() - cueStart) / 1000) : 0;
    o["show"] = (!m_show.isEmpty() && m_showList == list) ? double((m_cueClock.elapsed() - m_showStartMs) / 1000) : 0;
    auto cueAt = [&](int i)
    {
        QJsonObject c;
        if (i < 0 || i >= cues.count())
            return c;
        c["n"] = cues.at(i).number;
        c["label"] = cues.at(i).label;
        c["cue"] = design.isEmpty() ? cues.at(i).notes : design.at(i).toObject().value("reason").toString();
        if (!design.isEmpty())
        {
            c["tech"] = design.at(i).toObject().value("tech").toString();
            c["hall"] = QJsonArray::fromStringList(hallSteps(c["tech"].toString()));
            c["sound"] = QJsonArray::fromStringList(soundSteps(c["tech"].toString()));
        }
        return c;
    };
    o["now"] = cueAt(index);
    QJsonArray next;
    for (int i = index + 1; i < cues.count() && i <= index + 3; i++)
        next.append(cueAt(i));
    o["next"] = next;
    return "LIVE|cueview|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

/*********************************************************************
 * Pre-show look
 *********************************************************************/
double WebAccessLive::preshowAlpha(qint64 now) const
{
    const double target = m_preTarget ? 1.0 : 0.0;
    if (m_preFadeMs <= 0)
        return target;
    const double t = qBound(0.0, double(now - m_preT0) / m_preFadeMs, 1.0);
    return m_preFrom + (target - m_preFrom) * t;
}

void WebAccessLive::setPreshow(bool on, const QString &color, int level, int fadeMs)
{
    QMutexLocker locker(&m_mutex);
    const qint64 now = m_cueClock.elapsed();
    if (!on && m_preValues.isEmpty())
        return;
    m_preFrom = m_preValues.isEmpty() ? 0.0 : preshowAlpha(now);
    if (on)
    {
        const QColor c(color.startsWith('#') ? color : "#" + color);
        if (c.isValid())
            m_preColor = c.name();
        m_preLevel = qBound(0, level, 255);
        // the lights of the play: not the ones set "out of the play" in the Guião
        QList<Fixture *> fixtures = m_doc->fixtures();
        std::sort(fixtures.begin(), fixtures.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
        const QJsonObject script = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
        const QList<int> zones = designZoneMap(fixtures, script);
        QMap<QPair<quint32, quint32>, uchar> values;
        for (int k = 0; k < fixtures.count(); k++)
            if (zones.value(k, 0) >= 0)
                applyLook(fixtures.at(k), QColor(m_preColor), true, m_preLevel, values);
        m_preValues = values;
    }
    m_preTarget = on;
    m_preT0 = now;
    m_preFadeMs = qMax(0, fadeMs);
}

QString WebAccessLive::preshowMessage()
{
    QJsonObject o{ { "saved", QJsonDocument::fromJson(m_doc->extraData("live.preshow").toUtf8()).object() } };
    {
        QMutexLocker locker(&m_mutex);
        o["on"] = m_preTarget;
        o["color"] = m_preColor;
        o["level"] = m_preLevel;
    }
    return "LIVE|preshow|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

/*********************************************************************
 * Scene pads
 *********************************************************************/
QList<const Fixture *> WebAccessLive::orderedFixtures() const
{
    QList<const Fixture *> list;
    for (const Fixture *f : m_doc->fixtures())
        list.append(f);
    std::sort(list.begin(), list.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    // the stage plot of the Palco tab: {"fixtures":{"<id>":{"x":..,"y":..}}}
    const QJsonObject pos = QJsonDocument::fromJson(m_doc->extraData("live.stage").toUtf8()).object()
                                .value("fixtures").toObject();
    bool all = !list.isEmpty();
    for (const Fixture *f : std::as_const(list))
        all = all && pos.value(QString::number(f->id())).toObject().contains("x");
    if (all)
        std::stable_sort(list.begin(), list.end(), [&pos](const Fixture *a, const Fixture *b)
        {
            return pos.value(QString::number(a->id())).toObject().value("x").toDouble() <
                   pos.value(QString::number(b->id())).toObject().value("x").toDouble();
        });
    return list;
}

namespace
{
struct PadRecipe
{
    const char *id;
    const char *icon;
    const char *name;
    const char *color;      //! zone 1 (or every light)
    const char *color2;     //! the other zones; empty = same as color
    int level;              //! 0-255
    int effect;             //! WebAccessLive::FxEffect
    int speed;              //! 0-255
    const char *special;    //! "auto" (autopilot festa), "sparkle" (dimmer sparkle), ""
};

// effect numbers: 0 none, 2 breathe, 3 rainbow, 4 candle, 5 fire, 6 lightning
const PadRecipe padRecipes[] = {
    { "danca",    "🕺", "Dança",       "",        "",        255, 0, 200, "auto" },
    { "calmo",    "😌", "Calmo",       "#1a3cff", "#5a2cff", 110, 2,  40, "" },
    { "onda",     "🌊", "Onda",        "#00a0ff", "#1a3cff", 255, 0,  70, "wave" },
    { "preto",    "⬛", "Tudo preto",  "#000000", "",          0, 0, 128, "" },
    { "arcoiris", "🌈", "Arco-íris",   "",        "",        255, 3,  60, "" },
    { "fogo",     "🔥", "Fogo",        "#ff6a20", "",        255, 5, 128, "" },
    { "velas",    "🕯️", "Velas",       "#ffb040", "",        180, 4, 100, "" },
    { "natal",    "🎄", "Natal",       "#ff0000", "#00ff00", 255, 0, 128, "" },
    { "neve",     "❄️", "Neve",        "#ffffff", "#00ffff", 200, 0, 140, "sparkle" },
    { "romantico","💖", "Romântico",   "#ff3c8c", "#5a2cff", 160, 2,  35, "" },
    { "trovoada", "⛈️", "Trovoada",    "#9fb4ff", "",        255, 6, 128, "" },
    { "venia",    "👏", "Vénia",       "#ffd9a0", "",        255, 0, 128, "" },
};

const PadRecipe *padRecipe(const QString &id)
{
    for (const PadRecipe &r : padRecipes)
        if (id == QLatin1String(r.id))
            return &r;
    return nullptr;
}
}

QString WebAccessLive::padsMessage() const
{
    // the recipes as they are now: the defaults with what was changed in the project
    const QJsonObject saved = QJsonDocument::fromJson(m_doc->extraData("live.pads").toUtf8()).object();
    QJsonArray pads;
    for (const PadRecipe &r : padRecipes)
    {
        const QJsonObject o = saved.value(r.id).toObject();
        pads.append(QJsonObject{
            { "id", r.id }, { "icon", QString::fromUtf8(r.icon) }, { "name", QString::fromUtf8(r.name) },
            { "color", o.value("color").toString(r.color) }, { "color2", o.value("color2").toString(r.color2) },
            { "level", o.value("level").toInt(r.level) }, { "speed", o.value("speed").toInt(r.speed) },
            { "effect", r.effect }, { "special", r.special }, { "changed", !o.isEmpty() } });
    }
    return "LIVE|pads|" + m_pad + "|" + QString::fromUtf8(QJsonDocument(pads).toJson(QJsonDocument::Compact));
}

QString WebAccessLive::padCommand(const QStringList &args)
{
    // pad|<id>|<fade s>   pad|off|<fade s>   pad|save|<id>|{color,color2,level,speed}   pad|reset|<id or all>
    auto arg = [&args](int i) { return i < args.count() ? args.at(i) : QString(); };
    const QString id = arg(1);

    if (id == "save" || id == "reset")
    {
        QJsonObject saved = QJsonDocument::fromJson(m_doc->extraData("live.pads").toUtf8()).object();
        if (id == "reset")
        {
            if (arg(2) == "all")
                saved = QJsonObject();
            else
                saved.remove(arg(2));
        }
        else if (padRecipe(arg(2)) != nullptr)
        {
            const QJsonObject in = QJsonDocument::fromJson(args.mid(3).join("|").toUtf8()).object();
            QJsonObject o;
            for (const char *key : { "color", "color2" })
            {
                const QString hex = in.value(key).toString();
                if (hex.isEmpty())
                    o[key] = QString();
                else if (QColor(hex).isValid())
                    o[key] = QColor(hex).name();
            }
            if (in.contains("level"))
                o["level"] = qBound(0, in.value("level").toInt(), 255);
            if (in.contains("speed"))
                o["speed"] = qBound(0, in.value("speed").toInt(), 255);
            saved[arg(2)] = o;
        }
        m_doc->setExtraData("live.pads", saved.isEmpty() ? QString()
                            : QString::fromUtf8(QJsonDocument(saved).toJson(QJsonDocument::Compact)));
        // a pad that is on takes its new recipe at once
        if (!m_pad.isEmpty())
            return padCommand(QStringList() << "pad" << m_pad << "1");
        return padsMessage();
    }

    bool ok = false;
    double fadeSecs = arg(2).toDouble(&ok);
    if (!ok || fadeSecs < 0 || fadeSecs != fadeSecs)
        fadeSecs = 1.0;
    fadeSecs = qMin(fadeSecs, 30.0);

    // tapping the pad that is on (or "off") hands the lights back to the show
    if (id == "off" || (!id.isEmpty() && id == m_pad))
    {
        handleCommand(QStringList() << "sneak" << QString::number(fadeSecs));
        m_pad.clear();
        return padsMessage();
    }
    const PadRecipe *r = padRecipe(id);
    if (r == nullptr)
        return padsMessage();

    // the recipe as changed in the project
    const QJsonObject o = QJsonDocument::fromJson(m_doc->extraData("live.pads").toUtf8()).object().value(r->id).toObject();
    const QColor c1(o.value("color").toString(r->color));
    QColor c2(o.value("color2").toString(r->color2));
    if (!c2.isValid())
        c2 = c1;
    const int level = qBound(0, o.value("level").toInt(r->level), 255);
    const int speed = qBound(0, o.value("speed").toInt(r->speed), 255);

    // the lights of the play (not "Fora da peça"), zone 1 / the others
    QList<Fixture *> sorted = m_doc->fixtures();
    std::sort(sorted.begin(), sorted.end(), [](const Fixture *a, const Fixture *b) { return a->id() < b->id(); });
    const QJsonObject script = QJsonDocument::fromJson(m_doc->extraData("live.script").toUtf8()).object();
    const QList<int> zones = designZoneMap(sorted, script);
    QList<quint32> targets;
    QSet<quint32> firstZone;
    for (int k = 0; k < sorted.count(); k++)
    {
        if (zones.value(k, 0) < 0)
            continue;
        targets.append(sorted.at(k)->id());
        if (zones.value(k, 0) == 0)
            firstZone.insert(sorted.at(k)->id());
    }

    // whatever the last pad (or the DJ) started stops: one look at a time.
    // Never the blackout: it is global and would keep the next pad dark
    stopAutoAndBuild();
    m_dimFxMode = DimFxNone;
    m_dimTargets.clear();
    m_moveMode = MoveNone;
    m_moveTargets.clear();
    m_strobe = false;
    m_blinder = false;

    const int keepFade = m_fxFadeMs;
    m_fxFadeMs = int(fadeSecs * 1000);
    const qint64 now = m_fxClock.elapsed();
    // a light the phone does not hold yet fades from what it shows now (the
    // cue), not from black: no dip when the first pad is tapped over a cue
    QList<QByteArray> output;
    if (m_fxFadeMs > 0)
    {
        for (Universe *u : m_doc->inputOutputMap()->claimUniverses())
            output << u->lastOutputValues();
        m_doc->inputOutputMap()->releaseUniverses(false);
    }
    for (quint32 fid : std::as_const(targets))
    {
        if (m_fxFadeMs > 0)
        {
            FxLook from;
            from.fromColor = m_colors.value(fid);
            from.fromLevel = m_levels.contains(fid) ? int(m_levels.value(fid)) : -1;
            const Fixture *fxi = m_doc->fixture(fid);
            if (fxi && (!from.fromColor.isValid() || from.fromLevel < 0) && int(fxi->universe()) < output.count())
            {
                double bright = 0;
                const QColor onStage = fixtureOutputColor(fxi, output.at(int(fxi->universe())), &bright);
                if (from.fromLevel < 0)
                    from.fromLevel = qRound(qBound(0.0, bright, 1.0) * 255);
                if (!from.fromColor.isValid() && bright > 0.01)
                    from.fromColor = onStage;
            }
            from.fadeStart = now;
            from.fadeMs = m_fxFadeMs;
            m_fades[fid] = from;
        }
        const QColor c = firstZone.contains(fid) ? c1 : c2;
        if (c.isValid())
            m_colors[fid] = c;
        else if (QLatin1String(r->special) != QLatin1String("auto"))
            m_colors.remove(fid);
        m_levels[fid] = uchar(level);
        if (r->effect == FxNone)
            m_effects.remove(fid);
        else
            m_effects[fid] = qMakePair(r->effect, speed);
    }
    m_fxFadeMs = keepFade;

    QStringList ids;
    for (quint32 fid : std::as_const(targets))
        ids << QString::number(fid);
    if (QLatin1String(r->special) == QLatin1String("auto"))
    {
        // the autopilot changes the colours on its own, every bar of the tempo
        // (120 BPM without TAP); its targets are the lights of the play
        // speed: fast = a new look every bar, slower = every 2 or 4 bars
        setAuto(true, speed >= 170 ? 1 : (speed >= 85 ? 2 : 4), "festa", ids.join(','));
    }
    else if (QLatin1String(r->special) == QLatin1String("sparkle") || QLatin1String(r->special) == QLatin1String("wave"))
    {
        m_dimTargets = QSet<quint32>(targets.cbegin(), targets.cend());
        m_dimFxMode = QLatin1String(r->special) == QLatin1String("wave") ? DimFxWave : DimFxSparkle;
        m_dimFxSpeed = uchar(speed);
        m_dimFxBpm = false;
    }
    m_pad = r->id;
    m_padTargets = QSet<quint32>(targets.cbegin(), targets.cend());
    rebuild();
    return padsMessage();
}

/*********************************************************************
 * Audio Lab (/audiolab): RTA frames and feedback history
 *********************************************************************/

QString WebAccessLive::audioCommand(const QStringList &args)
{
    auto arg = [&args](int i) { return i < args.count() ? args.at(i) : QString(); };
    const QString sub = arg(1);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    if (sub == "frame")
    {
        // the page with the microphone sends ~5 frames/s; every other page
        // shows the same picture. Small and checked: never stored in the project
        const QByteArray raw = args.mid(2).join("|").toUtf8();
        if (raw.size() > 16384)
            return QString();
        const QJsonDocument doc = QJsonDocument::fromJson(raw);
        if (!doc.isObject())
            return QString();
        m_audioFrame = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
        m_audioAt = now;
        return "LIVE|audio|frame|" + m_audioFrame;
    }
    else if (sub == "stop")
    {
        m_audioFrame.clear();
        m_audioAt = 0;
        return "LIVE|audio|stop";
    }
    else if (sub == "get")
    {
        if (m_audioAt == 0 || now - m_audioAt > 3000)
            return "LIVE|audio|stop";
        return "LIVE|audio|frame|" + m_audioFrame;
    }
    else if (sub == "gen")
    {
        // test signal generator: the page that plays it publishes its state;
        // any page may ask it to stop ({"stop":true}). Only in memory.
        if (arg(2) == "set")
        {
            const QByteArray raw = args.mid(3).join("|").toUtf8();
            const QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (raw.size() > 2048 || !doc.isObject())
                return QString();
            m_audioGen = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
        }
        return "LIVE|audio|gen|" + (m_audioGen.isEmpty() ? QString("{}") : m_audioGen);
    }
    else if (sub == "ring")
    {
        // ring-out assistant: one shared state for every page (the phone
        // that measures and the PC at the desk), kept only in memory
        if (arg(2) == "set")
        {
            const QByteArray raw = args.mid(3).join("|").toUtf8();
            const QJsonDocument doc = QJsonDocument::fromJson(raw);
            if (raw.size() > 8192 || !doc.isObject())
                return QString();
            m_audioRing = QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
        }
        return "LIVE|audio|ring|" + (m_audioRing.isEmpty() ? QString("{}") : m_audioRing);
    }
    else if (sub == "hist" || sub == "prof" || sub == "curve")
    {
        // one history per microphone / room, kept on this PC (QSettings) so
        // the next play starts from what was learnt in this one
        QSettings settings;
        const QVariant stored = settings.value("audiolab/profiles");
        AudioLabProfiles profs;
        profs.load(stored.toString());
        bool changed = false;
        if (stored.isNull() && !m_doc->extraData("live.audiolab").isEmpty())
        {
            // first build of the Audio Lab kept the history in the project
            profs.active().hist.load(m_doc->extraData("live.audiolab"));
            changed = true;
        }
        const QString op = arg(2);
        if (sub == "hist")
        {
            AudioLabHistory &hist = profs.active().hist;
            if (op == "add")
                changed = hist.add(arg(3).toDouble(), arg(4).toDouble(), arg(5).toDouble(), now,
                                   AudioLabHistory::kindFromString(arg(6))) >= 0 || changed;
            else if (op == "cut")
                changed = hist.setCut(arg(3).toDouble(), arg(4) != "0") || changed;
            else if (op == "del")
                changed = hist.remove(arg(3).toDouble()) || changed;
            else if (op == "clear")
            {
                hist.clear();
                changed = true;
            }
        }
        else if (sub == "curve")
        {
            if (op == "add")
            {
                const QByteArray raw = args.mid(3).join("|").toUtf8();
                const QJsonDocument doc = QJsonDocument::fromJson(raw);
                if (raw.size() <= 16384 && doc.isObject())
                    changed = !profs.addCurve(doc.object(), now).isEmpty() || changed;
            }
            else if (op == "del")
                changed = profs.removeCurve(arg(3)) || changed;
        }
        else
        {
            if (op == "new")
                changed = !profs.create(args.mid(3, 1).join(QString()), now, arg(4) == "copy").isEmpty() || changed;
            else if (op == "use")
                changed = profs.use(arg(3)) || changed;
            else if (op == "ren")
                changed = profs.rename(arg(3), args.mid(4).join("|")) || changed;
            else if (op == "note")
                changed = profs.setNote(arg(3), args.mid(4).join("|")) || changed;
            else if (op == "del")
                changed = profs.remove(arg(3)) || changed;
        }
        if (changed)
            settings.setValue("audiolab/profiles", profs.save());
        QJsonObject o = profs.summary();
        o.insert("hist", profs.active().hist.toJson());
        o.insert("curves", profs.active().curves);
        return "LIVE|audio|hist|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }
    else if (sub == "advice")
    {
        // advice for a frequency seen right now (not yet in the history)
        const QJsonObject o = AudioLabHistory::advice(qBound(20.0, arg(2).toDouble(), 20000.0),
                                                      arg(3).toDouble(), qMax(1, arg(4).toInt()));
        return "LIVE|audio|advice|" + QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
    }
    return QString();
}
