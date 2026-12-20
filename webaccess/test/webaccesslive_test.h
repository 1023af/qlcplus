/*
  Q Light Controller Plus - Unit test
  webaccesslive_test.h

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

#ifndef WEBACCESSLIVE_TEST_H
#define WEBACCESSLIVE_TEST_H

#include <QObject>

class Doc;
class Fixture;

class WebAccessLive_Test final : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void strobeValuePresets();
    void strobeValueByName();
    void strobeValueNotAShutter();
    void shutterOpen();
    void strobeCommand();
    void blinderCommand();
    void highlightAndTestChannel();
    void releaseClearsEverything();
    void blackoutGmBpm();
    void listsEscapeSeparators();
    void colorRgbAndAmber();
    void colorRgbw();
    void colorMacrosOff();
    void colorCmyAndWheel();
    void colorReleaseAndState();
    void softStrobeForParsOnly();
    void softStrobeTiming();
    void movePoints();
    void positionsAndFineChannels();
    void movementCommand();
    void dimFxLevels();
    void dimFxCommandAndPriority();
    void groupsSelection();
    void storeScene();
    void theatreCues();
    void theatreExtras();
    void stageAndScript();
    void diagnosticsAndMonitor();
    void fixtureLevelAndColor();
    void fixtureEffectsAndFades();
    void commandLineSelectionAndLevels();
    void commandLineColorEffectPark();
    void commandLineCuesMacrosVariables();
    void commandLineErrorsAndSuggestions();
    void emergencyLight();
    void executors();
    void allFixturesFader();
    void effectsFollowBpm();
    void commandLineExecutorsAndBpm();
    void waveEffects();
    void colorJumpAndWave();
    void giveBackToQlc();
    void scriptToLights();
    void promptToLights();
    void claudeScriptDesign();
    void designToQlcFunctions();
    void showFollowsSoundPc();
    void autopilotAndDrop();
    void releasedStrobeGoesBack();
    void designZonesCaptureAndResume();
    void rehearsalAndCueSheet();
    void previewAndShowCheck();
    void manualGoIntervalAndShowLog();
    void panicSneakAndGotoTime();
    void startPlayCueViewAndCascade();
    void gotoTimeInput();
    void preshowAndAgenda();
    void scenePads();
    void padWaveFollowsStage();
    void techNotes();
    void audioLab();

private:
    Fixture *buildLed(quint32 address);
    Fixture *buildPar(quint32 address);

    Doc *m_doc;
};

#endif
