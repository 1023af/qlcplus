/*
  Q Light Controller Plus
  webaccesssecurity.h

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

#ifndef WEBACCESSSECURITY_H
#define WEBACCESSSECURITY_H

#include <QByteArray>
#include <QString>

/**
 * Pure helpers used by the web access server to validate untrusted
 * requests. They depend on QtCore only, so they can be unit tested
 * without a running HTTP server.
 */
namespace WebAccessSecurity
{
    /**
     * Returns true when a request carrying the given "Origin" header was
     * issued by a page served by this same server (identified by the
     * request "Host" header).
     *
     * An empty origin is accepted: browsers always send Origin on WebSocket
     * handshakes and on cross-site POSTs, so a missing header means a
     * non-browser client (scripts, OSC bridges, curl...), which cannot be
     * abused for cross-site request forgery.
     */
    bool isSameOrigin(const QString &origin, const QString &host);

    /**
     * Returns true when @a relativePath (a URL path with the leading '/'
     * already removed) can safely be appended to the web files directory,
     * i.e. it cannot escape it: no "..", no absolute paths, no drive
     * letters, no backslashes and no empty segments.
     */
    bool isSafeRelativeWebPath(const QString &relativePath);

    /**
     * Returns true if the given workspace XML contains at least one Script
     * function command that would launch an external program
     * ("systemcommand" in QLC+ 4 scripts, "Engine.systemCommand" in v4
     * scripts). Commands are inspected after XML entity and percent
     * decoding, exactly like the engine does when it loads them.
     * Malformed XML is reported as unsafe (returns true).
     */
    bool projectContainsSystemCommand(const QByteArray &projectXml);

    /**
     * Returns true if the given workspace XML declares at least one Script
     * function. QLC+ 5 scripts are JavaScript, where a call to
     * Engine.systemCommand() can be obfuscated at will, so the only safe
     * static check is the presence of a Script function at all.
     * Malformed XML is reported as unsafe (returns true).
     */
    bool projectContainsScriptFunction(const QByteArray &projectXml);
}

#endif // WEBACCESSSECURITY_H
