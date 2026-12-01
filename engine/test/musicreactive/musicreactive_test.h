/*
  Q Light Controller Plus
  musicreactive_test.h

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

#ifndef MUSICREACTIVE_TEST_H
#define MUSICREACTIVE_TEST_H

#include <QObject>

class Doc;
class Scene;

class MusicReactive_Test final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void configXmlRoundTrip();
    void configSavedWithProject();
    void configLoadClampsValues();

    void flashStartsAndStops();
    void flashRetriggerExtendsHold();
    void toggleOnHits();
    void intensityFollowsLevel();
    void disabledAndMissingRules();
    void releaseAllStopsEverything();
    void tempoSync();
    void samplesDriveRules();
    void captureDevices();

private:
    Scene *addScene();

private:
    Doc *m_doc;
};

#endif // MUSICREACTIVE_TEST_H
