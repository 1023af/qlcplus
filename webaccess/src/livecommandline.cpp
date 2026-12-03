/*
  Q Light Controller Plus
  livecommandline.cpp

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

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <cmath>

#include "livecommandline.h"
#include "webaccesslive.h"
#include "fixturegroup.h"
#include "function.h"
#include "fixture.h"
#include "inputoutputmap.h"
#include "doc.h"

#define KEY_MACROS   "live.macros"
#define KEY_MEMORIES "live.mem"

namespace
{
/* canonical keyword -> words and aliases (already lower case, no accents) */
const QList<QPair<QString, QStringList>> &keywordTable()
{
    static const QList<QPair<QString, QStringList>> table = {
        { "FIXTURE",   { "fixture", "fixtures", "fix", "f", "luz", "luzes" } },
        { "GROUP",     { "group", "grp", "g", "grupo" } },
        { "SELECTION", { "selection", "sel", "selecao" } },
        { "THRU",      { "thru", "through", "t", "ate", ">" } },
        { "AT",        { "at", "@", "a" } },
        { "FULL",      { "full", "cheio", "max" } },
        { "ZERO",      { "zero", "out" } },
        { "COLOR",     { "color", "colour", "col", "cor" } },
        { "EFFECT",    { "effect", "fx", "efeito" } },
        { "POSITION",  { "position", "pos", "posicao" } },
        { "CLEAR",     { "clear", "limpar", "c!" } },
        { "CLEARALL",  { "clearall", "limpartudo" } },
        { "OFF",       { "off", "desligar" } },
        { "RELEASE",   { "release", "largar", "devolver" } },
        { "BLACKOUT",  { "blackout", "bo" } },
        { "GO",        { "go", "go+" } },
        { "BACK",      { "go-", "back", "voltar" } },
        { "GOTO",      { "goto", "irpara" } },
        { "CUE",       { "cue", "deixa" } },
        { "STORE",     { "store", "gravar", "rec", "record" } },
        { "SCENE",     { "scene", "cena" } },
        { "MEMORY",    { "memory", "memoria", "preset", "mem" } },
        { "PARK",      { "park" } },
        { "UNPARK",    { "unpark" } },
        { "MACRO",     { "macro", "m" } },
        { "SET",       { "set", "var" } },
        { "FADE",      { "fade", "transicao", "tempo" } },
        { "MASTER",    { "master", "gm", "grandmaster" } },
        { "HIGHLIGHT", { "highlight", "localizar", "locate" } },
        { "ON",        { "on", "ligar" } },
        { "DELETE",    { "delete", "apagar", "del" } },
        { "HELP",      { "help", "ajuda", "?" } },
        { "EMERGENCY", { "emergency", "emergencia", "sala", "houselight" } },
        { "ALL",       { "all", "todas", "tudo" } },
        { "EXECUTOR",  { "executor", "exec", "ex", "executores" } },
        { "BPM",       { "bpm" } },
        { "SYNC",      { "sync", "ritmo" } },
        { "AUTO",      { "auto", "autopilot", "piloto" } },
        { "DROP",      { "drop" } },
        { "NEXT",      { "next", "proximo", "seguinte" } },
        { "PLUS",      { "+" } },
        { "MINUS",     { "-" } },
        { "EQUALS",    { "=" } },
    };
    return table;
}

/* 0..100 % <-> 0..255, exact at the ends and at 50 % = 128 */
int toLevel(int percent) { return int(std::lround(percent * 255.0 / 100.0)); }
int toPercent(int level) { return int(std::lround(level * 100.0 / 255.0)); }

QString plain(const QString &word)
{
    // lower case, no accents: "Até" -> "ate", "Memória" -> "memoria"
    const QString d = word.toLower().normalized(QString::NormalizationForm_D);
    QString out;
    for (const QChar &c : d)
        if (c.category() != QChar::Mark_NonSpacing)
            out.append(c);
    return out;
}

const QList<QPair<QStringList, QColor>> &colorTable()
{
    static const QList<QPair<QStringList, QColor>> table = {
        { { "red", "vermelho", "vermelha" },           QColor(255, 0, 0) },
        { { "orange", "laranja" },                      QColor(255, 153, 0) },    // QLC+ palette
        { { "amber", "ambar" },                         QColor(255, 160, 0) },
        { { "yellow", "amarelo", "amarela" },           QColor(255, 255, 0) },
        { { "green", "verde" },                         QColor(0, 255, 0) },
        { { "cyan", "ciano" },                          QColor(0, 255, 255) },
        { { "blue", "azul" },                           QColor(0, 0, 255) },
        { { "purple", "roxo", "roxa", "violeta" },      QColor(153, 0, 255) },
        { { "magenta" },                                QColor(255, 0, 255) },
        { { "pink", "rosa" },                           QColor(255, 64, 128) },
        { { "white", "branco", "branca" },              QColor(255, 255, 255) },
        { { "warm", "quente" },                         QColor(255, 192, 128) },
        { { "cold", "cool", "frio", "fria" },           QColor(190, 215, 255) },
    };
    return table;
}

const QList<QPair<QStringList, int>> &effectTable()
{
    static const QList<QPair<QStringList, int>> table = {
        { { "none", "nenhum", "off", "parar" },          WebAccessLive::FxNone },
        { { "strobe", "estrobo" },                      WebAccessLive::FxStrobe },
        { { "breathe", "respirar", "pulse", "pulso" },  WebAccessLive::FxBreathe },
        { { "rainbow", "arcoiris", "arco" },            WebAccessLive::FxRainbow },
        { { "candle", "vela" },                         WebAccessLive::FxCandle },
        { { "fire", "fogo" },                           WebAccessLive::FxFire },
        { { "lightning", "relampago", "trovoada" },     WebAccessLive::FxLightning },
        { { "police", "policia" },                      WebAccessLive::FxPolice },
        { { "colorjump", "saltar", "cores" },            WebAccessLive::FxColorJump },
        { { "colorwave", "ondacor", "onda" },            WebAccessLive::FxColorWave },
    };
    return table;
}

const QStringList &positionNames()
{
    static const QStringList names = { "home", "centro", "cima", "baixo", "esquerda", "direita", "leque" };
    return names;
}
}

LiveCommandLine::LiveCommandLine(Doc *doc, WebAccessLive *live)
    : m_doc(doc)
    , m_live(live)
{
}

QString LiveCommandLine::keyword(const QString &word)
{
    const QString w = plain(word);
    for (const auto &entry : keywordTable())
        if (entry.second.contains(w))
            return entry.first;
    return QString();
}

QStringList LiveCommandLine::help()
{
    return {
        "Fixture 1 Thru 4 At 50  — seleciona e põe a 50%",
        "Fixture 1 + 3 - 2 At Full  — soma e tira luzes",
        "Group 1 At 80  ·  Fixture \"Par 1\" At 30",
        "At 70  ·  At +10  ·  At -10  — na seleção atual",
        "Color Red  ·  Color #ff8800  ·  Cor Azul",
        "Effect Fire 60  — efeito com velocidade em %",
        "Position Home  ·  Position Cima",
        "Clear  — limpa a seleção  ·  ClearAll — larga tudo",
        "Off  — larga as luzes selecionadas  ·  Release — larga o Live todo",
        "Blackout  ·  Blackout On  ·  Master 80",
        "Emergency  ·  Emergency Off  — luz de sala: tudo a branco 100%",
        "All At 60  — acende todas as luzes a 60%  ·  All At 0 — devolve ao show",
        "Executor 3 At 50  ·  Executor 3 Go  ·  Executor 3 Off  ·  Executor 2.4 At Full (página 2)",
        "Bpm 120  — muda o ritmo  ·  Sync On / Sync Off — efeitos das luzes ao ritmo",
        "Auto On 8 Festa  ·  Auto Next  ·  Auto Off  — piloto automático (muda de look a cada 8 compassos)",
        "Drop  — tudo a fundo uma batida e look novo",
        "Go  ·  Go-  ·  Goto Cue 5",
        "Store Cue 5 \"Abertura\"  ·  Store Scene \"Final\"  ·  Store Memory \"Azul\"",
        "Memory 2  ·  Memory \"Azul\"  — chama uma memória",
        "Park  ·  Unpark  — congela/descongela as luzes selecionadas",
        "Fade 2  — transição de 2 s nas Luzes",
        "Macro 1 = Fixture 1 Thru 3 At Full; Color Red  ·  Macro 1  ·  Macro Delete 1",
        "Set $nivel = 60  ·  Fixture 1 At $nivel",
        "Highlight  ·  Highlight Off  — localizar a seleção",
        "Vários comandos de uma vez: separa com ;",
    };
}

/*********************************************************************
 * Tokens
 *********************************************************************/

QList<LiveCommandLine::Token> LiveCommandLine::tokenize(const QString &line, QString &error)
{
    QList<Token> tokens;
    int i = 0;
    const int n = line.size();
    while (i < n)
    {
        const QChar c = line.at(i);
        if (c.isSpace())
        {
            i++;
            continue;
        }
        if (c == '"' || c == QChar(0x201C) || c == QChar(0x201D))
        {
            int j = i + 1;
            while (j < n && line.at(j) != '"' && line.at(j) != QChar(0x201D) && line.at(j) != QChar(0x201C))
                j++;
            if (j >= n)
            {
                error = QObject::tr("Falta fechar as aspas");
                return {};
            }
            tokens.append({ Text, line.mid(i + 1, j - i - 1), QString() });
            i = j + 1;
            continue;
        }
        if (c == '@' || c == '=' || c == ';')
        {
            tokens.append({ Symbol, QString(c), c == '@' ? "AT" : (c == '=' ? "EQUALS" : "SEMI") });
            i++;
            continue;
        }
        if ((c == '+' || c == '-') && !(i + 1 < n && line.at(i + 1).isDigit() &&
                                        !tokens.isEmpty() && tokens.last().key == "AT"))
        {
            // "Go+" / "Go-" are words; "+ 3" adds; "At +10" is a relative value
            tokens.append({ Symbol, QString(c), c == '+' ? "PLUS" : "MINUS" });
            i++;
            continue;
        }
        int j = i;
        while (j < n && !line.at(j).isSpace() && line.at(j) != '"' && line.at(j) != '@' &&
               line.at(j) != '=' && line.at(j) != ';')
        {
            // "go+"/"go-": keep the sign with the word; otherwise a sign ends it
            if ((line.at(j) == '+' || line.at(j) == '-') && j > i &&
                !(plain(line.mid(i, j - i)) == "go"))
                break;
            j++;
        }
        const QString word = line.mid(i, j - i);
        QString num = word;
        num.replace(',', '.');
        bool isNum = false;
        num.toDouble(&isNum);
        if (isNum)
            tokens.append({ Number, num, QString() });
        else
            tokens.append({ Word, word, keyword(word) });
        i = j;
    }
    return tokens;
}

QString LiveCommandLine::substituteVariables(const QString &line, QString &error) const
{
    // "$name" -> its value; a "Set $name = ..." keeps the name being set
    static const QRegularExpression re("\\$([A-Za-z_][A-Za-z0-9_]*)");
    QString out;
    int last = 0;
    const bool isSet = plain(line.trimmed()).startsWith("set ") || plain(line.trimmed()).startsWith("var ");
    auto it = re.globalMatch(line);
    bool first = true;
    while (it.hasNext())
    {
        const QRegularExpressionMatch m = it.next();
        out += line.mid(last, m.capturedStart() - last);
        const QString name = m.captured(1).toLower();
        if (isSet && first)
            out += m.captured(0);
        else if (m_variables.contains(name))
            out += m_variables.value(name);
        else
        {
            error = QObject::tr("A variável $%1 não existe (cria com Set $%1 = valor)").arg(name);
            return QString();
        }
        first = false;
        last = m.capturedEnd();
    }
    out += line.mid(last);
    return out;
}

/*********************************************************************
 * Selection and values
 *********************************************************************/

bool LiveCommandLine::fixtureByToken(const Token &tok, quint32 &id, QString &error) const
{
    if (tok.type == Number)
    {
        const int number = int(std::lround(tok.text.toDouble()));
        Fixture *fxi = number >= 1 ? m_doc->fixture(quint32(number - 1)) : nullptr;
        if (fxi == nullptr)
        {
            error = QObject::tr("Não existe a luz %1").arg(tok.text);
            return false;
        }
        id = fxi->id();
        return true;
    }
    if (tok.type == Text || tok.type == Word)
    {
        for (Fixture *fxi : m_doc->fixtures())
        {
            if (plain(fxi->name()) == plain(tok.text))
            {
                id = fxi->id();
                return true;
            }
        }
        error = QObject::tr("Não existe a luz \"%1\"").arg(tok.text);
        return false;
    }
    error = QObject::tr("Esperava o número ou o nome de uma luz");
    return false;
}

bool LiveCommandLine::groupByToken(const Token &tok, QList<quint32> &ids, QString &error) const
{
    FixtureGroup *grp = nullptr;
    if (tok.type == Number)
    {
        const int number = int(std::lround(tok.text.toDouble()));
        grp = number >= 1 ? m_doc->fixtureGroup(quint32(number - 1)) : nullptr;
    }
    else
    {
        for (FixtureGroup *g : m_doc->fixtureGroups())
            if (plain(g->name()) == plain(tok.text))
                grp = g;
    }
    if (grp == nullptr)
    {
        error = QObject::tr("Não existe o grupo %1").arg(tok.text);
        return false;
    }
    for (quint32 id : grp->fixtureList())
        if (!ids.contains(id))
            ids.append(id);
    return true;
}

bool LiveCommandLine::parseSelection(const QList<Token> &t, int &i, bool group,
                                     QList<quint32> &ids, QString &error) const
{
    // <item> [Thru <item>] { (+|-) [Fixture|Group] <item> [Thru <item>] }
    bool adding = true;
    bool expectItem = true;
    while (i < t.count())
    {
        const Token &tok = t.at(i);
        if (expectItem)
        {
            if (tok.key == "FIXTURE") { group = false; i++; continue; }
            if (tok.key == "GROUP") { group = true; i++; continue; }
            if (tok.type != Number && tok.type != Text && !(tok.type == Word && tok.key.isEmpty()))
            {
                error = group ? QObject::tr("Falta o número do grupo") : QObject::tr("Falta o número da luz");
                return false;
            }
            QList<quint32> items;
            if (group)
            {
                if (!groupByToken(tok, items, error))
                    return false;
                i++;
            }
            else
            {
                quint32 from = 0;
                if (!fixtureByToken(tok, from, error))
                    return false;
                i++;
                if (i < t.count() && t.at(i).key == "THRU")
                {
                    i++;
                    if (i >= t.count())
                    {
                        error = QObject::tr("Falta o fim do intervalo depois de Thru");
                        return false;
                    }
                    quint32 to = 0;
                    if (!fixtureByToken(t.at(i), to, error))
                        return false;
                    i++;
                    const quint32 lo = qMin(from, to), hi = qMax(from, to);
                    for (quint32 id = lo; id <= hi; id++)
                        if (m_doc->fixture(id) != nullptr)
                            items.append(id);
                    if (to < from)
                        std::reverse(items.begin(), items.end());
                }
                else
                {
                    items.append(from);
                }
            }
            for (quint32 id : items)
            {
                if (adding && !ids.contains(id))
                    ids.append(id);
                else if (!adding)
                    ids.removeAll(id);
            }
            expectItem = false;
            continue;
        }
        if (tok.key == "PLUS" || tok.key == "MINUS")
        {
            adding = tok.key == "PLUS";
            expectItem = true;
            i++;
            continue;
        }
        break;
    }
    if (expectItem)
    {
        error = QObject::tr("A seleção está incompleta");
        return false;
    }
    return true;
}

bool LiveCommandLine::parseValue(const QList<Token> &t, int &i, int &value, bool &relative, QString &error)
{
    relative = false;
    if (i >= t.count())
    {
        error = QObject::tr("Falta o valor depois de At (0 a 100, Full)");
        return false;
    }
    const Token &tok = t.at(i);
    if (tok.key == "FULL") { value = 100; i++; return true; }
    if (tok.key == "ZERO" || tok.key == "OFF") { value = 0; i++; return true; }
    if (tok.type == Number)
    {
        const QString text = tok.text;
        relative = text.startsWith('+') || text.startsWith('-');
        const double v = text.toDouble();
        if (!relative && (v < 0 || v > 100))
        {
            error = QObject::tr("O valor vai de 0 a 100");
            return false;
        }
        value = int(std::lround(v));
        i++;
        return true;
    }
    error = QObject::tr("\"%1\" não é um valor (usa 0 a 100 ou Full)").arg(tok.text);
    return false;
}

bool LiveCommandLine::colorByWord(const QString &word, QColor &color)
{
    if (word.startsWith('#'))
    {
        color = QColor(word);
        return color.isValid();
    }
    const QString w = plain(word);
    for (const auto &entry : colorTable())
    {
        if (entry.first.contains(w))
        {
            color = entry.second;
            return true;
        }
    }
    return false;
}

int LiveCommandLine::effectByWord(const QString &word)
{
    const QString w = plain(word);
    for (const auto &entry : effectTable())
        if (entry.first.contains(w))
            return entry.second;
    return -1;
}

QString LiveCommandLine::idList(const QList<quint32> &ids) const
{
    QStringList list;
    for (quint32 id : ids)
        list << QString::number(id);
    return list.join(',');
}

QString LiveCommandLine::describe(const QList<quint32> &ids) const
{
    QStringList names;
    for (quint32 id : ids)
    {
        Fixture *fxi = m_doc->fixture(id);
        if (fxi != nullptr)
            names << QString("%1 %2").arg(id + 1).arg(fxi->name());
        if (names.count() == 6 && ids.count() > 6)
        {
            names << QObject::tr("+%1").arg(ids.count() - 6);
            break;
        }
    }
    return names.join(", ");
}

/*********************************************************************
 * Macros and memories (project data)
 *********************************************************************/

QMap<QString, QString> LiveCommandLine::macros() const
{
    QMap<QString, QString> map;
    const QJsonObject o = QJsonDocument::fromJson(m_doc->extraData(KEY_MACROS).toUtf8()).object();
    for (auto it = o.begin(); it != o.end(); ++it)
        map.insert(it.key(), it.value().toString());
    return map;
}

void LiveCommandLine::setMacros(const QMap<QString, QString> &map)
{
    QJsonObject o;
    for (auto it = map.cbegin(); it != map.cend(); ++it)
        o.insert(it.key(), it.value());
    m_doc->setExtraData(KEY_MACROS, map.isEmpty() ? QString()
                                                  : QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));
}

LiveCommandLine::Result LiveCommandLine::storeMemory(const QString &name)
{
    Result r;
    QJsonObject fx;
    for (Fixture *fxi : m_doc->fixtures())
    {
        const quint32 id = fxi->id();
        const QColor c = m_live->m_colors.value(id);
        const int level = m_live->m_levels.contains(id) ? int(m_live->m_levels.value(id)) : -1;
        const QPair<int, int> effect = m_live->m_effects.value(id, qMakePair(int(WebAccessLive::FxNone), 128));
        if (!c.isValid() && level < 0 && effect.first == WebAccessLive::FxNone)
            continue;
        fx.insert(QString::number(id), QJsonArray{ c.isValid() ? c.name().mid(1) : QString("-"),
                                                   level, effect.first, effect.second });
    }
    if (fx.isEmpty())
    {
        r.ok = false;
        r.message = QObject::tr("Não há nada para guardar: dá cor ou intensidade a alguma luz primeiro");
        return r;
    }
    QJsonObject root = QJsonDocument::fromJson(m_doc->extraData(KEY_MEMORIES).toUtf8()).object();
    QJsonArray list = root.value("list").toArray();
    const QString finalName = name.isEmpty() ? QObject::tr("Look %1").arg(list.count() + 1) : name.left(40);
    list.append(QJsonObject{ { "name", finalName }, { "fx", fx } });
    root.insert("list", list);
    m_doc->setExtraData(KEY_MEMORIES, QString::fromUtf8(QJsonDocument(root).toJson(QJsonDocument::Compact)));
    r.message = QObject::tr("Memória %1 \"%2\" guardada (%3 luzes)").arg(list.count()).arg(finalName).arg(fx.count());
    return r;
}

LiveCommandLine::Result LiveCommandLine::recallMemory(const Token &which)
{
    Result r;
    const QJsonArray list = QJsonDocument::fromJson(m_doc->extraData(KEY_MEMORIES).toUtf8())
                                .object().value("list").toArray();
    int index = -1;
    if (which.type == Number)
        index = int(std::lround(which.text.toDouble())) - 1;
    else
        for (int k = 0; k < list.count(); k++)
            if (plain(list.at(k).toObject().value("name").toString()) == plain(which.text))
                index = k;
    if (index < 0 || index >= list.count())
    {
        r.ok = false;
        r.message = QObject::tr("Não existe a memória %1 (há %2)").arg(which.text).arg(list.count());
        return r;
    }
    const QJsonObject mem = list.at(index).toObject();
    const QJsonObject fx = mem.value("fx").toObject();
    for (Fixture *fxi : m_doc->fixtures())
    {
        const QString id = QString::number(fxi->id());
        if (fx.contains(id))
        {
            const QJsonArray v = fx.value(id).toArray();
            const QString hex = v.at(0).toString();
            m_live->handleCommand({ "fxset", id, "look", hex == "-" ? QString("off") : hex,
                                    QString::number(v.at(1).toInt(-1)), QString::number(v.at(2).toInt()),
                                    QString::number(v.at(3).toInt(128)) });
        }
        else
        {
            m_live->handleCommand({ "fxset", id, "release" });
        }
    }
    r.message = QObject::tr("Memória %1 \"%2\"").arg(index + 1).arg(mem.value("name").toString());
    return r;
}

/*********************************************************************
 * Execution
 *********************************************************************/

LiveCommandLine::Result LiveCommandLine::execute(const QString &line)
{
    Result total;
    QString error;
    const QString text = substituteVariables(line, error);
    if (!error.isEmpty())
        return { false, error };

    const QList<Token> tokens = tokenize(text, error);
    if (!error.isEmpty())
        return { false, error };

    // split on ';' and run each command
    QList<Token> current;
    QStringList messages;
    auto run = [&]()
    {
        if (current.isEmpty())
            return true;
        Result r = executeOne(current, 0);
        messages << r.message;
        current.clear();
        if (!r.ok)
        {
            total.ok = false;
            return false;
        }
        return true;
    };
    // "Macro 1 = a; b" keeps its ';' inside the definition
    if (tokens.count() >= 3 && tokens.at(0).key == "MACRO" && tokens.at(2).key == "EQUALS")
    {
        Result r = executeOne(tokens, 0);
        return r;
    }
    for (const Token &tok : tokens)
    {
        if (tok.key == "SEMI")
        {
            if (!run())
                break;
            continue;
        }
        current.append(tok);
    }
    if (total.ok)
        run();
    messages.removeAll(QString());
    total.message = messages.join(" · ");
    if (total.message.isEmpty())
        total.message = QObject::tr("Nada para fazer");
    return total;
}

LiveCommandLine::Result LiveCommandLine::executeOne(const QList<Token> &t, int depth)
{
    Result r;
    QString error;
    auto fail = [&r](const QString &msg) { r.ok = false; r.message = msg; return r; };
    QStringList done;
    int i = 0;

    if (t.isEmpty())
        return r;

    const QString first = t.at(0).key;

    /* ---------------- commands that are not about the selection ---------------- */
    if (first == "HELP")
    {
        r.message = help().join("\n");
        return r;
    }
    if (first == "CLEAR")
    {
        m_selection.clear();
        r.message = QObject::tr("Seleção limpa");
        return r;
    }
    if (first == "CLEARALL" || (first == "RELEASE" && t.count() == 1))
    {
        m_selection.clear();
        for (const auto &key : std::as_const(m_parked))
            m_live->handleCommand({ "channel", QString::number(key.first), QString::number(key.second), "-1" });
        m_parked.clear();
        m_live->handleCommand({ "giveback" });
        r.message = QObject::tr("Live largado: as luzes voltam ao show");
        return r;
    }
    if (first == "BLACKOUT")
    {
        if (t.count() > 1 && (t.at(1).key == "ON" || t.at(1).key == "OFF"))
            m_live->handleCommand({ "blackout", t.at(1).key == "ON" ? "1" : "0" });
        else
            m_live->handleCommand({ "blackoutToggle" });
        r.message = m_doc->inputOutputMap()->blackout() ? QObject::tr("Blackout LIGADO")
                                                        : QObject::tr("Blackout desligado");
        return r;
    }
    if (first == "ALL")
    {
        // All At 60: every fixture lit at 60 %; All At 0 gives them back to the show
        i = 1;
        if (i < t.count() && t.at(i).key == "AT")
            i++;
        int value = 0;
        bool relative = false;
        if (!parseValue(t, i, value, relative, error))
            return fail(error);
        if (relative)
            return fail(QObject::tr("All aceita só valores de 0 a 100"));
        m_live->handleCommand({ "alllevel", QString::number(toLevel(value)) });
        r.message = value > 0 ? QObject::tr("Todas as luzes a %1%").arg(value)
                              : QObject::tr("Todas as luzes devolvidas ao show");
        return r;
    }
    if (first == "BPM")
    {
        if (t.count() < 2 || t.at(1).type != Number)
            return fail(QObject::tr("Bpm precisa do ritmo (ex.: Bpm 120)"));
        const int bpm = qBound(20, int(std::lround(t.at(1).text.toDouble())), 300);
        m_live->handleCommand({ "bpm", QString::number(bpm) });
        r.message = QObject::tr("Ritmo a %1 BPM").arg(bpm);
        return r;
    }
    if (first == "SYNC")
    {
        const bool off = t.count() > 1 && t.at(1).key == "OFF";
        m_live->handleCommand({ "fxsync", off ? "0" : "1" });
        r.message = off ? QObject::tr("Efeitos das luzes com a velocidade própria")
                        : QObject::tr("Efeitos das luzes ao ritmo (%1 BPM)")
                              .arg(m_doc->inputOutputMap()->bpmNumber());
        return r;
    }
    if (first == "AUTO")
    {
        // Auto / Auto On 8 / Auto On 4 Calmo / Auto Off / Auto Next
        QString state = m_live->autoActive() ? "off" : "on";
        int bars = 0;
        QString style;
        for (int k = 1; k < t.count(); k++)
        {
            const QString w = plain(t.at(k).text);
            if (t.at(k).key == "ON")
                state = "on";
            else if (t.at(k).key == "OFF")
                state = "off";
            else if (t.at(k).key == "NEXT" || t.at(k).key == "PLUS")
                state = "next";
            else if (t.at(k).type == Number)
                bars = t.at(k).text.toInt();
            else if (w == "festa" || w == "calmo" || w == "mix")
                style = w;
        }
        m_live->handleCommand({ "auto", state, QString::number(bars), style });
        if (state == "off")
            r.message = QObject::tr("Piloto automático desligado (fica o look atual)");
        else if (state == "next")
            r.message = QObject::tr("Look seguinte");
        else
            r.message = QObject::tr("Piloto automático ligado: muda de %1 em %1 compassos")
                            .arg(m_live->m_autoBars);
        return r;
    }
    if (first == "DROP")
    {
        m_live->handleCommand({ "build", "1" });
        m_live->handleCommand({ "build", "0" });
        r.message = QObject::tr("DROP!");
        return r;
    }
    if (first == "EXECUTOR")
    {
        // Executor 3 At 50 / Executor 3 Go / Executor 3 Off / Executor 2.4 At Full (page 2)
        if (t.count() < 3 || t.at(1).type != Number)
            return fail(QObject::tr("Diz o executor e o que fazer (ex.: Executor 3 At 50)"));
        const QString n = t.at(1).text;
        int page = 1;
        int slot = 0;
        if (n.contains('.'))
        {
            page = n.section('.', 0, 0).toInt();
            slot = n.section('.', 1, 1).toInt();
        }
        else
            slot = n.toInt();
        const QJsonArray pages = QJsonDocument::fromJson(m_doc->extraData("live.exec").toUtf8())
                                     .object().value("pages").toArray();
        if (page < 1 || page > pages.count())
            return fail(QObject::tr("Não há página %1 de executores").arg(page));
        const QJsonArray slotList = pages.at(page - 1).toObject().value("slots").toArray();
        const QJsonObject ex = slot >= 1 && slot <= slotList.count() ? slotList.at(slot - 1).toObject()
                                                                   : QJsonObject();
        const QString type = ex.value("type").toString();
        if (type.isEmpty())
            return fail(QObject::tr("O executor %1 está vazio: escolhe o que ele toca na aba Executores").arg(n));
        const QString key = QString("%1:%2").arg(page - 1).arg(slot - 1);
        const QString ref = QString::number(ex.value("ref").toInt());
        const QString name = ex.value("name").toString();
        i = 2;
        if (t.at(i).key == "GO")
        {
            m_live->handleCommand({ "exgo", key, type, ref });
            r.message = QObject::tr("Executor %1 (%2): GO").arg(n, name);
            return r;
        }
        if (type == "cuelist")
            return fail(QObject::tr("O executor %1 é uma peça: usa Executor %1 Go").arg(n));
        int value = 0;
        bool relative = false;
        if (t.at(i).key == "OFF")
            i++;
        else
        {
            if (t.at(i).key == "AT")
                i++;
            if (!parseValue(t, i, value, relative, error))
                return fail(error);
        }
        int level = relative ? m_live->m_executors.value(key).level + toLevel(value) : toLevel(value);
        level = qBound(0, level, 255);
        m_live->handleCommand({ "exfader", key, type, ref, QString::number(level) });
        r.message = QObject::tr("Executor %1 (%2) a %3%").arg(n, name).arg(toPercent(level));
        return r;
    }
    if (first == "EMERGENCY")
    {
        const bool off = t.count() > 1 && t.at(1).key == "OFF";
        m_live->handleCommand({ "emergency", off ? "0" : "1" });
        r.message = off ? QObject::tr("Luz de sala desligada: de volta ao show")
                        : QObject::tr("LUZ DE SALA: todas as luzes a 100%");
        return r;
    }
    if (first == "MASTER")
    {
        i = 1;
        if (i < t.count() && t.at(i).key == "AT")
            i++;
        int value = 0;
        bool relative = false;
        if (!parseValue(t, i, value, relative, error))
            return fail(error);
        int gm = m_doc->inputOutputMap()->grandMasterValue();
        gm = relative ? gm + toLevel(value) : toLevel(value);
        m_live->handleCommand({ "gm", QString::number(qBound(0, gm, 255)) });
        r.message = QObject::tr("Dimmer geral a %1%").arg(toPercent(qBound(0, gm, 255)));
        return r;
    }
    if (first == "FADE")
    {
        if (t.count() < 2 || t.at(1).type != Number)
            return fail(QObject::tr("Fade precisa dos segundos (ex.: Fade 2)"));
        const int ms = int(std::lround(qBound(0.0, t.at(1).text.toDouble(), 60.0) * 1000));
        m_live->handleCommand({ "fxfade", QString::number(ms) });
        m_storeFadeMs = ms > 0 ? ms : m_storeFadeMs;
        r.message = QObject::tr("Transição de %1 s").arg(ms / 1000.0);
        return r;
    }
    if (first == "GO" || first == "BACK" || first == "GOTO")
    {
        const quint32 list = m_live->m_cueChaser;
        if (list == Function::invalidId() || m_doc->function(list) == nullptr)
            return fail(QObject::tr("Nenhuma peça ativa: escolhe uma no separador Teatro"));
        if (first == "GOTO")
        {
            i = 1;
            if (i < t.count() && t.at(i).key == "CUE")
                i++;
            if (i >= t.count())
                return fail(QObject::tr("Goto precisa do número da cue"));
            const QString reply = m_live->handleCommand({ "cuegotonum", QString::number(list), t.at(i).text });
            if (reply.startsWith("LIVE|cueerror"))
                return fail(QObject::tr("Não existe a cue %1").arg(t.at(i).text));
            r.message = QObject::tr("Cue %1").arg(t.at(i).text);
            return r;
        }
        m_live->handleCommand({ first == "GO" ? "cuego" : "cueback", QString::number(list) });
        r.message = first == "GO" ? QObject::tr("GO") : QObject::tr("BACK");
        return r;
    }
    if (first == "STORE")
    {
        i = 1;
        if (i >= t.count())
            return fail(QObject::tr("Store o quê? Store Cue 5 · Store Scene \"nome\" · Store Memory \"nome\""));
        const QString what = t.at(i).key;
        i++;
        if (what == "CUE")
        {
            const quint32 list = m_live->m_cueChaser;
            if (list == Function::invalidId() || m_doc->function(list) == nullptr)
                return fail(QObject::tr("Nenhuma peça ativa: escolhe ou cria uma no separador Teatro"));
            if (i >= t.count() || t.at(i).type != Number)
                return fail(QObject::tr("Store Cue precisa do número (ex.: Store Cue 5)"));
            const QString number = t.at(i).text;
            i++;
            QString label;
            int fadeMs = m_storeFadeMs;
            while (i < t.count())
            {
                if (t.at(i).type == Text)
                    label = t.at(i).text;
                else if (t.at(i).key == "FADE" && i + 1 < t.count() && t.at(i + 1).type == Number)
                    fadeMs = int(std::lround(t.at(++i).text.toDouble() * 1000));
                i++;
            }
            if (m_live->recordCue(list, number, label, fadeMs, fadeMs, -1, QString(), 0) < 0)
                return fail(QObject::tr("Não consegui gravar a cue %1").arg(number));
            r.message = QObject::tr("Cue %1 gravada com o que está em palco").arg(number);
            return r;
        }
        if (what == "SCENE")
        {
            const QString name = i < t.count() ? t.at(i).text : QString();
            const QStringList reply = m_live->handleCommand({ "store", name }).split('|');
            if (reply.count() < 4 || reply.at(3) == "0")
                return fail(QObject::tr("O palco está apagado: nada para gravar"));
            r.message = QObject::tr("Cena gravada (%1 canais)").arg(reply.at(3));
            return r;
        }
        if (what == "MEMORY")
            return storeMemory(i < t.count() ? t.at(i).text : QString());
        return fail(QObject::tr("Store Cue, Store Scene ou Store Memory"));
    }
    if (first == "MEMORY")
    {
        if (t.count() < 2)
            return fail(QObject::tr("Memory precisa do número ou do nome"));
        return recallMemory(t.at(1));
    }
    if (first == "SET")
    {
        // Set $name = value   or   Set name value
        i = 1;
        if (i >= t.count())
            return fail(QObject::tr("Set $nome = valor"));
        QString name = t.at(i).text;
        name.remove('$');
        name = name.toLower();
        i++;
        if (i < t.count() && t.at(i).key == "EQUALS")
            i++;
        if (i >= t.count() || name.isEmpty())
            return fail(QObject::tr("Falta o valor (Set $nome = valor)"));
        QStringList value;
        for (; i < t.count(); i++)
            value << (t.at(i).type == Text ? QString("\"%1\"").arg(t.at(i).text) : t.at(i).text);
        m_variables[name] = value.join(' ');
        r.message = QObject::tr("$%1 = %2").arg(name, m_variables.value(name));
        return r;
    }
    if (first == "MACRO")
    {
        QMap<QString, QString> all = macros();
        if (t.count() >= 3 && t.at(1).key == "DELETE")
        {
            if (!all.remove(t.at(2).text))
                return fail(QObject::tr("Não existe a macro %1").arg(t.at(2).text));
            setMacros(all);
            r.message = QObject::tr("Macro %1 apagada").arg(t.at(2).text);
            return r;
        }
        if (t.count() < 2)
        {
            r.message = all.isEmpty() ? QObject::tr("Sem macros. Cria com: Macro 1 = Fixture 1 At Full")
                                      : QObject::tr("Macros: %1").arg(QStringList(all.keys()).join(", "));
            return r;
        }
        const QString name = t.at(1).text;
        if (t.count() >= 3 && t.at(2).key == "EQUALS")
        {
            QStringList body;
            for (int k = 3; k < t.count(); k++)
            {
                const Token &tok = t.at(k);
                body << (tok.type == Text ? QString("\"%1\"").arg(tok.text) : tok.text);
            }
            if (body.isEmpty())
                return fail(QObject::tr("A macro está vazia"));
            all[name] = body.join(' ').replace(" ; ", "; ");
            setMacros(all);
            r.message = QObject::tr("Macro %1 = %2").arg(name, all.value(name));
            return r;
        }
        if (!all.contains(name))
            return fail(QObject::tr("Não existe a macro %1").arg(name));
        if (depth > 4)
            return fail(QObject::tr("Macros dentro de macros demasiado fundo"));
        // run it, its lines separated by ';'
        QStringList messages;
        for (const QString &part : all.value(name).split(';', Qt::SkipEmptyParts))
        {
            const QList<Token> sub = tokenize(substituteVariables(part, error), error);
            if (!error.isEmpty())
                return fail(error);
            Result sr = executeOne(sub, depth + 1);
            if (!sr.ok)
                return fail(QObject::tr("Macro %1: %2").arg(name, sr.message));
            messages << sr.message;
        }
        r.message = QObject::tr("Macro %1: %2").arg(name, messages.join(" · "));
        return r;
    }

    /* ---------------- selection, then what to do with it ---------------- */
    if (first == "FIXTURE" || first == "GROUP" || first == "PLUS" || first == "MINUS")
    {
        QList<quint32> ids;
        bool add = false, remove = false;
        if (first == "PLUS" || first == "MINUS")
        {
            add = first == "PLUS";
            remove = !add;
            i = 1;
        }
        if (i >= t.count())
            return fail(QObject::tr("A seleção está incompleta"));
        const bool group = t.at(i).key == "GROUP";
        if (t.at(i).key == "FIXTURE" || t.at(i).key == "GROUP")
            i++;
        if (!parseSelection(t, i, group, ids, error))
            return fail(error);
        if (add)
        {
            for (quint32 id : ids)
                if (!m_selection.contains(id))
                    m_selection.append(id);
        }
        else if (remove)
        {
            for (quint32 id : ids)
                m_selection.removeAll(id);
        }
        else
        {
            m_selection = ids;
        }
        done << QObject::tr("%n luz(es): %1", "", int(m_selection.count())).arg(describe(m_selection));
    }
    else if (first == "SELECTION")
    {
        i = 1;
    }

    // what follows applies to the selection
    while (i < t.count())
    {
        const QString key = t.at(i).key;
        if (m_selection.isEmpty() && key != "HIGHLIGHT")
            return fail(QObject::tr("Nada selecionado: começa com Fixture ou Group"));
        const QString ids = idList(m_selection);

        if (key == "AT")
        {
            i++;
            int value = 0;
            bool relative = false;
            if (!parseValue(t, i, value, relative, error))
                return fail(error);
            if (relative)
            {
                for (quint32 id : std::as_const(m_selection))
                {
                    // in percent, like the operator thinks: 100% - 50 = 50%
                    const int now = m_live->m_levels.contains(id) ? int(m_live->m_levels.value(id)) : 0;
                    const int percent = qBound(0, toPercent(now) + value, 100);
                    const int level = toLevel(percent);
                    m_live->handleCommand({ "fxset", QString::number(id), "level", QString::number(level) });
                }
                done << QObject::tr("%1%2%").arg(value >= 0 ? "+" : "").arg(value);
            }
            else
            {
                m_live->handleCommand({ "fxset", ids, "level", QString::number(toLevel(value)) });
                done << QObject::tr("a %1%").arg(value);
            }
        }
        else if (key == "COLOR")
        {
            i++;
            QColor color;
            if (i >= t.count() || !colorByWord(t.at(i).text, color))
                return fail(QObject::tr("Cor desconhecida%1. Usa um nome (Red, Azul…) ou #rrggbb")
                                .arg(i < t.count() ? QString(" \"%1\"").arg(t.at(i).text) : QString()));
            i++;
            m_live->handleCommand({ "fxset", ids, "color", color.name().mid(1) });
            // a colour alone stays dark on fixtures nobody gave a level
            for (quint32 id : std::as_const(m_selection))
                if (!m_live->m_levels.contains(id))
                    m_live->handleCommand({ "fxset", QString::number(id), "level", "255" });
            done << QObject::tr("cor %1").arg(color.name());
        }
        else if (key == "EFFECT")
        {
            i++;
            const int effect = i < t.count() ? effectByWord(t.at(i).text) : -1;
            const QString effectName = i < t.count() ? t.at(i).text : QString();
            if (effect < 0)
                return fail(QObject::tr("Efeito desconhecido. Há: Strobe, Breathe, Rainbow, Candle, Fire, Lightning, Police, None"));
            i++;
            int speed = 128;
            if (i < t.count() && t.at(i).type == Number)
                speed = toLevel(int(std::lround(qBound(0.0, t.at(i++).text.toDouble(), 100.0))));
            m_live->handleCommand({ "fxset", ids, "effect", QString::number(effect), QString::number(speed) });
            if (effect != WebAccessLive::FxNone)
                for (quint32 id : std::as_const(m_selection))
                    if (!m_live->m_levels.contains(id))
                        m_live->handleCommand({ "fxset", QString::number(id), "level", "255" });
            done << QObject::tr("efeito %1").arg(effectName);
        }
        else if (key == "POSITION")
        {
            i++;
            const QString where = i < t.count() ? plain(t.at(i).text) : QString();
            if (!positionNames().contains(where))
                return fail(QObject::tr("Posição desconhecida. Há: %1").arg(positionNames().join(", ")));
            i++;
            m_live->handleCommand({ "select", ids });
            m_live->handleCommand({ "pos", where == "home" ? QString("centro") : where });
            done << QObject::tr("posição %1").arg(where);
        }
        else if (key == "OFF")
        {
            i++;
            m_live->handleCommand({ "fxset", ids, "release" });
            done << QObject::tr("largadas");
        }
        else if (key == "HIGHLIGHT")
        {
            i++;
            const bool off = i < t.count() && t.at(i).key == "OFF";
            if (off)
                i++;
            for (quint32 id : std::as_const(m_selection))
                m_live->handleCommand({ "highlight", QString::number(id), off ? "0" : "1" });
            done << (off ? QObject::tr("localizar desligado") : QObject::tr("a localizar"));
        }
        else if (key == "PARK" || key == "UNPARK")
        {
            i++;
            if (key == "PARK")
            {
                // freeze what the selected fixtures output now
                const QMap<QPair<quint32, quint32>, uchar> stage = m_live->stageValues();
                for (auto it = stage.cbegin(); it != stage.cend(); ++it)
                {
                    if (!m_selection.contains(it.key().first))
                        continue;
                    m_live->handleCommand({ "channel", QString::number(it.key().first),
                                            QString::number(it.key().second), QString::number(it.value()) });
                    m_parked.insert(it.key());
                }
                done << QObject::tr("estacionadas (não mudam até Unpark)");
            }
            else
            {
                for (auto it = m_parked.begin(); it != m_parked.end(); )
                {
                    if (m_selection.contains(it->first))
                    {
                        m_live->handleCommand({ "channel", QString::number(it->first),
                                                QString::number(it->second), "-1" });
                        it = m_parked.erase(it);
                    }
                    else
                        ++it;
                }
                done << QObject::tr("libertadas");
            }
        }
        else if (key == "PLUS" || key == "MINUS" || key == "FIXTURE" || key == "GROUP")
        {
            // "Fixture 1 At 50 + 2" is ambiguous: ask for a new command
            return fail(QObject::tr("Muda a seleção num comando novo (separa com ;)"));
        }
        else
        {
            return fail(QObject::tr("Não percebi \"%1\". Escreve Help para ver os comandos").arg(t.at(i).text));
        }
    }

    if (done.isEmpty())
        return fail(QObject::tr("Não percebi \"%1\". Escreve Help para ver os comandos").arg(t.at(0).text));
    r.message = done.join(" · ");
    return r;
}

/*********************************************************************
 * Messages for the page
 *********************************************************************/

QString LiveCommandLine::resultMessage(const Result &r) const
{
    QString msg = r.message;
    msg.replace('|', '/');
    QStringList names;
    for (quint32 id : m_selection)
        names << QString::number(id);
    return QString("LIVE|cmd|%1|%2|%3").arg(r.ok ? "ok" : "error", msg, names.join(','));
}

QList<QPair<QString, QString>> LiveCommandLine::suggest(const QString &line) const
{
    QList<QPair<QString, QString>> out;
    // the word being typed and the keyword before it
    QString error;
    QString head = line;
    const int semi = head.lastIndexOf(';');
    if (semi >= 0)
        head = head.mid(semi + 1);
    const bool endsWithSpace = head.endsWith(' ');
    const QList<Token> tokens = tokenize(head, error);
    QString prefix;
    QString before;
    if (!tokens.isEmpty())
    {
        if (endsWithSpace)
            before = tokens.last().key;
        else
        {
            prefix = plain(tokens.last().text);
            if (tokens.count() > 1)
                before = tokens.at(tokens.count() - 2).key;
        }
    }

    auto add = [&out, &prefix](const QString &insert, const QString &label)
    {
        if (out.count() >= 14)
            return;
        if (prefix.isEmpty() || plain(insert).startsWith(prefix) || plain(label).contains(prefix))
            out.append(qMakePair(insert, label));
    };

    if (before == "FIXTURE" || before == "THRU" || before == "PLUS" || before == "MINUS")
    {
        for (Fixture *fxi : m_doc->fixtures())
            add(QString::number(fxi->id() + 1), QString("%1 %2").arg(fxi->id() + 1).arg(fxi->name()));
        if (before == "FIXTURE")
            return out;
    }
    if (before == "GROUP")
    {
        for (FixtureGroup *g : m_doc->fixtureGroups())
            add(QString::number(g->id() + 1), QString("%1 %2").arg(g->id() + 1).arg(g->name()));
        return out;
    }
    if (before == "COLOR")
    {
        for (const auto &entry : colorTable())
            add(entry.first.at(entry.first.count() > 1 ? 1 : 0), entry.first.at(0));
        return out;
    }
    if (before == "EFFECT")
    {
        for (const auto &entry : effectTable())
            add(entry.first.at(0), entry.first.count() > 1 ? entry.first.at(1) : entry.first.at(0));
        return out;
    }
    if (before == "POSITION")
    {
        for (const QString &p : positionNames())
            add(p, p);
        return out;
    }
    if (before == "AT" || before == "MASTER")
    {
        for (const QString &v : QStringList{ "Full", "75", "50", "25", "0", "+10", "-10" })
            add(v, v);
        return out;
    }
    if (before == "MACRO")
    {
        const QMap<QString, QString> all = macros();
        for (auto it = all.cbegin(); it != all.cend(); ++it)
            add(it.key(), QString("%1 = %2").arg(it.key(), it.value().left(40)));
        return out;
    }
    if (before == "MEMORY")
    {
        const QJsonArray list = QJsonDocument::fromJson(m_doc->extraData(KEY_MEMORIES).toUtf8())
                                    .object().value("list").toArray();
        for (int k = 0; k < list.count(); k++)
            add(QString::number(k + 1), QString("%1 %2").arg(k + 1).arg(list.at(k).toObject().value("name").toString()));
        return out;
    }
    if (before == "STORE")
    {
        for (const QString &w : QStringList{ "Cue", "Scene", "Memory" })
            add(w, w);
        return out;
    }

    // keywords: what makes sense here
    const bool selected = !m_selection.isEmpty();
    QStringList words;
    if (before.isEmpty() || before == "SEMI")
        words = { "Fixture", "Group", "At", "Color", "Effect", "Clear", "Off", "Release", "Blackout",
                  "Go", "Go-", "Goto", "Store", "Memory", "Macro", "Master", "Fade", "Park", "Unpark",
                  "Highlight", "Set", "Emergency", "All", "Executor", "Bpm", "Sync", "Help" };
    else
        words = { "Thru", "At", "Color", "Effect", "Position", "Off", "Park", "Unpark", "Highlight" };
    for (const QString &w : words)
    {
        if (!selected && (w == "At" || w == "Off" || w == "Park" || w == "Unpark") && before.isEmpty())
            continue;
        add(w, w);
    }
    return out;
}

QString LiveCommandLine::suggestMessage(const QString &line) const
{
    QString msg = "LIVE|cmdsuggest";
    for (const auto &s : suggest(line))
    {
        QString a = s.first, b = s.second;
        msg += QString("|%1|%2").arg(a.replace('|', '/'), b.replace('|', '/'));
    }
    return msg;
}
