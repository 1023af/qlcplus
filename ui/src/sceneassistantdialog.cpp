/*
  Q Light Controller Plus
  sceneassistantdialog.cpp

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

#include <QNetworkAccessManager>
#include <QDialogButtonBox>
#include <QPlainTextEdit>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QJsonDocument>
#include <QInputDialog>
#include <QTreeWidget>
#include <QPushButton>
#include <QMessageBox>
#include <QHeaderView>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QComboBox>
#include <QSettings>
#include <QLineEdit>
#include <QLabel>

#include "sceneassistantdialog.h"
#include "doc.h"

#define SETTINGS_API_KEY  "sceneassistant/apikey"
#define SETTINGS_MODEL    "sceneassistant/model"
#define SETTINGS_ENGINE   "sceneassistant/engine"

#define ENGINE_LOCAL  0
#define ENGINE_CLAUDE 1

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

/*****************************************************************************
 * Dialog
 *****************************************************************************/

SceneAssistantDialog::SceneAssistantDialog(QWidget *parent, Doc *doc)
    : QDialog(parent)
    , m_doc(doc)
    , m_assistant(doc)
    , m_network(nullptr)
{
    setWindowTitle(tr("Scene Assistant"));
    resize(760, 560);

    QVBoxLayout *lay = new QVBoxLayout(this);

    QLabel *intro = new QLabel(tr("Describe the look you want. Example: <i>azul e roxo lento nas moving "
                                  "heads, wash quente na frente</i>. You will review the proposal before "
                                  "anything is created; the live output is never changed."), this);
    intro->setWordWrap(true);
    lay->addWidget(intro);

    m_text = new QPlainTextEdit(this);
    m_text->setPlaceholderText(tr("e.g. blue and purple slow on the moving heads, warm wash on the front"));
    m_text->setMaximumHeight(90);
    lay->addWidget(m_text);

    QHBoxLayout *row = new QHBoxLayout;
    row->addWidget(new QLabel(tr("Engine"), this));
    m_engineCombo = new QComboBox(this);
    m_engineCombo->addItem(tr("Local (offline, PT/EN rules)"), ENGINE_LOCAL);
    m_engineCombo->addItem(tr("Claude (online, needs an API key)"), ENGINE_CLAUDE);
    row->addWidget(m_engineCombo, 1);
    m_settingsButton = new QPushButton(tr("API key..."), this);
    row->addWidget(m_settingsButton);
    m_generateButton = new QPushButton(tr("Generate proposal"), this);
    m_generateButton->setDefault(true);
    row->addWidget(m_generateButton);
    lay->addLayout(row);

    m_proposal = new QTreeWidget(this);
    m_proposal->setHeaderLabels(QStringList() << tr("Function") << tr("Details"));
    m_proposal->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_proposal->setRootIsDecorated(false);
    lay->addWidget(m_proposal, 1);

    m_notes = new QLabel(this);
    m_notes->setWordWrap(true);
    lay->addWidget(m_notes);

    QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    m_createButton = buttons->addButton(tr("Create functions"), QDialogButtonBox::AcceptRole);
    m_createButton->setEnabled(false);
    lay->addWidget(buttons);

    QSettings settings;
    m_engineCombo->setCurrentIndex(settings.value(SETTINGS_ENGINE, ENGINE_LOCAL).toInt() == ENGINE_CLAUDE ? 1 : 0);

    connect(m_generateButton, &QPushButton::clicked, this, &SceneAssistantDialog::slotGenerate);
    connect(m_settingsButton, &QPushButton::clicked, this, &SceneAssistantDialog::slotSettings);
    connect(m_engineCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &SceneAssistantDialog::slotEngineChanged);
    connect(m_createButton, &QPushButton::clicked, this, &SceneAssistantDialog::slotCreate);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

SceneAssistantDialog::~SceneAssistantDialog()
{
    if (m_reply)
        m_reply->abort();
}

bool SceneAssistantDialog::claudeConfigured() const
{
    return !QSettings().value(SETTINGS_API_KEY).toString().isEmpty();
}

void SceneAssistantDialog::slotEngineChanged()
{
    QSettings().setValue(SETTINGS_ENGINE, m_engineCombo->currentData().toInt());
    if (m_engineCombo->currentData().toInt() == ENGINE_CLAUDE && !claudeConfigured())
        m_notes->setText(tr("Set an Anthropic API key with \"API key...\" to use Claude. "
                            "Only the fixture list (names, types, capabilities) and your text are sent."));
}

void SceneAssistantDialog::slotSettings()
{
    QSettings settings;
    bool ok = false;
    const QString key = QInputDialog::getText(this, tr("Claude API key"),
                                              tr("Anthropic API key (stored in the QLC+ settings of this "
                                                 "computer; leave empty to remove it):"),
                                              QLineEdit::Password,
                                              settings.value(SETTINGS_API_KEY).toString(), &ok);
    if (!ok)
        return;
    if (key.trimmed().isEmpty())
        settings.remove(SETTINGS_API_KEY);
    else
        settings.setValue(SETTINGS_API_KEY, key.trimmed());

    const QString model = QInputDialog::getText(this, tr("Claude model"), tr("Model:"), QLineEdit::Normal,
                                                settings.value(SETTINGS_MODEL, ClaudeSceneBackend::defaultModel()).toString(),
                                                &ok);
    if (ok && !model.trimmed().isEmpty())
        settings.setValue(SETTINGS_MODEL, model.trimmed());
}

void SceneAssistantDialog::slotGenerate()
{
    const QString text = m_text->toPlainText().trimmed();
    if (text.isEmpty())
        return;

    if (m_doc->fixtures().isEmpty())
    {
        m_notes->setText(tr("The project has no fixtures yet: add some fixtures first."));
        return;
    }

    if (m_engineCombo->currentData().toInt() == ENGINE_LOCAL)
    {
        showPlan(m_assistant.propose(text));
        return;
    }

    if (!claudeConfigured())
    {
        slotSettings();
        if (!claudeConfigured())
            return;
    }

    if (m_network == nullptr)
        m_network = new QNetworkAccessManager(this);

    QSettings settings;
    QNetworkRequest req{QUrl(ClaudeSceneBackend::endpoint())};
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    req.setRawHeader("x-api-key", settings.value(SETTINGS_API_KEY).toString().toUtf8());
    req.setRawHeader("anthropic-version", "2023-06-01");
    req.setTransferTimeout(60000);

    const QByteArray body = ClaudeSceneBackend::buildRequest(
        m_assistant.fixtureSummary(), text,
        settings.value(SETTINGS_MODEL, ClaudeSceneBackend::defaultModel()).toString());

    m_generateButton->setEnabled(false);
    m_notes->setText(tr("Asking Claude..."));
    m_reply = m_network->post(req, body);
    connect(m_reply, &QNetworkReply::finished, this, &SceneAssistantDialog::slotReplyFinished);
}

void SceneAssistantDialog::slotReplyFinished()
{
    m_generateButton->setEnabled(true);
    if (!m_reply)
        return;

    const QByteArray body = m_reply->readAll();
    const bool networkError = m_reply->error() != QNetworkReply::NoError && body.isEmpty();
    const QString networkMessage = m_reply->errorString();
    m_reply->deleteLater();

    if (networkError)
    {
        m_notes->setText(tr("Claude is not reachable: %1. You can use the local engine.").arg(networkMessage));
        return;
    }

    QString error;
    const QJsonObject looks = ClaudeSceneBackend::parseResponse(body, &error);
    if (looks.isEmpty())
    {
        m_notes->setText(tr("Claude error: %1").arg(error));
        return;
    }

    const QList<LookIntent> intents = m_assistant.intentsFromJson(looks, &error);
    if (intents.isEmpty())
    {
        m_notes->setText(tr("Claude error: %1").arg(error));
        return;
    }
    showPlan(m_assistant.plan(intents));
}

void SceneAssistantDialog::showPlan(const ScenePlan &plan)
{
    m_plan = plan;
    m_proposal->clear();
    for (const ProposedFunction &f : plan.functions)
    {
        QTreeWidgetItem *item = new QTreeWidgetItem(m_proposal);
        item->setText(0, f.name);
        item->setText(1, f.description);
        switch (f.kind)
        {
            case ProposedFunction::SceneKind:      item->setIcon(0, QIcon(":/scene.png")); break;
            case ProposedFunction::ChaserKind:     item->setIcon(0, QIcon(":/chaser.png")); break;
            case ProposedFunction::EFXKind:        item->setIcon(0, QIcon(":/efx.png")); break;
            case ProposedFunction::CollectionKind: item->setIcon(0, QIcon(":/collection.png")); break;
        }
    }

    QStringList notes = plan.notes;
    notes.removeDuplicates();
    if (plan.isEmpty())
        notes.prepend(tr("Nothing to create: try naming colours, fixture types or groups."));
    m_notes->setText(notes.join("\n"));
    m_createButton->setEnabled(!plan.isEmpty());
}

void SceneAssistantDialog::slotCreate()
{
    if (m_plan.isEmpty())
        return;

    m_created = m_plan.apply(m_doc);
    m_doc->setModified();
    m_createButton->setEnabled(false);
    m_notes->setText(tr("%n function(s) created in the Function Manager (not started).", "",
                        m_created.count()));
}
