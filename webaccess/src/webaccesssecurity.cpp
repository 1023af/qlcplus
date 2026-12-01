/*
  Q Light Controller Plus
  webaccesssecurity.cpp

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

#include <QXmlStreamReader>
#include <QStringList>
#include <QUrl>

#include "webaccesssecurity.h"

namespace
{
int defaultPortForScheme(const QString &scheme)
{
    if (scheme == QLatin1String("https") || scheme == QLatin1String("wss"))
        return 443;
    return 80;
}
}

bool WebAccessSecurity::isSameOrigin(const QString &origin, const QString &host)
{
    const QString trimmedOrigin = origin.trimmed();
    if (trimmedOrigin.isEmpty())
        return true;

    // Sandboxed iframes, file:// pages and similar send the opaque "null"
    if (trimmedOrigin.compare(QLatin1String("null"), Qt::CaseInsensitive) == 0)
        return false;

    const QString trimmedHost = host.trimmed();
    if (trimmedHost.isEmpty())
        return false;

    const QUrl originUrl(trimmedOrigin, QUrl::StrictMode);
    const QString scheme = originUrl.scheme().toLower();
    if (!originUrl.isValid() || originUrl.host().isEmpty() ||
        (scheme != QLatin1String("http") && scheme != QLatin1String("https")))
        return false;

    // The Host header has no scheme: borrow the origin's one so that the
    // default port is the same on both sides
    const QUrl hostUrl(scheme + QLatin1String("://") + trimmedHost, QUrl::StrictMode);
    if (!hostUrl.isValid() || hostUrl.host().isEmpty() ||
        !hostUrl.path().isEmpty() || !hostUrl.userInfo().isEmpty())
        return false;

    const int defPort = defaultPortForScheme(scheme);
    return originUrl.host().compare(hostUrl.host(), Qt::CaseInsensitive) == 0 &&
           originUrl.port(defPort) == hostUrl.port(defPort);
}

bool WebAccessSecurity::isSafeRelativeWebPath(const QString &relativePath)
{
    // Decode anything still percent-encoded so that "%2e%2e" is seen as ".."
    const QString path = QUrl::fromPercentEncoding(relativePath.toUtf8());

    if (path.isEmpty() || path.length() > 1024)
        return false;

    if (path.startsWith('/') || path.contains('\\') || path.contains(':') ||
        path.contains(QChar(0)))
        return false;

    const QStringList segments = path.split('/');
    for (const QString &segment : segments)
    {
        if (segment.isEmpty() || segment == QLatin1String(".") ||
            segment == QLatin1String(".."))
            return false;
    }

    return true;
}

bool WebAccessSecurity::projectContainsSystemCommand(const QByteArray &projectXml)
{
    QXmlStreamReader reader(projectXml);

    while (!reader.atEnd())
    {
        reader.readNext();
        if (!reader.isStartElement() || reader.name() != QLatin1String("Command"))
            continue;

        // Same decoding steps as Script::loadXML / ScriptV4::loadXML
        const QString command = QUrl::fromPercentEncoding(
                    reader.readElementText(QXmlStreamReader::IncludeChildElements).toUtf8());

        if (command.contains(QLatin1String("systemcommand"), Qt::CaseInsensitive))
            return true;
    }

    // A document we cannot fully parse cannot be proven safe
    return reader.hasError();
}

bool WebAccessSecurity::projectContainsScriptFunction(const QByteArray &projectXml)
{
    QXmlStreamReader reader(projectXml);

    while (!reader.atEnd())
    {
        reader.readNext();
        if (reader.isStartElement() && reader.name() == QLatin1String("Function") &&
            reader.attributes().value(QLatin1String("Type")) == QLatin1String("Script"))
            return true;
    }

    return reader.hasError();
}
