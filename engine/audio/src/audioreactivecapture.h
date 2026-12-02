/*
  Q Light Controller Plus
  audioreactivecapture.h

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

#ifndef AUDIOREACTIVECAPTURE_H
#define AUDIOREACTIVECAPTURE_H

#include <QObject>
#include <QVector>
#include <QString>
#include <QList>

class QAudioSource;
class QIODevice;
class WasapiLoopback;
class QTimer;

/** @addtogroup engine_audio Audio
 * @{
 */

/**
 * Audio capture for the Music Reactive engine. It can listen to:
 *  - any capture device (microphone, line-in/aux). On Linux, PulseAudio
 *    and PipeWire expose what the computer is playing as "Monitor of ..."
 *    capture devices, so the system sound is available there too;
 *  - on Windows, the sound played by an output device, through native
 *    WASAPI loopback (Qt Multimedia does not expose it).
 *
 * Captured audio is converted to mono float and delivered by the
 * samplesReady() signal, always in the thread owning this object.
 */
class AudioReactiveCapture final : public QObject
{
    Q_OBJECT

public:
    enum Kind { Input = 0, Loopback };

    struct Device
    {
        QString id;        ///< backend specific id, empty = default device
        QString name;      ///< human readable name
        Kind kind = Input;
        bool isMonitor = false; ///< capture device that records the system output
    };

    explicit AudioReactiveCapture(QObject *parent = nullptr);
    ~AudioReactiveCapture() override;

    /** All the sources that can be listened to */
    static QList<Device> availableDevices();

    /** True when this platform can capture the system output natively */
    static bool hasNativeLoopback();

    bool start(const Device &device);
    void stop();
    bool isRunning() const { return m_running; }

    int sampleRate() const { return m_sampleRate; }
    QString errorString() const { return m_error; }

    /** One line about the running capture (format, packets received), for
     *  the UI: tells "nothing arrives" apart from "silence arrives" */
    QString diagnostics() const;
    Device currentDevice() const { return m_device; }

signals:
    void samplesReady(const QVector<float> &mono, int sampleRate);
    void stateChanged(bool running);

private slots:
    void slotReadInput();
    void slotPollLoopback();

private:
    bool startInput(const Device &device);

private:
    bool m_running;
    int m_sampleRate;
    QString m_error;
    Device m_device;

    QAudioSource *m_audioSource;
    QIODevice *m_inputDevice;
    int m_inputChannels;
    qint64 m_inputBytes = 0;
    int m_inputSampleFormat;

    WasapiLoopback *m_loopback;
    QTimer *m_pollTimer;   ///< collects the loopback audio on the GUI thread
};

/** @} */

#endif // AUDIOREACTIVECAPTURE_H
