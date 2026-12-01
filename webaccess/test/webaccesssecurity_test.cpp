/*
  Q Light Controller Plus
  webaccesssecurity_test.cpp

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

#include <QTest>

#include "webaccesssecurity.h"
#include "webaccesssecurity_test.h"

using namespace WebAccessSecurity;

namespace
{
QByteArray workspaceWithScript(const QByteArray &commandElements)
{
    return QByteArray(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<!DOCTYPE Workspace>\n"
        "<Workspace xmlns=\"http://www.qlcplus.org/Workspace\" CurrentWindow=\"FunctionManager\">\n"
        " <Engine>\n"
        "  <Function ID=\"0\" Type=\"Script\" Name=\"Script 1\">\n"
        "   <Speed FadeIn=\"0\" FadeOut=\"0\" Duration=\"0\"/>\n"
        "   <Direction>Forward</Direction>\n"
        "   <RunOrder>Loop</RunOrder>\n")
        + commandElements +
        QByteArray(
        "  </Function>\n"
        " </Engine>\n"
        "</Workspace>\n");
}
}

/*****************************************************************************
 * Origin checks
 *****************************************************************************/

void WebAccessSecurity_Test::sameOriginAccepted()
{
    QVERIFY(isSameOrigin("http://192.168.1.10:9999", "192.168.1.10:9999"));
    QVERIFY(isSameOrigin("http://LocalHost:9999", "localhost:9999"));
    QVERIFY(isSameOrigin("http://qlc.local", "qlc.local:80"));
    QVERIFY(isSameOrigin("https://qlc.local", "qlc.local"));
    QVERIFY(isSameOrigin("http://[::1]:9999", "[::1]:9999"));
}

void WebAccessSecurity_Test::missingOriginAccepted()
{
    // Non-browser clients (scripts, OSC bridges) do not send Origin
    QVERIFY(isSameOrigin("", "192.168.1.10:9999"));
    QVERIFY(isSameOrigin("   ", "192.168.1.10:9999"));
}

void WebAccessSecurity_Test::crossOriginRejected()
{
    QVERIFY(isSameOrigin("http://evil.example", "192.168.1.10:9999") == false);
    QVERIFY(isSameOrigin("http://192.168.1.10:8080", "192.168.1.10:9999") == false);
    QVERIFY(isSameOrigin("http://192.168.1.10", "192.168.1.10:9999") == false);
    QVERIFY(isSameOrigin("http://192.168.1.10.evil.example:9999", "192.168.1.10:9999") == false);
    QVERIFY(isSameOrigin("null", "192.168.1.10:9999") == false);
}

void WebAccessSecurity_Test::malformedOriginRejected()
{
    QVERIFY(isSameOrigin("file:///home/user/page.html", "localhost:9999") == false);
    QVERIFY(isSameOrigin("http://localhost:9999", "") == false);
    QVERIFY(isSameOrigin("not a url", "localhost:9999") == false);
    QVERIFY(isSameOrigin("http://localhost:9999", "localhost:9999/path") == false);
    QVERIFY(isSameOrigin("http://localhost:9999", "user@localhost:9999") == false);
}

/*****************************************************************************
 * Web file paths
 *****************************************************************************/

void WebAccessSecurity_Test::safeRelativePathsAccepted()
{
    QVERIFY(isSafeRelativeWebPath("virtualconsole.css"));
    QVERIFY(isSafeRelativeWebPath("websocket.js"));
    QVERIFY(isSafeRelativeWebPath("fonts/roboto.woff"));
    QVERIFY(isSafeRelativeWebPath("file..name.html"));
}

void WebAccessSecurity_Test::traversalPathsRejected()
{
    QVERIFY(isSafeRelativeWebPath("../secret.html") == false);
    QVERIFY(isSafeRelativeWebPath("css/../../secret.html") == false);
    QVERIFY(isSafeRelativeWebPath("..") == false);
    QVERIFY(isSafeRelativeWebPath("./index.html") == false);
    QVERIFY(isSafeRelativeWebPath("%2e%2e/secret.html") == false);
    QVERIFY(isSafeRelativeWebPath("%2E%2E%2Fsecret.html") == false);
    QVERIFY(isSafeRelativeWebPath("..\\secret.html") == false);
    QVERIFY(isSafeRelativeWebPath("a//b.css") == false);
    QVERIFY(isSafeRelativeWebPath("") == false);
}

void WebAccessSecurity_Test::absolutePathsRejected()
{
    QVERIFY(isSafeRelativeWebPath("/etc/passwd.css") == false);
    QVERIFY(isSafeRelativeWebPath("C:/Windows/win.ini.html") == false);
    QVERIFY(isSafeRelativeWebPath("c//Windows/x.jpg") == false);
    QVERIFY(isSafeRelativeWebPath("\\\\server\\share\\x.js") == false);
}

/*****************************************************************************
 * Uploaded projects
 *****************************************************************************/

void WebAccessSecurity_Test::detectsSystemCommand()
{
    QByteArray xml = workspaceWithScript(
        "   <Command>wait%3A1000</Command>\n"
        "   <Command>systemcommand%3A%2Fbin%2Fsh%20arg%3A-c</Command>\n");
    QVERIFY(projectContainsSystemCommand(xml));
}

void WebAccessSecurity_Test::detectsEncodedSystemCommand()
{
    // Percent-encoded keyword
    QVERIFY(projectContainsSystemCommand(workspaceWithScript(
        "   <Command>%73ystemcommand%3Acalc.exe</Command>\n")));
    // XML character references
    QVERIFY(projectContainsSystemCommand(workspaceWithScript(
        "   <Command>&#115;ystemcommand:calc.exe</Command>\n")));
    // CDATA section
    QVERIFY(projectContainsSystemCommand(workspaceWithScript(
        "   <Command><![CDATA[systemcommand:calc.exe]]></Command>\n")));
}

void WebAccessSecurity_Test::detectsV4SystemCommand()
{
    QVERIFY(projectContainsSystemCommand(workspaceWithScript(
        "   <Command>Engine.systemCommand(%22calc.exe%22)%3B</Command>\n")));
}

void WebAccessSecurity_Test::allowsHarmlessScripts()
{
    QByteArray xml = workspaceWithScript(
        "   <Command>startfunction%3A1</Command>\n"
        "   <Command>wait%3A1000</Command>\n"
        "   <Command>setfixture%3A0%20ch%3A0%20val%3A255</Command>\n");
    QVERIFY(projectContainsSystemCommand(xml) == false);

    QByteArray noScripts(
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
        "<Workspace><Engine><Function ID=\"1\" Type=\"Scene\" Name=\"S\"/></Engine></Workspace>\n");
    QVERIFY(projectContainsSystemCommand(noScripts) == false);
    QVERIFY(projectContainsScriptFunction(noScripts) == false);
}

void WebAccessSecurity_Test::malformedProjectIsUnsafe()
{
    QVERIFY(projectContainsSystemCommand("<Workspace><Engine>") == true);
    QVERIFY(projectContainsSystemCommand("not xml at all") == true);
    QVERIFY(projectContainsScriptFunction("<Workspace><Engine>") == true);
}

void WebAccessSecurity_Test::detectsScriptFunction()
{
    QVERIFY(projectContainsScriptFunction(workspaceWithScript(
        "   <Command>wait%3A1000</Command>\n")));
}

QTEST_MAIN(WebAccessSecurity_Test)
