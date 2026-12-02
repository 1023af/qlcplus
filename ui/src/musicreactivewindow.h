/*
  Q Light Controller Plus
  musicreactivewindow.h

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

#ifndef MUSICREACTIVEWINDOW_H
#define MUSICREACTIVEWINDOW_H

#include <QWidget>
#include <QPointer>

#include "audioreactivecapture.h"

class QDoubleSpinBox;
class QTableWidget;
class QPushButton;
class QComboBox;
class QCheckBox;
class QCloseEvent;
class QSlider;
class QLabel;
class LevelMeter;
class Doc;

/** @addtogroup ui UI
 * @{
 */

/**
 * Window of the Music Reactive engine: audio source selection, live
 * meters (bass/mid/treble/volume), tempo, analyzer settings and the
 * rules that link the music to functions.
 */
class MusicReactiveWindow final : public QWidget
{
    Q_OBJECT
    Q_DISABLE_COPY(MusicReactiveWindow)

public:
    static void createAndShow(QWidget *parent, Doc *doc);
    ~MusicReactiveWindow() override;

private:
    MusicReactiveWindow(QWidget *parent, Doc *doc);

    void buildUi();
    void refreshDevices();
    void loadFromConfig();
    void fillRulesTable();
    void addRuleRow(int row);
    void storeRules();
    void updateRunningState(bool running);

protected:
    /** Closing the window stops the capture, unless asked to keep listening */
    void closeEvent(QCloseEvent *event) override;

private slots:
    void slotStartStop();
    void slotDeviceChanged(int index);
    void slotSettingsChanged();
    void slotSnapshot();
    void slotRunningChanged(bool running);
    void slotError(const QString &message);
    void slotAddRule();
    void slotRemoveRule();
    void slotRuleEdited();
    void slotSelectFunction();
    void slotDocLoaded();

private:
    static MusicReactiveWindow *s_instance;
    Doc *m_doc;
    bool m_updating;

    QComboBox *m_deviceCombo;
    QPushButton *m_refreshButton;
    QPushButton *m_startButton;
    QLabel *m_statusLabel;

    LevelMeter *m_meters[4];
    QLabel *m_bpmLabel;
    QLabel *m_beatLed;

    QSlider *m_sensitivitySlider;
    QLabel *m_sensitivityLabel;
    QCheckBox *m_autoGainCheck;
    QDoubleSpinBox *m_thresholdSpin;
    QCheckBox *m_syncTempoCheck;
    QCheckBox *m_backgroundCheck;

    QTableWidget *m_rulesTable;
    QPushButton *m_addRuleButton;
    QPushButton *m_removeRuleButton;

    QList<AudioReactiveCapture::Device> m_devices;
};

/** @} */

#endif // MUSICREACTIVEWINDOW_H
