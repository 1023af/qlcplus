/*
  Q Light Controller Plus
  sceneassistant_test.h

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

#ifndef SCENEASSISTANT_TEST_H
#define SCENEASSISTANT_TEST_H

#include <QObject>

class Doc;
class Fixture;

class SceneAssistant_Test final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void normalize();
    void parseColorsSpeedTargets();
    void parseEnglish();
    void parseIntensityWords();
    void parsePositionAndGroups();
    void unknownPositionIsReported();
    void rgbValues();
    void rgbwValues();
    void colorWheelAndShutter();
    void genericDimmer();
    void planChaserAndEfx();
    void movementWithoutPanTilt();
    void applyCreatesFunctionsOnlyOnRequest();
    void jsonIntentsValidated();
    void fixtureSummary();
    void splitTypesAndColours();
    void strobeAndRainbow();

private:
    Fixture *addFixture(const QString &manufacturer, const QString &model,
                        const QString &mode, const QString &name);

private:
    Doc *m_doc;
    Fixture *m_movingL, *m_movingR, *m_parFront, *m_rgbwBack, *m_dimmer;
};

#endif // SCENEASSISTANT_TEST_H
