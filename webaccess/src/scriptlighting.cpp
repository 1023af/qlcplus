/*
  Q Light Controller Plus
  scriptlighting.cpp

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

#include <QNetworkAccessManager>
#include <QRegularExpression>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSettings>

#include "scriptlighting.h"

namespace
{
// WebAccessLive::FxEffect
enum { FxNone = 0, FxStrobe, FxBreathe, FxRainbow, FxCandle, FxFire, FxLightning, FxPolice,
       FxColorJump, FxColorWave };

struct Mood
{
    const char *id;
    const char *label;       ///< what the look is, in Portuguese
    QStringList stems;       ///< folded word beginnings
    QRgb color;
    QRgb alt;
    int level;
    int effect;
    int speed;
    int fadeMs;
};

const QList<Mood> &moods()
{
    static const QList<Mood> list = {
        { "noite", "Azul de noite", { "noite", "noturn", "lua", "luar", "estrel", "escur", "madrugad", "mar ", "oceano",
                                     "agua", "frio", "inverno", "night", "moon", "dark", "ocean", "cold" },
          0x1030FF, 0x0060C0, 110, FxBreathe, 40, 4000 },
        { "fogo", "Fogo", { "fogo", "chama", "lareira", "incendi", "inferno", "queim", "brasa", "fire", "flame", "burn" },
          0xFF5000, 0xFF9900, 230, FxFire, 140, 1500 },
        { "vela", "Luz de vela", { "vela", "candeeiro", "lampiao", "jantar", "intim", "ceia", "candle", "dinner" },
          0xFF9900, 0xFF7000, 170, FxCandle, 90, 3000 },
        { "tempestade", "Tempestade", { "tempestad", "trovo", "trovoad", "relamp", "chuv", "raio", "vendaval",
                                        "storm", "thunder", "lightning", "rain" },
          0x3040FF, 0x8080FF, 120, FxLightning, 160, 800 },
        { "festa", "Festa", { "festa", "danc", "baile", "discotec", "celebr", "aniversari", "musica", "alegr", "brind",
                              "party", "dance", "celebrat", "happy" },
          0xFF00FF, 0x00FFFF, 255, FxColorJump, 180, 300 },
        { "amor", "Romance", { "amor", "amad", "romanc", "romant", "beij", "paixao", "apaixon", "namor", "coracao",
                               "love", "kiss", "heart" },
          0xFF2060, 0xFF9900, 180, FxBreathe, 30, 5000 },
        { "triste", "Tristeza", { "morte", "morr", "morto", "funeral", "trist", "luto", "chor", "lagrim", "saudad",
                                  "adeus", "sozinh", "death", "dead", "sad", "cry", "alone" },
          0x2040A0, 0x102060, 70, FxNone, 128, 6000 },
        { "dia", "Luz de dia", { "manha", "sol ", "dia ", "praia", "verao", "acord", "cafe", "meio-dia",
                                 "morning", "sun", "beach", "summer" },
          0xFFCC66, 0xFFFFFF, 255, FxNone, 128, 3000 },
        { "natureza", "Natureza", { "florest", "jardim", "arvor", "campo", "natur", "bosque", "prado", "selva",
                                    "forest", "garden", "tree", "field" },
          0x20C040, 0x80FF00, 180, FxNone, 128, 3000 },
        { "medo", "Medo", { "medo", "terror", "fantasm", "sombra", "monstr", "assombr", "arrepi", "horror", "ghost",
                            "fear", "scary", "shadow" },
          0x6000C0, 0x00FF60, 90, FxColorWave, 60, 2000 },
        { "perseguicao", "Perseguição", { "policia", "siren", "persegu", "fuga", "foge", "fugir", "assalt", "crime",
                                          "alarm", "police", "chase", "escape" },
          0xFF0000, 0x0000FF, 255, FxPolice, 170, 200 },
        { "magia", "Magia", { "magia", "magic", "sonho", "fada", "fantasi", "encant", "feitic", "milagre", "dream",
                              "fairy", "spell" },
          0x9900FF, 0x00FFFF, 200, FxRainbow, 60, 3000 },
        { "tensao", "Tensão", { "tensao", "suspens", "perig", "ameac", "discuss", "zang", "raiva", "guerra", "batalha",
                                "luta", "lutar", "grit", "tension", "danger", "anger", "fight", "war", "battle" },
          0xFF0000, 0xFF3300, 200, FxBreathe, 200, 1000 },
        { "final", "Final", { "fim", "final", "venia", "aplaus", "agradec", "the end", "curtain", "bow", "applause" },
          0xFFFFFF, 0xFFFFFF, 255, FxNone, 128, 1500 },
    };
    return list;
}

const Mood &neutralMood()
{
    static const Mood neutral = { "neutro", "Luz de cena", {}, 0xFFD9A0, 0xFFFFFF, 200, FxNone, 128, 2000 };
    return neutral;
}

const Mood *moodById(const QString &id)
{
    for (const Mood &m : moods())
        if (id == QLatin1String(m.id))
            return &m;
    return nullptr;
}

/* how many times each mood shows up in @a folded, and the words that matched */
QList<QPair<const Mood *, int>> scoreMoods(const QString &folded, QMap<const Mood *, QStringList> *words,
                                           QMap<const Mood *, int> *firstAt = nullptr)
{
    // " " + text + " " so "sol " or "dia " match whole words at the end too
    const QString text = " " + folded + " ";
    QList<QPair<const Mood *, int>> scores;
    for (const Mood &m : moods())
    {
        int count = 0;
        int first = -1;
        for (const QString &stem : m.stems)
        {
            // a stem must start a word
            int from = 0;
            while (true)
            {
                const int at = text.indexOf(stem, from);
                if (at < 0)
                    break;
                from = at + 1;
                if (at > 0 && text.at(at - 1).isLetter())
                    continue;
                count++;
                if (first < 0 || at < first)
                    first = at;
                if (words)
                {
                    // the whole word of the text, not just the stem
                    int end = at;
                    while (end < text.length() && (text.at(end).isLetter() || text.at(end) == '-'))
                        end++;
                    const QString word = text.mid(at, qMax(end - at, int(stem.trimmed().length()))).trimmed();
                    if (!(*words)[&m].contains(word) && (*words)[&m].count() < 3)
                        (*words)[&m] << word;
                }
            }
        }
        if (count > 0)
        {
            scores << qMakePair(&m, count);
            if (firstAt)
                (*firstAt)[&m] = first;
        }
    }
    // most matches first; on a tie the order of the table
    std::stable_sort(scores.begin(), scores.end(),
                     [](const QPair<const Mood *, int> &a, const QPair<const Mood *, int> &b)
                     { return a.second > b.second; });
    return scores;
}

ScriptLighting::Look lookFromMood(const Mood &m, const QString &title, int line, const QString &why)
{
    ScriptLighting::Look look;
    look.title = title;
    look.line = line;
    look.mood = QString::fromLatin1(m.id);
    look.color = QColor(m.color);
    look.alt = QColor(m.alt);
    look.level = m.level;
    look.effect = m.effect;
    look.speed = m.speed;
    look.fadeMs = m.fadeMs;
    look.reason = why;
    return look;
}

QString titleOf(const QString &text, int max = 40)
{
    QString t = text.simplified();
    t.remove(QRegularExpression("^[#*=\\-\\s]+"));
    if (t.length() > max)
        t = t.left(max - 1).trimmed() + QChar(0x2026);
    return t;
}

const QStringList &effectNames()
{
    static const QStringList names = { "none", "strobe", "breathe", "rainbow", "candle", "fire", "lightning",
                                       "police", "colorjump", "colorwave" };
    return names;
}
}

QString ScriptLighting::fold(const QString &text)
{
    const QString decomposed = text.toLower().normalized(QString::NormalizationForm_D);
    QString out;
    out.reserve(decomposed.size());
    for (const QChar &c : decomposed)
        if (c.category() != QChar::Mark_NonSpacing)
            out.append(c);
    return out;
}

QList<ScriptLighting::Scene> ScriptLighting::splitScenes(const QString &text)
{
    static const QRegularExpression heading(
        "^\\s*(#+\\s*\\S|(cena|acto|ato|quadro|parte|scene|act)\\b)", QRegularExpression::CaseInsensitiveOption);

    const QStringList lines = text.split(QRegularExpression("\\r?\\n"));
    QList<Scene> scenes;

    // 1. by headings
    for (int i = 0; i < lines.count(); i++)
    {
        if (heading.match(fold(lines.at(i))).hasMatch())
        {
            Scene s;
            s.title = titleOf(lines.at(i));
            s.line = i;
            scenes << s;
        }
        else if (!scenes.isEmpty())
        {
            scenes.last().text += lines.at(i) + "\n";
        }
    }
    if (!scenes.isEmpty())
        return scenes;

    // 2. by paragraphs
    QList<Scene> paragraphs;
    bool open = false;
    for (int i = 0; i < lines.count(); i++)
    {
        if (lines.at(i).trimmed().isEmpty())
        {
            open = false;
            continue;
        }
        if (!open)
        {
            Scene s;
            s.title = titleOf(lines.at(i));
            s.line = i;
            paragraphs << s;
            open = true;
        }
        paragraphs.last().text += lines.at(i) + "\n";
    }

    // no more than 12: neighbours are merged
    const int max = 12;
    if (paragraphs.count() <= max)
        return paragraphs;
    for (int g = 0; g < max; g++)
    {
        const int from = g * paragraphs.count() / max;
        const int to = (g + 1) * paragraphs.count() / max;
        Scene s = paragraphs.at(from);
        for (int i = from + 1; i < to; i++)
            s.text += paragraphs.at(i).text;
        scenes << s;
    }
    return scenes;
}

bool ScriptLighting::isPrompt(const QString &text)
{
    const QString t = text.trimmed();
    if (t.isEmpty() || t.length() > 300)
        return false;
    static const QRegularExpression heading(
        "^\\s*(#|(cena|acto|ato|quadro|scene|act)\\b)",
        QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);
    if (heading.match(fold(t)).hasMatch())
        return false;
    int lines = 0;
    for (const QString &l : t.split('\n'))
        if (!l.trimmed().isEmpty())
            lines++;
    return lines <= 3;
}

ScriptLighting::Look ScriptLighting::designScene(const Scene &scene)
{
    // the heading counts twice: "CENA 3 - A tempestade"
    const QString folded = fold(scene.title + " " + scene.title + " " + scene.text);
    QMap<const Mood *, QStringList> words;
    const auto scores = scoreMoods(folded, &words);
    if (scores.isEmpty())
        return lookFromMood(neutralMood(), scene.title, scene.line,
                            QObject::tr("Sem pistas no texto: luz de cena branca quente"));

    const Mood *m = scores.first().first;
    return lookFromMood(*m, scene.title, scene.line,
                        QObject::tr("%1 (palavras: %2)").arg(QString::fromUtf8(m->label), words.value(m).join(", ")));
}

QList<ScriptLighting::Look> ScriptLighting::designScript(const QString &text)
{
    QList<Look> looks;
    for (const Scene &s : splitScenes(text))
        looks << designScene(s);
    return looks;
}

QList<ScriptLighting::Look> ScriptLighting::designPrompt(const QString &prompt)
{
    const QString folded = fold(prompt);

    int count = 5;
    static const QRegularExpression countRe("(\\d+)\\s*(cenas|cena|scenes|partes|momentos|quadros|actos|atos)");
    const QRegularExpressionMatch cm = countRe.match(folded);
    if (cm.hasMatch())
        count = qBound(1, cm.captured(1).toInt(), 12);

    // the moods in the order the prompt names them: "começa alegre e acaba triste"
    QMap<const Mood *, QStringList> words;
    QMap<const Mood *, int> firstAt;
    const auto scores = scoreMoods(folded, &words, &firstAt);
    QList<const Mood *> order;
    for (const auto &s : scores)
        order << s.first;
    std::sort(order.begin(), order.end(), [&firstAt](const Mood *a, const Mood *b)
              { return firstAt.value(a) < firstAt.value(b); });
    if (order.isEmpty())
        order << &neutralMood();

    const Mood *tension = moodById("tensao");
    QList<Look> looks;
    for (int i = 0; i < count; i++)
    {
        const double t = count > 1 ? double(i) / double(count - 1) : 0.0;
        // each named mood gets its stretch of the show
        const Mood *m = order.at(qMin(int(order.count()) - 1, int(t * order.count())));
        QString title;
        Look look = lookFromMood(*m, QString(), -1, QString());

        if (i == 0 && count > 2)
        {
            title = QObject::tr("Abertura");
            look.level = qMax(40, m->level * 6 / 10);
            look.fadeMs = qMax(look.fadeMs, 4000);
            if (look.effect == FxColorJump || look.effect == FxPolice || look.effect == FxStrobe)
                look.effect = FxBreathe;
            look.reason = QObject::tr("%1, suave para começar").arg(QString::fromUtf8(m->label));
        }
        else if (i == count - 1 && count > 2)
        {
            title = QObject::tr("Final");
            look.level = qMax(30, m->level / 3);
            look.effect = FxNone;
            look.fadeMs = 6000;
            look.reason = QObject::tr("%1 a apagar devagar").arg(QString::fromUtf8(m->label));
        }
        else if (count > 3 && i == qRound((count - 1) * 0.75))
        {
            // the climax: the same mood at full, or tension when it is a calm one
            title = QObject::tr("Clímax");
            if (m->effect == FxNone || m->effect == FxBreathe || m->effect == FxCandle)
            {
                const Mood *c = order.count() > 1 && order.last() != m ? order.last() : tension;
                look = lookFromMood(*c, QString(), -1, QString());
            }
            look.level = 255;
            look.speed = qMin(255, look.speed + 60);
            look.fadeMs = 300;
            look.reason = QObject::tr("O ponto mais forte: %1 a fundo").arg(QString::fromUtf8(
                moodById(look.mood) ? moodById(look.mood)->label : m->label));
        }
        else
        {
            title = QObject::tr("Cena %1").arg(i + 1);
            look.reason = words.value(m).isEmpty()
                ? QString::fromUtf8(m->label)
                : QObject::tr("%1 (palavras: %2)").arg(QString::fromUtf8(m->label), words.value(m).join(", "));
        }
        look.title = QObject::tr("%1 · %2").arg(i + 1).arg(title);
        looks << look;
    }
    return looks;
}

QList<ScriptLighting::Look> ScriptLighting::design(const QString &text)
{
    return isPrompt(text) ? designPrompt(text) : designScript(text);
}

QJsonObject ScriptLighting::toJson(const QList<Look> &looks, const QString &source)
{
    QJsonArray scenes;
    for (const Look &l : looks)
    {
        QJsonObject o;
        o["title"] = l.title;
        o["line"] = l.line;
        o["mood"] = l.mood;
        o["color"] = l.color.name().mid(1);
        o["alt"] = (l.alt.isValid() ? l.alt : l.color).name().mid(1);
        o["level"] = l.level;
        o["effect"] = l.effect;
        o["speed"] = l.speed;
        o["fade"] = l.fadeMs;
        o["reason"] = l.reason;
        scenes.append(o);
    }
    QJsonObject root;
    root["source"] = source;
    root["scenes"] = scenes;
    return root;
}

QByteArray ScriptLighting::buildClaudeRequest(const QString &text, const QString &model)
{
    // the lines are numbered so the answer can say where each scene starts
    QString numbered;
    const QStringList lines = text.left(30000).split(QRegularExpression("\\r?\\n"));
    for (int i = 0; i < lines.count(); i++)
        numbered += QString("%1| %2\n").arg(i).arg(lines.at(i));

    const QString system = QStringLiteral(
        "You are the lighting designer of a small theatre or party. The rig is a few RGB/RGBW LED pars "
        "(no moving heads). Read the script (lines are numbered \"N| text\") or the short brief, split it into "
        "scenes (at most 12) and design one look per scene that fits its mood and helps the story. "
        "Answer ONLY with JSON, no prose: {\"scenes\":[{\"title\":\"short title in European Portuguese\","
        "\"line\":first line number of the scene or -1 for a brief,\"color\":\"rrggbb\",\"alt\":\"rrggbb\" "
        "(second colour for every other par, can equal color),\"level\":0-100,\"effect\":one of "
        "none|strobe|breathe|rainbow|candle|fire|lightning|police|colorjump|colorwave,\"speed\":0-100,"
        "\"fade\":seconds 0-10,\"reason\":\"one short sentence in European Portuguese\"}]}. "
        "Use saturated colours (RGB LEDs), keep strobe for short peaks, give quiet scenes slow fades.");

    QJsonObject msg;
    msg["role"] = "user";
    msg["content"] = numbered;
    QJsonObject root;
    root["model"] = model;
    root["max_tokens"] = 4000;
    root["system"] = system;
    root["messages"] = QJsonArray({ msg });
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QList<ScriptLighting::Look> ScriptLighting::parseClaudeResponse(const QByteArray &body, QString *error)
{
    QList<Look> looks;
    const QJsonObject root = QJsonDocument::fromJson(body).object();
    if (root.contains("error"))
    {
        if (error)
            *error = root.value("error").toObject().value("message").toString();
        return looks;
    }
    QString text;
    for (const QJsonValue &c : root.value("content").toArray())
        if (c.toObject().value("type").toString() == "text")
            text += c.toObject().value("text").toString();

    const int a = text.indexOf('{');
    const int b = text.lastIndexOf('}');
    const QJsonObject answer = a >= 0 && b > a ? QJsonDocument::fromJson(text.mid(a, b - a + 1).toUtf8()).object()
                                               : QJsonObject();
    const QJsonArray scenes = answer.value("scenes").toArray();
    if (scenes.isEmpty())
    {
        if (error)
            *error = QObject::tr("A resposta da IA não trouxe cenas");
        return looks;
    }
    for (const QJsonValue &v : scenes)
    {
        const QJsonObject o = v.toObject();
        Look l;
        l.title = titleOf(o.value("title").toString(), 60);
        l.line = o.value("line").toInt(-1);
        l.mood = "ia";
        l.color = QColor("#" + o.value("color").toString().remove('#'));
        if (!l.color.isValid())
            l.color = QColor(neutralMood().color);
        l.alt = QColor("#" + o.value("alt").toString().remove('#'));
        if (!l.alt.isValid())
            l.alt = l.color;
        l.level = qBound(0, qRound(o.value("level").toDouble(80) * 2.55), 255);
        l.effect = qMax(0, int(effectNames().indexOf(o.value("effect").toString().toLower())));
        l.speed = qBound(0, qRound(o.value("speed").toDouble(50) * 2.55), 255);
        l.fadeMs = qBound(0, qRound(o.value("fade").toDouble(2) * 1000), 10000);
        l.reason = o.value("reason").toString().left(200);
        looks << l;
    }
    return looks;
}

/*********************************************************************
 * ScriptDesignJob
 *********************************************************************/

#define SETTINGS_API_KEY  "sceneassistant/apikey"
#define SETTINGS_MODEL    "sceneassistant/model"

ScriptDesignJob::ScriptDesignJob(QObject *parent)
    : QObject(parent)
{
}

QString ScriptDesignJob::apiKey()
{
    return QSettings().value(SETTINGS_API_KEY).toString().trimmed();
}

QString ScriptDesignJob::model()
{
    const QString m = QSettings().value(SETTINGS_MODEL).toString().trimmed();
    return m.isEmpty() ? QStringLiteral("claude-sonnet-5-5") : m;
}

bool ScriptDesignJob::start(const QString &text, QString *error)
{
    if (apiKey().isEmpty())
    {
        if (error)
            *error = tr("Não há chave da API da Claude: põe-na no Assistente de Cenas do QLC+ (menu Assistant).");
        return false;
    }
    if (m_reply != nullptr)
    {
        if (error)
            *error = tr("A IA ainda está a pensar no pedido anterior");
        return false;
    }
    if (m_network == nullptr)
        m_network = new QNetworkAccessManager(this);

    QNetworkRequest req{QUrl("https://api.anthropic.com/v1/messages")};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("x-api-key", apiKey().toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");
    req.setTransferTimeout(90000);

    m_result = QJsonObject{ { "pending", true }, { "source", "ai" } };
    m_reply = m_network->post(req, ScriptLighting::buildClaudeRequest(text, model()));
    connect(m_reply, &QNetworkReply::finished, this, &ScriptDesignJob::slotFinished);
    return true;
}

QJsonObject ScriptDesignJob::result() const
{
    return m_result;
}

void ScriptDesignJob::slotFinished()
{
    QNetworkReply *reply = m_reply;
    m_reply = nullptr;
    if (reply == nullptr)
        return;
    const QByteArray body = reply->readAll();
    const QString networkError = reply->error() != QNetworkReply::NoError && body.isEmpty()
                                 ? reply->errorString() : QString();
    reply->deleteLater();

    QString error = networkError;
    QList<ScriptLighting::Look> looks;
    if (error.isEmpty())
        looks = ScriptLighting::parseClaudeResponse(body, &error);
    m_result = ScriptLighting::toJson(looks, "ai");
    if (!error.isEmpty())
        m_result["error"] = error;
    emit finished();
}
