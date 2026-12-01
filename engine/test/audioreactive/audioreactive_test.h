/*
  Q Light Controller Plus
  audioreactive_test.h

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

#ifndef AUDIOREACTIVE_TEST_H
#define AUDIOREACTIVE_TEST_H

#include <QObject>

class AudioReactive_Test final : public QObject
{
    Q_OBJECT

private slots:
    void silence();
    void bassTone();
    void midTone();
    void trebleTone();
    void autoGainNormalizesQuietSignal();
    void sensitivityScalesFixedGain();
    void kickDrumOnsets();
    void steadyToneHasSingleOnset();
    void blockSizeIndependence();
    void tempoFromClickTrack();
    void int16Downmix();
};

#endif // AUDIOREACTIVE_TEST_H
