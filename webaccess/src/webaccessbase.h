/*
  Q Light Controller Plus
  webaccessbase.h

  Copyright (c) Massimo Callegari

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

#ifndef WEBACCESSBASE_H
#define WEBACCESSBASE_H

#include <QObject>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include "webaccessauth.h"

#if defined(Q_WS_X11) || defined(Q_OS_LINUX)
class WebAccessNetwork;
#endif

class WebAccessLive;

class VirtualConsole;
class SimpleDesk;
class Doc;

class QHttpServer;
class QHttpRequest;
class QHttpResponse;
class QHttpConnection;

class WebAccessBase : public QObject
{
    Q_OBJECT
public:
    virtual ~WebAccessBase();
    void closeServer();

protected:
    enum class CommonRequestResult
    {
        NotHandled,
        Handled,
        ContentReady
    };

    explicit WebAccessBase(Doc *doc, VirtualConsole *vcInstance, SimpleDesk *sdInstance,
                           int portNumber, bool enableAuth, const QString &passwdFile,
                           QObject *parent = nullptr);

    bool sendFile(QHttpResponse *response, QString filename, QString contentType) const;
    void sendWebSocketMessage(const QString &message) const;
    virtual QString webFilePath(const QString &relativePath) const;
    bool servePng(QHttpResponse *resp, const QString &reqUrl) const;
    bool serveLocalImage(QHttpResponse *resp, const QString &reqUrl, const QString &contentType) const;
    bool serveWebFile(QHttpResponse *resp, const QString &reqUrl, const QString &contentType) const;
    bool authenticateRequest(const QHttpRequest *req, QHttpResponse *resp, WebAccessUser &user) const;
    bool acceptWebSocket(QHttpResponse *resp, const WebAccessUser &user);
    QByteArray extractProjectXml(const QHttpRequest *req) const;
    void sendProjectLoadingResponse(QHttpResponse *resp) const;
    void sendNotFound(QHttpResponse *resp) const;
    void sendForbidden(QHttpResponse *resp, const QString &reason) const;
    /** True when the request comes from a page served by this server (or a non-browser client) */
    bool isSameOriginRequest(const QHttpRequest *req) const;
    /** True when users must log in (web authentication enabled with an admin account) */
    bool isAuthenticationEnforced() const;
    /**
     * Mark a local image file (as referenced by the generated pages, e.g. a
     * widget background) as allowed to be served. Only images registered
     * here can be fetched by absolute path: everything else is limited to
     * the web files directory.
     */
    void allowLocalImage(const QString &urlPath) const;
    void sendHtmlResponse(QHttpResponse *resp, const QString &content) const;
    bool requireAuthLevel(QHttpResponse *resp, const WebAccessUser &user, WebAccessUserLevel level) const;
    bool handleCommonWebSocketCommand(QHttpConnection *conn, const WebAccessUser *user,
                                      const QStringList &cmdList, const QString &logTag,
                                      bool logWarning);
    CommonRequestResult handleCommonHTTPRequest(const QHttpRequest *req, QHttpResponse *resp,
                                                const WebAccessUser &user, const QString &reqUrl,
                                                QString &content);
    virtual void handleAutostartProject(const QString &path);
    virtual void handleProjectLoad(const QByteArray &projectXml) = 0;
    /**
     * Whether a workspace uploaded by an unauthenticated client can be
     * loaded. Projects that could launch external programs are refused,
     * as loading them would give remote code execution to anybody on the
     * network.
     */
    virtual bool isUnauthenticatedProjectUploadSafe(const QByteArray &projectXml) const;
    virtual bool storeFixtureDefinition(const QString &fxName, const QByteArray &fixtureXML);

protected slots:
    virtual void slotHandleHTTPRequest(QHttpRequest *req, QHttpResponse *resp) = 0;
    virtual void slotHandleWebSocketRequest(QHttpConnection *conn, QString data) = 0;
    virtual void slotHandleWebSocketClose(QHttpConnection *conn) = 0;
    virtual void slotFunctionStarted(quint32 fid) = 0;
    virtual void slotFunctionStopped(quint32 fid) = 0;

protected:
    Doc *m_doc;
    VirtualConsole *m_vc;
    SimpleDesk *m_sd;
    WebAccessAuth *m_auth;
#if defined(Q_WS_X11) || defined(Q_OS_LINUX)
    WebAccessNetwork *m_netConfig;
#endif
    /** DJ / Theatre / Test modes of the /live page */
    WebAccessLive *m_live;
    QHttpServer *m_httpServer;
    QList<QHttpConnection *> m_webSocketsList;
    bool m_pendingProjectLoaded;
    /** Local image files referenced by generated pages (see allowLocalImage) */
    mutable QSet<QString> m_allowedLocalImages;
};

#endif // WEBACCESSBASE_H
