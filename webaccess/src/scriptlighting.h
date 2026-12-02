/*
  Q Light Controller Plus
  scriptlighting.h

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

#ifndef SCRIPTLIGHTING_H
#define SCRIPTLIGHTING_H

#include <QJsonObject>
#include <QStringList>
#include <QObject>
#include <QColor>
#include <QList>

class QNetworkAccessManager;
class QNetworkReply;

/**
 * "Script to lights": a play script (or a short prompt such as
 * "terror numa floresta, 5 cenas") becomes one look per scene: colour,
 * second colour, level, effect, speed and fade.
 *
 * The local designer reads the mood of every scene from its words
 * (Portuguese and English); the Claude designer asks the Anthropic API.
 */
class ScriptLighting
{
public:
    struct Scene
    {
        QString title;
        QString text;
        int line = 0;            ///< first line of the scene in the script
    };

    struct Look
    {
        QString title;
        int line = -1;           ///< -1 = from a prompt, not tied to a line
        QString mood;
        QColor color;
        QColor alt;              ///< colour of every other fixture
        int level = 255;
        int effect = 0;          ///< WebAccessLive::FxEffect
        int speed = 128;
        int fadeMs = 2000;
        QString reason;
    };

    /** Scenes by their headings (CENA, ACTO, QUADRO, SCENE, ACT, # ...);
     *  without headings, by paragraphs (12 at most) */
    static QList<Scene> splitScenes(const QString &text);

    /** A short text with no scene headings: a prompt, not a script */
    static bool isPrompt(const QString &text);

    /** Script or prompt, whichever @a text is */
    static QList<Look> design(const QString &text);
    static QList<Look> designScript(const QString &text);
    static QList<Look> designPrompt(const QString &prompt);
    static Look designScene(const Scene &scene);

    /** {"source": ..., "scenes": [{title, line, mood, color, alt, level,
     *  effect, speed, fade, reason}]} with colours as "rrggbb" */
    static QJsonObject toJson(const QList<Look> &looks, const QString &source);

    /** Anthropic Messages API request asking for the looks of @a text */
    static QByteArray buildClaudeRequest(const QString &text, const QString &model);
    /** Looks out of a Messages API response */
    static QList<Look> parseClaudeResponse(const QByteArray &body, QString *error);

    /** Lower case, no accents: "Coração" -> "coracao" */
    static QString fold(const QString &text);
};

/** One request to Claude at a time; the result is picked up with result() */
class ScriptDesignJob : public QObject
{
    Q_OBJECT

public:
    explicit ScriptDesignJob(QObject *parent = nullptr);

    /** False (and @a error set) when there is no API key */
    bool start(const QString &text, QString *error);
    bool busy() const { return m_reply != nullptr; }
    /** The last result as JSON ({"pending":true} while busy) */
    QJsonObject result() const;

    static QString apiKey();
    static QString model();

signals:
    void finished();

private slots:
    void slotFinished();

private:
    QNetworkAccessManager *m_network = nullptr;
    QNetworkReply *m_reply = nullptr;
    QJsonObject m_result;
};

#endif
