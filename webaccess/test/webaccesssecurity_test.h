/*
  Q Light Controller Plus
  webaccesssecurity_test.h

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

#ifndef WEBACCESSSECURITY_TEST_H
#define WEBACCESSSECURITY_TEST_H

#include <QObject>

class WebAccessSecurity_Test final : public QObject
{
    Q_OBJECT

private slots:
    void sameOriginAccepted();
    void missingOriginAccepted();
    void crossOriginRejected();
    void malformedOriginRejected();

    void safeRelativePathsAccepted();
    void traversalPathsRejected();
    void absolutePathsRejected();

    void detectsSystemCommand();
    void detectsEncodedSystemCommand();
    void detectsV4SystemCommand();
    void allowsHarmlessScripts();
    void malformedProjectIsUnsafe();

    void detectsScriptFunction();
};

#endif // WEBACCESSSECURITY_TEST_H
