/*
  Q Light Controller Plus
  sceneassistant.cpp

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

#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonArray>
#include <QObject>
#include <QSet>
#include <cmath>

#include "sceneassistant.h"
#include "qlccapability.h"
#include "qlcfixturehead.h"
#include "qlcfixturedef.h"
#include "fixturegroup.h"
#include "qlcchannel.h"
#include "collection.h"
#include "chaser.h"
#include "fixture.h"
#include "scene.h"
#include "efx.h"
#include "doc.h"

namespace
{
struct Word
{
    const char *text;
    QColor color;
};

/* Colour vocabulary, Portuguese and English, already normalized */
const QList<QPair<QStringList, QColor>> &colorWords()
{
    static const QList<QPair<QStringList, QColor>> words = {
        { { "vermelho", "vermelha", "vermelhos", "vermelhas", "red" },                     QColor(255, 0, 0) },
        { { "verde", "verdes", "green" },                                   QColor(0, 255, 0) },
        { { "azul", "azuis", "blue" },                            QColor(0, 0, 255) },
        { { "roxo", "roxa", "roxos", "roxas", "violeta", "violetas", "purple", "violet", "lilas" }, QColor(128, 0, 255) },
        { { "rosa", "rosas", "pink" },                                     QColor(255, 60, 160) },
        { { "magenta" },                                          QColor(255, 0, 255) },
        { { "ciano", "cianos", "cyan", "turquesa", "turquoise" },           QColor(0, 255, 255) },
        { { "amarelo", "amarela", "amarelos", "amarelas", "yellow" },                     QColor(255, 200, 0) },
        { { "laranja", "laranjas", "orange" },                                QColor(255, 100, 0) },
        { { "branco", "branca", "brancos", "brancas", "white" },                        QColor(255, 255, 255) },
        { { "quente", "quentes", "warm", "ambar", "amber" },      QColor(255, 150, 40) },
        { { "frio", "fria", "frios", "frias", "cool", "cold" },            QColor(180, 210, 255) },
        { { "uv", "ultravioleta", "ultraviolet" },                QColor(100, 0, 255) },
    };
    return words;
}

/* Fixture type vocabulary */
struct TypeWords
{
    QStringList words;
    QList<QLCFixtureDef::FixtureType> types;
    QStringList nameHints;  ///< also match fixtures whose name contains these
};

const QList<TypeWords> &typeWords()
{
    static const QList<TypeWords> words = {
        { { "moving heads", "moving head", "movings", "moving", "cabecas moveis", "cabeca movel",
            "cabecas", "mh", "spots", "spot", "beams", "beam" },
          { QLCFixtureDef::MovingHead, QLCFixtureDef::Scanner }, { "moving", "spot", "beam" } },
        { { "wash", "washes", "pars", "par", "pares", "led par", "ribalta" },
          { QLCFixtureDef::ColorChanger }, { "wash", "par" } },
        { { "barras", "barra", "led bars", "led bar", "bars", "bar" },
          { QLCFixtureDef::LEDBarBeams, QLCFixtureDef::LEDBarPixels }, { "bar", "barra" } },
        { { "strobes", "strobe", "estroboscopio", "estrobo" },
          { QLCFixtureDef::Strobe }, { "strobe" } },
        { { "dimmers", "dimmer", "fresnel", "pc" },
          { QLCFixtureDef::Dimmer }, { "dimmer", "fresnel" } },
        { { "lasers", "laser" }, { QLCFixtureDef::Laser }, { "laser" } },
    };
    return words;
}

/* Position words: matched against fixture and group names */
const QList<QStringList> &positionWords()
{
    static const QList<QStringList> words = {
        { "frente", "frontal", "front", "foh" },
        { "tras", "fundo", "contra", "back", "rear", "backlight" },
        { "esquerda", "esquerdo", "left", "stage left" },
        { "direita", "direito", "right", "stage right" },
        { "centro", "central", "center", "centre", "middle" },
        { "lateral", "laterais", "side", "sides" },
        { "chao", "floor" },
        { "teto", "topo", "top", "truss" },
    };
    return words;
}

bool containsWord(const QString &text, const QString &word)
{
    QRegularExpression re(QString("(^|[^a-z0-9])%1($|[^a-z0-9])").arg(QRegularExpression::escape(word)));
    return re.match(text).hasMatch();
}

QString speedToString(LookIntent::Speed s)
{
    switch (s)
    {
        case LookIntent::Slow:   return "slow";
        case LookIntent::Medium: return "medium";
        case LookIntent::Fast:   return "fast";
        default:                 return "none";
    }
}

QString movementToString(LookIntent::Movement m)
{
    switch (m)
    {
        case LookIntent::Circle: return "circle";
        case LookIntent::Eight:  return "eight";
        case LookIntent::Sweep:  return "sweep";
        case LookIntent::Wave:   return "wave";
        default:                 return "none";
    }
}

QString colorName(const QColor &c)
{
    for (const auto &entry : colorWords())
        if (entry.second == c)
            return entry.first.first();
    return c.name();
}
}

/*****************************************************************************
 * LookIntent / ScenePlan
 *****************************************************************************/

QJsonObject LookIntent::toJson() const
{
    QJsonObject o;
    o["label"] = label;
    QJsonArray fx;
    for (quint32 id : fixtures)
        fx.append(int(id));
    o["fixtures"] = fx;
    QJsonArray cols;
    for (const QColor &c : colors)
        cols.append(c.name());
    o["colors"] = cols;
    o["intensity"] = intensity;
    o["speed"] = speedToString(speed);
    o["movement"] = movementToString(movement);
    return o;
}

QStringList ScenePlan::summary() const
{
    QStringList lines;
    for (const ProposedFunction &f : functions)
        lines << QString("%1 — %2").arg(f.name, f.description);
    return lines;
}

QList<quint32> ScenePlan::apply(Doc *doc) const
{
    QList<quint32> ids;
    if (doc == nullptr)
        return ids;

    // functions reference earlier ones by index: keep a map index -> id
    QList<quint32> created;
    for (const ProposedFunction &pf : functions)
    {
        Function *f = nullptr;
        switch (pf.kind)
        {
            case ProposedFunction::SceneKind:
            {
                Scene *scene = new Scene(doc);
                for (const SceneValue &v : pf.values)
                    scene->setValue(v);
                f = scene;
            }
            break;
            case ProposedFunction::ChaserKind:
            {
                Chaser *chaser = new Chaser(doc);
                chaser->setFadeInMode(Chaser::PerStep);
                chaser->setFadeOutMode(Chaser::PerStep);
                chaser->setDurationMode(Chaser::PerStep);
                chaser->setRunOrder(Function::Loop);
                for (int idx : pf.steps)
                    if (idx >= 0 && idx < created.count())
                        chaser->addStep(ChaserStep(created.at(idx), pf.fadeMs, pf.holdMs, 0));
                f = chaser;
            }
            break;
            case ProposedFunction::EFXKind:
            {
                EFX *efx = new EFX(doc);
                efx->setAlgorithm(EFX::Algorithm(pf.efxAlgorithm));
                efx->setDuration(pf.efxDurationMs);
                efx->setRunOrder(Function::Loop);
                for (quint32 fid : pf.efxFixtures)
                    efx->addFixture(fid, 0);
                f = efx;
            }
            break;
            case ProposedFunction::CollectionKind:
            {
                Collection *coll = new Collection(doc);
                for (int idx : pf.steps)
                    if (idx >= 0 && idx < created.count())
                        coll->addFunction(created.at(idx));
                f = coll;
            }
            break;
        }

        f->setName(pf.name);
        if (doc->addFunction(f) == false)
        {
            delete f;
            created.append(Function::invalidId());
            continue;
        }
        created.append(f->id());
        ids.append(f->id());
    }

    return ids;
}

/*****************************************************************************
 * SceneAssistant
 *****************************************************************************/

SceneAssistant::SceneAssistant(const Doc *doc)
    : m_doc(doc)
{
}

QString SceneAssistant::normalize(const QString &text)
{
    const QString decomposed = text.normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar &c : decomposed)
    {
        if (c.category() == QChar::Mark_NonSpacing)
            continue;
        out.append(c.toLower());
    }
    return out.simplified();
}

QList<quint32> SceneAssistant::selectFixtures(const QString &clause, QStringList &notes) const
{
    QList<Fixture *> all = m_doc->fixtures();
    QSet<quint32> byGroup, byType, byPosition;
    bool groupAsked = false, typeAsked = false, positionAsked = false;

    /* 1. project fixture groups mentioned by name */
    for (FixtureGroup *grp : m_doc->fixtureGroups())
    {
        const QString name = normalize(grp->name());
        if (!name.isEmpty() && containsWord(clause, name))
        {
            groupAsked = true;
            for (quint32 id : grp->fixtureList())
                byGroup.insert(id);
        }
    }

    /* 2. fixture types */
    for (const TypeWords &tw : typeWords())
    {
        bool asked = false;
        for (const QString &w : tw.words)
            if (containsWord(clause, w))
                asked = true;
        if (!asked)
            continue;
        typeAsked = true;
        for (Fixture *fxi : all)
        {
            bool match = tw.types.contains(fxi->type());
            const QString name = normalize(fxi->name());
            for (const QString &hint : tw.nameHints)
                match = match || name.contains(hint);
            if (match)
                byType.insert(fxi->id());
        }
    }

    /* 3. positions, matched on fixture and group names */
    for (const QStringList &synonyms : positionWords())
    {
        bool asked = false;
        for (const QString &w : synonyms)
            if (containsWord(clause, w))
                asked = true;
        if (!asked)
            continue;
        positionAsked = true;

        auto nameMatches = [&synonyms](const QString &n)
        {
            for (const QString &w : synonyms)
                if (containsWord(n, w))
                    return true;
            return false;
        };

        for (Fixture *fxi : all)
            if (nameMatches(normalize(fxi->name())))
                byPosition.insert(fxi->id());
        for (FixtureGroup *grp : m_doc->fixtureGroups())
            if (nameMatches(normalize(grp->name())))
                for (quint32 id : grp->fixtureList())
                    byPosition.insert(id);

        if (byPosition.isEmpty())
            notes << QObject::tr("No fixture or group is named after \"%1\": position ignored")
                         .arg(synonyms.first());
    }

    QSet<quint32> result;
    bool first = true;
    auto intersect = [&](bool asked, const QSet<quint32> &set)
    {
        if (!asked || (set.isEmpty() && &set == &byPosition))
            return;
        result = first ? set : result.intersect(set);
        first = false;
    };
    intersect(groupAsked, byGroup);
    intersect(typeAsked, byType);
    intersect(positionAsked, byPosition);

    if (first)
    {
        // nothing specific asked: every fixture
        for (Fixture *fxi : all)
            result.insert(fxi->id());
    }
    else if (result.isEmpty())
    {
        notes << QObject::tr("No fixture matches \"%1\"").arg(clause);
    }

    QList<quint32> ids = result.values();
    std::sort(ids.begin(), ids.end());
    return ids;
}

QList<LookIntent> SceneAssistant::parse(const QString &text) const
{
    QList<LookIntent> intents;

    // A clause per comma / semicolon / new line / " depois " / " then "
    QString norm = normalize(text);
    norm.replace(QRegularExpression("\\s+(depois|then|e depois|and then)\\s+"), ",");
    // "pars vermelhos e moving heads azuis": a new clause starts at " e "/" and "
    // when the text before it already names a fixture type and another type
    // follows, so every type gets its own colour ("azul e roxo nas moving
    // heads" stays one clause: two colours on the same fixtures)
    {
        QStringList types;
        for (const TypeWords &tw : typeWords())
            for (const QString &w : tw.words)
                types << QRegularExpression::escape(w);
        const QRegularExpression typeRe(QString("(^|\\W)(%1)(\\W|$)").arg(types.join('|')));
        const QRegularExpression nextTypeRe(QString("^([a-z0-9%]+\\s+){0,3}(%1)(\\W|$)").arg(types.join('|')));
        const QRegularExpression andRe("\\s+(e|and)\\s+");

        QString rebuilt;
        int clauseStart = 0;
        int pos = 0;
        auto it = andRe.globalMatch(norm);
        while (it.hasNext())
        {
            const QRegularExpressionMatch m = it.next();
            const QString before = norm.mid(clauseStart, m.capturedStart() - clauseStart);
            const QString after = norm.mid(m.capturedEnd());
            rebuilt += norm.mid(pos, m.capturedStart() - pos);
            const int lastSep = before.lastIndexOf(QRegularExpression("[,;\\n]"));
            const QString current = lastSep >= 0 ? before.mid(lastSep + 1) : before;
            if (typeRe.match(current).hasMatch() && nextTypeRe.match(after).hasMatch())
            {
                rebuilt += ",";
                clauseStart = m.capturedEnd();
            }
            else
            {
                rebuilt += m.captured(0);
            }
            pos = m.capturedEnd();
        }
        rebuilt += norm.mid(pos);
        norm = rebuilt;
    }
    const QStringList clauses = norm.split(QRegularExpression("[,;\\n]+"), Qt::SkipEmptyParts);

    for (QString clause : clauses)
    {
        clause = clause.trimmed();
        if (clause.isEmpty())
            continue;

        LookIntent look;
        look.label = clause;

        /* colours, in the order they are written */
        QList<QPair<int, QColor>> found;
        for (const auto &entry : colorWords())
        {
            for (const QString &w : entry.first)
            {
                QRegularExpression re(QString("(^|[^a-z0-9])%1($|[^a-z0-9])").arg(QRegularExpression::escape(w)));
                auto it = re.globalMatch(clause);
                while (it.hasNext())
                {
                    const int pos = it.next().capturedStart();
                    found.append(qMakePair(pos, entry.second));
                }
            }
        }
        std::sort(found.begin(), found.end(),
                  [](const QPair<int, QColor> &a, const QPair<int, QColor> &b) { return a.first < b.first; });
        for (const auto &p : found)
            if (!look.colors.contains(p.second))
                look.colors.append(p.second);

        /* intensity */
        QRegularExpressionMatch pct = QRegularExpression("(\\d{1,3})\\s*%").match(clause);
        if (pct.hasMatch())
            look.intensity = qBound(0, pct.captured(1).toInt(), 100) / 100.0;
        else if (QRegularExpression("(^|\\W)(apagad[oa]s?|off|desligad[oa]s?|blackout)(\\W|$)").match(clause).hasMatch())
            look.intensity = 0.0;
        else if (QRegularExpression("(^|\\W)(escur[oa]s?|frac[oa]s?|baix[oa]|suave|dim|soft|low)(\\W|$)").match(clause).hasMatch())
            look.intensity = 0.35;
        else if (QRegularExpression("(^|\\W)(medi[oa]|meio|medium|half)(\\W|$)").match(clause).hasMatch())
            look.intensity = 0.6;

        /* speed */
        if (QRegularExpression("(^|\\W)(lent[oa]s?|devagar|calm[oa]|slow|slowly)(\\W|$)").match(clause).hasMatch())
            look.speed = LookIntent::Slow;
        else if (QRegularExpression("(^|\\W)(rapid[oa]s?|depressa|energetic[oa]|fast|quick)(\\W|$)").match(clause).hasMatch())
            look.speed = LookIntent::Fast;
        else if (QRegularExpression("(^|\\W)(velocidade media|moderad[oa])(\\W|$)").match(clause).hasMatch())
            look.speed = LookIntent::Medium;

        /* movement */
        if (QRegularExpression("(^|\\W)(circulos?|circles?|rodar|girar|a rodar)(\\W|$)").match(clause).hasMatch())
            look.movement = LookIntent::Circle;
        else if (QRegularExpression("(^|\\W)(oito|eight|figure 8|em 8)(\\W|$)").match(clause).hasMatch())
            look.movement = LookIntent::Eight;
        else if (QRegularExpression("(^|\\W)(varrer|varrimento|sweep|sweeping|balanco|balancar|swing)(\\W|$)").match(clause).hasMatch())
            look.movement = LookIntent::Sweep;
        else if (QRegularExpression("(^|\\W)(onda|ondas|wave|waves)(\\W|$)").match(clause).hasMatch())
            look.movement = LookIntent::Wave;
        else if (QRegularExpression("(^|\\W)(movimento|mexer|a mexer|mover|movement|moving around|move)(\\W|$)").match(clause).hasMatch())
            look.movement = LookIntent::Circle;

        /* strobe */
        if (QRegularExpression("(^|\\W)(strobe|strobo|estrobo|estroboscopio|estroboscopico|piscar|a piscar|flash|flashes)(\\W|$)").match(clause).hasMatch())
            look.strobe = true;

        /* colour chase without colours: a rainbow */
        if (look.colors.isEmpty() &&
            QRegularExpression("(^|\\W)(chaser|chase|sequencia|arco iris|arcoiris|rainbow|cores|colors|colours|disco|festa|party|discoteca)(\\W|$)").match(clause).hasMatch())
        {
            look.colors << QColor(255, 0, 0) << QColor(255, 200, 0) << QColor(0, 255, 0)
                        << QColor(0, 255, 255) << QColor(0, 0, 255) << QColor(255, 0, 255);
            if (look.speed == LookIntent::NoSpeed &&
                QRegularExpression("(^|\\W)(disco|festa|party|discoteca)(\\W|$)").match(clause).hasMatch())
                look.speed = LookIntent::Fast;
        }

        look.fixtures = selectFixtures(clause, look.notes);

        // "strobe" names an effect too: with no strobe fixtures use them all
        if (look.strobe)
        {
            if (look.fixtures.isEmpty())
            {
                QStringList ignored;
                look.notes.clear();
                look.fixtures = selectFixtures(QString(), ignored);
            }
            if (look.colors.isEmpty())
                look.colors << QColor(255, 255, 255);
        }

        if (look.colors.isEmpty() && look.movement == LookIntent::NoMovement && !look.strobe &&
            !pct.hasMatch() && qFuzzyCompare(look.intensity, 1.0))
        {
            look.notes << QObject::tr("Nothing understood in \"%1\"").arg(clause);
            intents.append(look);
            continue;
        }

        intents.append(look);
    }

    return intents;
}

bool SceneAssistant::hasPanTilt(quint32 fixtureId) const
{
    Fixture *fxi = m_doc->fixture(fixtureId);
    if (fxi == nullptr)
        return false;
    // pan/tilt are often outside the heads: look at every channel
    for (quint32 i = 0; i < fxi->channels(); i++)
    {
        const QLCChannel *ch = fxi->channel(i);
        if (ch != nullptr && (ch->group() == QLCChannel::Pan || ch->group() == QLCChannel::Tilt))
            return true;
    }
    return false;
}

QList<SceneValue> SceneAssistant::fixtureValues(quint32 fixtureId, const QColor &color,
                                                bool setColor, double intensity) const
{
    QList<SceneValue> values;
    Fixture *fxi = m_doc->fixture(fixtureId);
    if (fxi == nullptr)
        return values;

    const uchar level = uchar(std::lround(qBound(0.0, intensity, 1.0) * 255.0));
    QSet<quint32> used;
    auto set = [&](quint32 ch, uchar value)
    {
        if (ch == QLCChannel::invalid() || ch >= fxi->channels() || used.contains(ch))
            return;
        used.insert(ch);
        values.append(SceneValue(fixtureId, ch, value));
    };

    /* Generic dimmers (no definition): every channel is intensity */
    if (fxi->fixtureDef() == nullptr || fxi->fixtureMode() == nullptr)
    {
        for (quint32 ch = 0; ch < fxi->channels(); ch++)
            set(ch, level);
        return values;
    }

    const quint32 master = fxi->masterIntensityChannel();
    bool hasDimmer = master != QLCChannel::invalid();
    set(master, level);

    for (int h = 0; h < fxi->heads(); h++)
    {
        const QLCFixtureHead head = fxi->head(h);

        /* per head dimmer */
        const quint32 headDimmer = fxi->channelNumber(QLCChannel::Intensity, QLCChannel::MSB, h);
        if (headDimmer != QLCChannel::invalid() && headDimmer != master)
        {
            const QLCChannel *ch = fxi->channel(headDimmer);
            if (ch != nullptr && ch->colour() == QLCChannel::NoColour)
            {
                set(headDimmer, level);
                hasDimmer = true;
            }
        }

        /* shutter open */
        for (quint32 sch : head.shutterChannels())
        {
            const QLCChannel *ch = fxi->channel(sch);
            if (ch == nullptr)
                continue;
            for (const QLCCapability *cap : ch->capabilities())
            {
                if (cap->preset() == QLCCapability::ShutterOpen ||
                    normalize(cap->name()).contains("open") || normalize(cap->name()).contains("aberto"))
                {
                    set(sch, uchar((int(cap->min()) + int(cap->max())) / 2));
                    break;
                }
            }
        }

        if (!setColor)
            continue;

        /* the colour, scaled by intensity when there is no dimmer */
        const double scale = hasDimmer ? 1.0 : intensity;
        int r = color.red(), g = color.green(), b = color.blue();

        const QVector<quint32> rgb = fxi->rgbChannels(h);
        const QVector<quint32> cmy = fxi->cmyChannels(h);
        if (rgb.size() == 3)
        {
            // RGBW: move the common part to the white emitter
            quint32 white = QLCChannel::invalid();
            for (quint32 ch : head.channels())
            {
                const QLCChannel *c = fxi->channel(ch);
                if (c && c->group() == QLCChannel::Intensity && c->colour() == QLCChannel::White)
                    white = ch;
            }
            if (white != QLCChannel::invalid())
            {
                const int w = qMin(r, qMin(g, b));
                r -= w; g -= w; b -= w;
                set(white, uchar(std::lround(w * scale)));
            }
            set(rgb.at(0), uchar(std::lround(r * scale)));
            set(rgb.at(1), uchar(std::lround(g * scale)));
            set(rgb.at(2), uchar(std::lround(b * scale)));
        }
        else if (cmy.size() == 3)
        {
            set(cmy.at(0), uchar(255 - r));
            set(cmy.at(1), uchar(255 - g));
            set(cmy.at(2), uchar(255 - b));
        }
        else
        {
            /* colour wheel: nearest colour slot */
            for (quint32 wch : head.colorWheels())
            {
                const QLCChannel *ch = fxi->channel(wch);
                if (ch == nullptr)
                    continue;
                const QLCCapability *best = nullptr;
                double bestDist = 1e9;
                for (const QLCCapability *cap : ch->capabilities())
                {
                    const QVariant res = cap->resource(0);
                    if (!res.canConvert<QColor>())
                        continue;
                    const QColor c = res.value<QColor>();
                    if (!c.isValid())
                        continue;
                    const double d = std::pow(c.red() - r, 2) + std::pow(c.green() - g, 2) +
                                     std::pow(c.blue() - b, 2);
                    if (d < bestDist)
                    {
                        bestDist = d;
                        best = cap;
                    }
                }
                if (best != nullptr)
                    set(wch, uchar((int(best->min()) + int(best->max())) / 2));
            }
        }
    }

    return values;
}

ScenePlan SceneAssistant::plan(const QList<LookIntent> &intents) const
{
    ScenePlan plan;
    QList<int> topLevel;

    for (const LookIntent &look : intents)
    {
        plan.notes << look.notes;
        if (look.fixtures.isEmpty())
            continue;

        const QString base = look.label.isEmpty() ? QObject::tr("Look") : look.label;
        const bool hasColor = !look.colors.isEmpty();
        const bool onlyMovement = !hasColor && look.movement != LookIntent::NoMovement &&
                                  qFuzzyCompare(look.intensity, 1.0);

        /* static scene(s) */
        QList<int> colorScenes;
        const QList<QColor> colors = hasColor ? look.colors : QList<QColor>() << QColor();
        if (!onlyMovement)
        {
            for (const QColor &c : colors)
            {
                ProposedFunction f;
                f.kind = ProposedFunction::SceneKind;
                f.name = colors.count() > 1 ? QString("%1 (%2)").arg(base, colorName(c)) : base;
                for (quint32 id : look.fixtures)
                    f.values << fixtureValues(id, c, c.isValid(), look.intensity);
                if (f.values.isEmpty())
                    continue;
                f.description = QObject::tr("Scene: %1 fixtures, %2 channels, %3% intensity%4")
                                    .arg(look.fixtures.count()).arg(f.values.count())
                                    .arg(int(std::lround(look.intensity * 100)))
                                    .arg(c.isValid() ? QString(", ") + colorName(c) : QString());
                colorScenes << plan.functions.count();
                plan.functions << f;
            }
        }

        /* strobe: the look and black, very fast */
        if (look.strobe && !colorScenes.isEmpty())
        {
            ProposedFunction off;
            off.kind = ProposedFunction::SceneKind;
            off.name = QObject::tr("%1 - black").arg(base);
            for (quint32 id : look.fixtures)
                off.values << fixtureValues(id, QColor(), false, 0.0);
            off.description = QObject::tr("Scene: %1 fixtures at 0%").arg(look.fixtures.count());
            const int offIndex = plan.functions.count();
            plan.functions << off;

            ProposedFunction f;
            f.kind = ProposedFunction::ChaserKind;
            f.name = QObject::tr("%1 - strobe").arg(base);
            for (int sc : colorScenes)
                f.steps << sc << offIndex;
            f.fadeMs = 0;
            switch (look.speed)
            {
                case LookIntent::Slow: f.holdMs = 250; break;
                case LookIntent::Fast: f.holdMs = 40;  break;
                default:               f.holdMs = 80;  break;
            }
            f.description = QObject::tr("Strobe: on/off every %1 ms").arg(f.holdMs);
            topLevel << plan.functions.count();
            plan.functions << f;
        }
        /* colour chase */
        else if (colorScenes.count() > 1)
        {
            ProposedFunction f;
            f.kind = ProposedFunction::ChaserKind;
            f.name = QObject::tr("%1 - chase").arg(base);
            f.steps = colorScenes;
            switch (look.speed)
            {
                case LookIntent::Slow: f.fadeMs = 3000; f.holdMs = 3000; break;
                case LookIntent::Fast: f.fadeMs = 100;  f.holdMs = 300;  break;
                default:               f.fadeMs = 1000; f.holdMs = 1500; break;
            }
            f.description = QObject::tr("Chaser: %1 colours, fade %2 ms, hold %3 ms")
                                .arg(colorScenes.count()).arg(f.fadeMs).arg(f.holdMs);
            topLevel << plan.functions.count();
            plan.functions << f;
        }
        else
        {
            topLevel << colorScenes;
        }

        /* movement */
        if (look.movement != LookIntent::NoMovement)
        {
            ProposedFunction f;
            f.kind = ProposedFunction::EFXKind;
            for (quint32 id : look.fixtures)
                if (hasPanTilt(id))
                    f.efxFixtures << id;
            if (f.efxFixtures.isEmpty())
            {
                plan.notes << QObject::tr("\"%1\": none of these fixtures can move (no pan/tilt)").arg(look.label);
            }
            else
            {
                f.name = QObject::tr("%1 - movement").arg(base);
                switch (look.movement)
                {
                    case LookIntent::Eight: f.efxAlgorithm = EFX::Eight; break;
                    case LookIntent::Sweep: f.efxAlgorithm = EFX::Line; break;
                    case LookIntent::Wave:  f.efxAlgorithm = EFX::Lissajous; break;
                    default:                f.efxAlgorithm = EFX::Circle; break;
                }
                switch (look.speed)
                {
                    case LookIntent::Slow: f.efxDurationMs = 8000; break;
                    case LookIntent::Fast: f.efxDurationMs = 1500; break;
                    default:               f.efxDurationMs = 4000; break;
                }
                f.description = QObject::tr("EFX: %1 on %2 fixtures, %3 s per cycle")
                                    .arg(movementToString(look.movement))
                                    .arg(f.efxFixtures.count()).arg(f.efxDurationMs / 1000.0);
                topLevel << plan.functions.count();
                plan.functions << f;
            }
        }
    }

    /* one collection to fire the whole look */
    if (topLevel.count() > 1)
    {
        ProposedFunction f;
        f.kind = ProposedFunction::CollectionKind;
        f.name = QObject::tr("Look: %1").arg(intents.count() == 1 ? intents.first().label
                                                                  : QObject::tr("assistant"));
        f.steps = topLevel;
        f.description = QObject::tr("Collection: starts the %1 functions above together").arg(topLevel.count());
        plan.functions << f;
    }

    return plan;
}

ScenePlan SceneAssistant::propose(const QString &text) const
{
    return plan(parse(text));
}

QJsonObject SceneAssistant::fixtureSummary() const
{
    QJsonArray fixtures;
    for (Fixture *fxi : m_doc->fixtures())
    {
        QJsonObject o;
        o["id"] = int(fxi->id());
        o["name"] = fxi->name();
        o["type"] = QLCFixtureDef::typeToString(fxi->type());
        o["heads"] = fxi->heads();

        QJsonArray caps;
        if (fxi->masterIntensityChannel() != QLCChannel::invalid())
            caps.append("dimmer");
        if (fxi->heads() > 0 && fxi->rgbChannels(0).size() == 3)
            caps.append("rgb");
        if (fxi->heads() > 0 && fxi->cmyChannels(0).size() == 3)
            caps.append("cmy");
        if (fxi->heads() > 0 && !fxi->head(0).colorWheels().isEmpty())
            caps.append("colorwheel");
        if (hasPanTilt(fxi->id()))
            caps.append("pantilt");
        o["capabilities"] = caps;
        fixtures.append(o);
    }

    QJsonArray groups;
    for (FixtureGroup *grp : m_doc->fixtureGroups())
    {
        QJsonObject g;
        g["name"] = grp->name();
        QJsonArray ids;
        for (quint32 id : grp->fixtureList())
            ids.append(int(id));
        g["fixtures"] = ids;
        groups.append(g);
    }

    QJsonObject summary;
    summary["fixtures"] = fixtures;
    summary["groups"] = groups;
    return summary;
}

QList<LookIntent> SceneAssistant::intentsFromJson(const QJsonObject &json, QString *error) const
{
    QList<LookIntent> intents;
    const QJsonValue looks = json.value("looks");
    if (!looks.isArray())
    {
        if (error)
            *error = QObject::tr("The answer does not contain a \"looks\" list");
        return intents;
    }

    for (const QJsonValue &v : looks.toArray())
    {
        if (!v.isObject())
            continue;
        const QJsonObject o = v.toObject();
        LookIntent look;
        look.label = o.value("label").toString().left(80);

        for (const QJsonValue &id : o.value("fixtures").toArray())
        {
            const quint32 fid = quint32(id.toInt(-1));
            if (m_doc->fixture(fid) != nullptr && !look.fixtures.contains(fid))
                look.fixtures << fid;
            else if (m_doc->fixture(fid) == nullptr)
                look.notes << QObject::tr("Unknown fixture ID %1 ignored").arg(id.toInt(-1));
        }

        for (const QJsonValue &c : o.value("colors").toArray())
        {
            const QColor color(c.toString());
            if (color.isValid() && look.colors.count() < 8)
                look.colors << color;
        }

        look.intensity = qBound(0.0, o.value("intensity").toDouble(1.0), 1.0);

        const QString speed = o.value("speed").toString();
        look.speed = speed == "slow" ? LookIntent::Slow : speed == "medium" ? LookIntent::Medium :
                     speed == "fast" ? LookIntent::Fast : LookIntent::NoSpeed;

        const QString mov = o.value("movement").toString();
        look.movement = mov == "circle" ? LookIntent::Circle : mov == "eight" ? LookIntent::Eight :
                        mov == "sweep" ? LookIntent::Sweep : mov == "wave" ? LookIntent::Wave :
                        LookIntent::NoMovement;

        intents << look;
        if (intents.count() >= 16)
            break;
    }

    if (intents.isEmpty() && error)
        *error = QObject::tr("The answer contains no usable look");
    return intents;
}

/*****************************************************************************
 * Claude backend
 *****************************************************************************/

QByteArray ClaudeSceneBackend::buildRequest(const QJsonObject &fixtureSummary, const QString &text,
                                            const QString &model)
{
    const QString system = QStringLiteral(
        "You are a lighting designer assistant inside the QLC+ lighting console. "
        "Translate the operator request into looks for the fixtures listed in the project. "
        "Answer ONLY with a JSON object, no prose, with this exact shape: "
        "{\"looks\":[{\"label\":string,\"fixtures\":[fixture id numbers],"
        "\"colors\":[\"#rrggbb\", ...],\"intensity\":number 0..1,"
        "\"speed\":\"none|slow|medium|fast\",\"movement\":\"none|circle|eight|sweep|wave\"}]}. "
        "Use only fixture ids from the project. One look per group of fixtures with the same "
        "treatment. Several colors in a look make a color chase. Use movement only for fixtures "
        "with the \"pantilt\" capability. The request can be in Portuguese or English.");

    QJsonObject user;
    user["project"] = fixtureSummary;
    user["request"] = text;

    QJsonObject message;
    message["role"] = "user";
    message["content"] = QString::fromUtf8(QJsonDocument(user).toJson(QJsonDocument::Compact));

    QJsonObject body;
    body["model"] = model.isEmpty() ? defaultModel() : model;
    body["max_tokens"] = 2048;
    body["system"] = system;
    body["messages"] = QJsonArray() << message;
    return QJsonDocument(body).toJson(QJsonDocument::Compact);
}

QJsonObject ClaudeSceneBackend::parseResponse(const QByteArray &body, QString *error)
{
    QJsonParseError perr;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &perr);
    if (!doc.isObject())
    {
        if (error)
            *error = QObject::tr("Invalid answer from the server: %1").arg(perr.errorString());
        return QJsonObject();
    }

    const QJsonObject root = doc.object();
    if (root.contains("error"))
    {
        if (error)
            *error = root.value("error").toObject().value("message").toString();
        return QJsonObject();
    }

    QString text;
    for (const QJsonValue &block : root.value("content").toArray())
        if (block.toObject().value("type").toString() == "text")
            text += block.toObject().value("text").toString();

    // the model may wrap the JSON in a code fence or some text
    const int start = text.indexOf('{');
    const int end = text.lastIndexOf('}');
    if (start < 0 || end <= start)
    {
        if (error)
            *error = QObject::tr("The answer contains no JSON");
        return QJsonObject();
    }

    const QJsonDocument looks = QJsonDocument::fromJson(text.mid(start, end - start + 1).toUtf8(), &perr);
    if (!looks.isObject())
    {
        if (error)
            *error = QObject::tr("The answer is not valid JSON: %1").arg(perr.errorString());
        return QJsonObject();
    }
    return looks.object();
}
