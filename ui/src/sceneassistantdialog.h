/*
  Q Light Controller Plus
  sceneassistantdialog.h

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

#ifndef SCENEASSISTANTDIALOG_H
#define SCENEASSISTANTDIALOG_H

#include <QDialog>
#include <QJsonObject>
#include <QPointer>

#include "sceneassistant.h"

class QNetworkAccessManager;
class QNetworkReply;
class QPlainTextEdit;
class QTreeWidget;
class QPushButton;
class QComboBox;
class QLabel;
class Doc;

/** @addtogroup ui UI
 * @{
 */

/**
 * Optional Claude backend of the Scene Assistant. It sends the request
 * text and the fixture summary (no addresses, no file paths) to the
 * Anthropic Messages API, and validates the JSON answer with the same
 * code used for the offline engine. Only used when the operator saved an
 * API key in the assistant settings.
 */
class ClaudeSceneBackend
{
public:
    static QByteArray buildRequest(const QJsonObject &fixtureSummary, const QString &text,
                                   const QString &model);
    /** Extract the "looks" JSON object from a Messages API response */
    static QJsonObject parseResponse(const QByteArray &body, QString *error);

    static QString defaultModel() { return QStringLiteral("claude-sonnet-5-5"); }
    static QString endpoint() { return QStringLiteral("https://api.anthropic.com/v1/messages"); }
};

/**
 * Scene Assistant dialog: describe a look in words, review the proposal,
 * and create the functions only when you accept. Nothing is started and
 * the DMX output is never touched by this dialog.
 */
class SceneAssistantDialog final : public QDialog
{
    Q_OBJECT
    Q_DISABLE_COPY(SceneAssistantDialog)

public:
    SceneAssistantDialog(QWidget *parent, Doc *doc);
    ~SceneAssistantDialog() override;

    /** IDs of the functions created by the last accepted proposal */
    QList<quint32> createdFunctions() const { return m_created; }

    /** Show a proposal (public for tests) */
    void showPlan(const ScenePlan &plan);

private slots:
    void slotGenerate();
    void slotCreate();
    void slotSettings();
    void slotEngineChanged();
    void slotReplyFinished();

private:
    bool claudeConfigured() const;

private:
    Doc *m_doc;
    SceneAssistant m_assistant;
    ScenePlan m_plan;
    QList<quint32> m_created;

    QPlainTextEdit *m_text;
    QComboBox *m_engineCombo;
    QPushButton *m_settingsButton;
    QPushButton *m_generateButton;
    QTreeWidget *m_proposal;
    QLabel *m_notes;
    QPushButton *m_createButton;

    QNetworkAccessManager *m_network;
    QPointer<QNetworkReply> m_reply;
};

/** @} */

#endif // SCENEASSISTANTDIALOG_H
