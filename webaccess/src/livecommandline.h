/*
  Q Light Controller Plus
  livecommandline.h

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

#ifndef LIVECOMMANDLINE_H
#define LIVECOMMANDLINE_H

#include <QStringList>
#include <QColor>
#include <QMap>
#include <QSet>

class WebAccessLive;
class Doc;

/**
 * Console style command line of the Live page ("Fixture 1 Thru 4 At 50").
 *
 * Every command runs through WebAccessLive, so it acts on the real DMX
 * output: the Live programmer, the theatre cue stack, the grand master.
 *
 * Fixtures and groups are numbered from 1 (QLC+ id + 1) or named in quotes.
 * Words are case insensitive, Portuguese and English, with short aliases:
 *   F/Fixture  G/Group  T/Thru/Ate  @/At  Full  C/Cue  ...
 * Several commands can be chained with ';'.
 */
class LiveCommandLine
{
public:
    LiveCommandLine(Doc *doc, WebAccessLive *live);

    struct Result
    {
        bool ok = true;
        QString message;            ///< what happened, or what went wrong
    };

    /** Execute one line (one or more commands separated by ';') */
    Result execute(const QString &line);

    /** Completions for the word being typed at the end of @a line:
     *  pairs of (text to insert, label to show) */
    QList<QPair<QString, QString>> suggest(const QString &line) const;

    /** Fixtures selected by the command line, in selection order */
    QList<quint32> selection() const { return m_selection; }

    /** "LIVE|cmd|ok|message|count|name, name..." for the page */
    QString resultMessage(const Result &r) const;
    QString suggestMessage(const QString &line) const;

    /** Short help text, one command per line */
    static QStringList help();

    /** Canonical keyword for a word or alias ("@" -> "AT"), empty if none */
    static QString keyword(const QString &word);

private:
    enum TokenType { Word, Number, Text, Symbol };
    struct Token
    {
        TokenType type;
        QString text;       ///< as typed (quotes removed)
        QString key;        ///< canonical keyword for words and symbols
    };

    static QList<Token> tokenize(const QString &line, QString &error);
    QString substituteVariables(const QString &line, QString &error) const;

    Result executeOne(const QList<Token> &tokens, int depth);

    /* selection syntax: <item> [Thru <item>] [+|- ...] */
    bool parseSelection(const QList<Token> &t, int &i, bool group, QList<quint32> &ids, QString &error) const;
    bool fixtureByToken(const Token &tok, quint32 &id, QString &error) const;
    bool groupByToken(const Token &tok, QList<quint32> &ids, QString &error) const;

    /* value syntax: 50, Full, Zero, +10, -10 */
    static bool parseValue(const QList<Token> &t, int &i, int &value, bool &relative, QString &error);
    static bool colorByWord(const QString &word, QColor &color);
    static int effectByWord(const QString &word);

    QString idList(const QList<quint32> &ids) const;
    QString describe(const QList<quint32> &ids) const;

    /* macros and memories live in the project (Doc extra data) */
    QMap<QString, QString> macros() const;
    void setMacros(const QMap<QString, QString> &macros);

    Result storeMemory(const QString &name);
    Result recallMemory(const Token &which);

private:
    Doc *m_doc;
    WebAccessLive *m_live;
    QList<quint32> m_selection;
    QMap<QString, QString> m_variables;
    QSet<QPair<quint32, quint32>> m_parked;
    int m_storeFadeMs = 3000;
};

#endif
