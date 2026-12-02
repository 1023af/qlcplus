/*
  Q Light Controller Plus
  audioreactivecapture.cpp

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

#include <QAudioSource>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QDebug>
#include <QElapsedTimer>

#include "audioreactivecapture.h"

#if defined(Q_OS_WIN)
#include <atomic>
#include <thread>
#include <mutex>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>

/*****************************************************************************
 * WASAPI loopback (Windows)
 *****************************************************************************/

class WasapiLoopback final : public QObject
{
    Q_OBJECT

public:
    explicit WasapiLoopback(QObject *parent = nullptr)
        : QObject(parent), m_stop(false), m_result(0), m_sampleRate(0) {}

    ~WasapiLoopback() override { stop(); }

    /** @a endpointId empty = default output device. Returns false and
     *  sets @a error when the stream cannot be opened. */
    bool start(const QString &endpointId, QString &error)
    {
        stop();
        m_stop = false;

        m_result = 0;
        m_threadError.clear();
        m_thread = std::thread([this, endpointId]() { run(endpointId); });

        // wait for the stream to be opened (or to fail)
        while (m_result.load() == 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

        if (m_result.load() < 0)
        {
            if (m_thread.joinable())
                m_thread.join();
            error = m_threadError;
            return false;
        }
        return true;
    }

    void stop()
    {
        m_stop = true;
        if (m_thread.joinable())
        {
            QElapsedTimer t;
            t.start();
            m_thread.join();
            qDebug() << "[MusicReactive] loopback thread stopped in" << t.elapsed() << "ms";
        }
        std::lock_guard<std::mutex> lock(m_bufferMutex);
        m_buffer.clear();
        m_deliveryPending = false;
    }

    /** Format and counters, for diagnostics() */
    QString diagnostics() const
    {
        return QString("WASAPI loopback %1 · %2 Hz · pacotes %3 · entregas %4")
                .arg(m_formatText).arg(m_sampleRate.load())
                .arg(m_packets.load()).arg(m_delivered.load());
    }

    /** Output endpoints that can be captured in loopback */
    static QList<AudioReactiveCapture::Device> devices()
    {
        QList<AudioReactiveCapture::Device> list;
        const bool comInit = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));

        IMMDeviceEnumerator *enumerator = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                       __uuidof(IMMDeviceEnumerator), (void **)&enumerator)))
        {
            IMMDeviceCollection *collection = nullptr;
            if (SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &collection)))
            {
                UINT count = 0;
                collection->GetCount(&count);
                for (UINT i = 0; i < count; i++)
                {
                    IMMDevice *device = nullptr;
                    if (FAILED(collection->Item(i, &device)))
                        continue;

                    AudioReactiveCapture::Device dev;
                    dev.kind = AudioReactiveCapture::Loopback;

                    LPWSTR id = nullptr;
                    if (SUCCEEDED(device->GetId(&id)))
                    {
                        dev.id = QString::fromWCharArray(id);
                        CoTaskMemFree(id);
                    }

                    IPropertyStore *props = nullptr;
                    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &props)))
                    {
                        PROPVARIANT name;
                        PropVariantInit(&name);
                        if (SUCCEEDED(props->GetValue(PKEY_Device_FriendlyName, &name)) &&
                            name.vt == VT_LPWSTR)
                            dev.name = QString::fromWCharArray(name.pwszVal);
                        PropVariantClear(&name);
                        props->Release();
                    }
                    if (dev.name.isEmpty())
                        dev.name = dev.id;

                    list.append(dev);
                    device->Release();
                }
                collection->Release();
            }
            enumerator->Release();
        }

        if (comInit)
            CoUninitialize();
        return list;
    }

signals:
    void dataReady(const QVector<float> &mono, int sampleRate);

private:
    /* WASAPI hands out a packet every ~10 ms. One queued signal per packet
       floods the GUI thread: on Windows WM_PAINT and WM_TIMER are only
       delivered when the message queue is empty, so the UI stops repainting
       and every QTimer stops firing (meters frozen, Stop ignored, flash
       rules never released). The capture thread collects the samples and
       the GUI thread gets them in batches of >= 30 ms, with at most one
       delivery waiting in the queue. */
    void queueSamples(const QVector<float> &mono)
    {
        bool post = false;
        {
            std::lock_guard<std::mutex> lock(m_bufferMutex);
            m_buffer += mono;
            // drop the oldest audio if the GUI thread is busy for long
            const int rate = qMax(1, m_sampleRate.load());
            const int maxSamples = rate * 2;
            if (m_buffer.size() > maxSamples)
                m_buffer.remove(0, m_buffer.size() - maxSamples);
            if (!m_deliveryPending && m_buffer.size() >= rate * 30 / 1000)
            {
                m_deliveryPending = true;
                post = true;
            }
        }
        if (post)
            QMetaObject::invokeMethod(this, &WasapiLoopback::deliver, Qt::QueuedConnection);
    }

    /* GUI thread */
    void deliver()
    {
        QVector<float> batch;
        {
            std::lock_guard<std::mutex> lock(m_bufferMutex);
            batch.swap(m_buffer);
            m_deliveryPending = false;
        }
        m_delivered++;
        if (!batch.isEmpty() && !m_stop)
            emit dataReady(batch, m_sampleRate.load());
    }

    void run(const QString &endpointId)
    {
        std::atomic<int> &result = m_result;
        QString &error = m_threadError;
        const bool comInit = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        IMMDeviceEnumerator *enumerator = nullptr;
        IMMDevice *device = nullptr;
        IAudioClient *client = nullptr;
        IAudioCaptureClient *capture = nullptr;
        WAVEFORMATEX *format = nullptr;

        auto fail = [&](const QString &msg, HRESULT hr)
        {
            error = QString("%1 (0x%2)").arg(msg).arg(quint32(hr), 8, 16, QLatin1Char('0'));
            result = -1;
        };

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL,
                                      __uuidof(IMMDeviceEnumerator), (void **)&enumerator);
        if (FAILED(hr)) { fail("Cannot create the audio device enumerator", hr); goto cleanup; }

        if (endpointId.isEmpty())
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        else
            hr = enumerator->GetDevice(reinterpret_cast<LPCWSTR>(endpointId.utf16()), &device);
        if (FAILED(hr)) { fail("Output device not found", hr); goto cleanup; }

        hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, (void **)&client);
        if (FAILED(hr)) { fail("Cannot open the output device", hr); goto cleanup; }

        hr = client->GetMixFormat(&format);
        if (FAILED(hr)) { fail("Cannot read the device format", hr); goto cleanup; }

        // 200 ms shared mode buffer, loopback of the render stream
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK,
                                2000000, 0, format, nullptr);
        if (FAILED(hr)) { fail("Cannot start loopback capture", hr); goto cleanup; }

        hr = client->GetService(__uuidof(IAudioCaptureClient), (void **)&capture);
        if (FAILED(hr)) { fail("Cannot get the capture service", hr); goto cleanup; }

        hr = client->Start();
        if (FAILED(hr)) { fail("Cannot start the stream", hr); goto cleanup; }

        m_sampleRate = int(format->nSamplesPerSec);
        m_formatText = QString("%1 canais %2 bit (tag %3)").arg(format->nChannels)
                           .arg(format->wBitsPerSample).arg(format->wFormatTag);
        qDebug() << "[MusicReactive] loopback opened:" << m_formatText << m_sampleRate.load() << "Hz";
        result = 1;

        {
            const int channels = format->nChannels;
            bool isFloat = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
            int bits = format->wBitsPerSample;
            if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
            {
                const WAVEFORMATEXTENSIBLE *ext = reinterpret_cast<WAVEFORMATEXTENSIBLE *>(format);
                // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT is {00000003-0000-0010-8000-00aa00389b71}:
                // compare the format tag part, avoiding a link dependency on ksguid
                isFloat = ext->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT &&
                          ext->SubFormat.Data2 == 0x0000 && ext->SubFormat.Data3 == 0x0010;
                bits = format->wBitsPerSample;
            }

            QVector<float> mono;
            ULONGLONG silentSince = GetTickCount64();

            while (!m_stop)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));

                UINT32 packet = 0;
                bool gotData = false;
                while (SUCCEEDED(capture->GetNextPacketSize(&packet)) && packet > 0)
                {
                    BYTE *data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    if (FAILED(capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
                        break;

                    mono.resize(int(frames));
                    for (UINT32 f = 0; f < frames; f++)
                    {
                        float acc = 0.0f;
                        if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT))
                        {
                            for (int c = 0; c < channels; c++)
                            {
                                const size_t idx = size_t(f) * channels + c;
                                if (isFloat && bits == 32)
                                    acc += reinterpret_cast<const float *>(data)[idx];
                                else if (bits == 16)
                                    acc += reinterpret_cast<const int16_t *>(data)[idx] / 32768.0f;
                                else if (bits == 32)
                                    acc += reinterpret_cast<const int32_t *>(data)[idx] / 2147483648.0f;
                            }
                        }
                        mono[int(f)] = acc / float(channels);
                    }

                    capture->ReleaseBuffer(frames);
                    m_packets++;
                    queueSamples(mono);
                    gotData = true;
                }

                // Nothing is playing: WASAPI sends no packets at all, feed
                // silence so that the meters fall back to zero
                const ULONGLONG now = GetTickCount64();
                if (gotData)
                    silentSince = now;
                else if (now - silentSince >= 50)
                {
                    mono.fill(0.0f, m_sampleRate * int(now - silentSince) / 1000);
                    queueSamples(mono);
                    silentSince = now;
                }
            }
        }

        client->Stop();

    cleanup:
        if (capture) capture->Release();
        if (format) CoTaskMemFree(format);
        if (client) client->Release();
        if (device) device->Release();
        if (enumerator) enumerator->Release();
        if (comInit) CoUninitialize();
        if (result.load() == 0)
            result = -1;
    }

private:
    std::thread m_thread;
    std::atomic<bool> m_stop;
    std::atomic<int> m_result;   ///< 0 opening, 1 running, -1 failed
    QString m_threadError;       ///< written by the thread before m_result = -1
    std::atomic<int> m_sampleRate;
    std::atomic<qint64> m_packets { 0 };
    std::atomic<qint64> m_delivered { 0 };
    QString m_formatText;             ///< written before m_result = 1
    std::mutex m_bufferMutex;
    QVector<float> m_buffer;          ///< filled by the capture thread
    bool m_deliveryPending = false;   ///< guarded by m_bufferMutex
};

#else

/* Other platforms: the system output is reached through monitor capture
 * devices, so there is no native loopback backend */
class WasapiLoopback final : public QObject
{
    Q_OBJECT
public:
    explicit WasapiLoopback(QObject *parent = nullptr) : QObject(parent) {}
    bool start(const QString &, QString &error)
    {
        error = QObject::tr("Loopback capture is only available on Windows");
        return false;
    }
    void stop() {}
    QString diagnostics() const { return QString(); }
    static QList<AudioReactiveCapture::Device> devices() { return {}; }
signals:
    void dataReady(const QVector<float> &mono, int sampleRate);
};

#endif

/*****************************************************************************
 * AudioReactiveCapture
 *****************************************************************************/

AudioReactiveCapture::AudioReactiveCapture(QObject *parent)
    : QObject(parent)
    , m_running(false)
    , m_sampleRate(44100)
    , m_audioSource(nullptr)
    , m_inputDevice(nullptr)
    , m_inputChannels(1)
    , m_inputSampleFormat(QAudioFormat::Int16)
    , m_loopback(nullptr)
{
    qRegisterMetaType<QVector<float>>("QVector<float>");
}

AudioReactiveCapture::~AudioReactiveCapture()
{
    stop();
}

bool AudioReactiveCapture::hasNativeLoopback()
{
#if defined(Q_OS_WIN)
    return true;
#else
    return false;
#endif
}

QList<AudioReactiveCapture::Device> AudioReactiveCapture::availableDevices()
{
    QList<Device> list;

    // System sound first: it is what most users want for "music reactive"
    for (const Device &dev : WasapiLoopback::devices())
    {
        Device d = dev;
        d.name = tr("System sound: %1").arg(dev.name);
        list.append(d);
    }

    const QAudioDevice defaultInput = QMediaDevices::defaultAudioInput();
    for (const QAudioDevice &input : QMediaDevices::audioInputs())
    {
        Device d;
        d.kind = Input;
        d.id = QString::fromUtf8(input.id());
        d.name = input.description();
        // PulseAudio/PipeWire monitors capture what the PC is playing
        d.isMonitor = d.id.endsWith(QLatin1String(".monitor")) ||
                      d.name.startsWith(QLatin1String("Monitor of"), Qt::CaseInsensitive);
        if (d.isMonitor)
            d.name = tr("System sound: %1").arg(d.name);
        if (input.id() == defaultInput.id())
            d.name += tr(" (default)");

        if (d.isMonitor)
        {
            // list monitors right after the loopback devices
            int pos = 0;
            while (pos < list.count() && (list.at(pos).kind == Loopback || list.at(pos).isMonitor))
                pos++;
            list.insert(pos, d);
        }
        else
        {
            list.append(d);
        }
    }

    return list;
}

bool AudioReactiveCapture::start(const Device &device)
{
    stop();
    m_error.clear();
    m_device = device;

    if (device.kind == Loopback)
    {
        m_loopback = new WasapiLoopback(this);
        connect(m_loopback, &WasapiLoopback::dataReady,
                this, &AudioReactiveCapture::slotLoopbackData, Qt::QueuedConnection);
        if (!m_loopback->start(device.id, m_error))
        {
            qWarning() << "[MusicReactive] loopback start failed:" << m_error;
            delete m_loopback;
            m_loopback = nullptr;
            return false;
        }
    }
    else if (!startInput(device))
    {
        return false;
    }

    m_running = true;
    emit stateChanged(true);
    return true;
}

bool AudioReactiveCapture::startInput(const Device &device)
{
    QAudioDevice audioDevice = QMediaDevices::defaultAudioInput();
    if (!device.id.isEmpty())
    {
        bool found = false;
        for (const QAudioDevice &input : QMediaDevices::audioInputs())
        {
            if (QString::fromUtf8(input.id()) == device.id)
            {
                audioDevice = input;
                found = true;
                break;
            }
        }
        if (!found)
        {
            m_error = tr("Audio device not found: %1").arg(device.name);
            return false;
        }
    }

    if (audioDevice.isNull())
    {
        m_error = tr("No audio input device available");
        return false;
    }

    QAudioFormat format;
    format.setSampleRate(44100);
    format.setChannelCount(2);
    format.setSampleFormat(QAudioFormat::Float);
    if (!audioDevice.isFormatSupported(format))
        format = audioDevice.preferredFormat();

    m_sampleRate = format.sampleRate();
    m_inputChannels = qMax(1, format.channelCount());
    m_inputSampleFormat = format.sampleFormat();

    m_audioSource = new QAudioSource(audioDevice, format, this);
    m_audioSource->setBufferSize(m_sampleRate * m_inputChannels * format.bytesPerSample() / 20);
    m_inputBytes = 0;
    m_inputDevice = m_audioSource->start();
    if (m_inputDevice == nullptr || m_audioSource->error() != QAudio::NoError)
    {
        m_error = tr("Cannot open the audio device %1").arg(audioDevice.description());
        delete m_audioSource;
        m_audioSource = nullptr;
        m_inputDevice = nullptr;
        return false;
    }

    connect(m_inputDevice, &QIODevice::readyRead, this, &AudioReactiveCapture::slotReadInput);
    return true;
}

void AudioReactiveCapture::stop()
{
    if (m_loopback)
    {
        m_loopback->stop();
        delete m_loopback;
        m_loopback = nullptr;
    }

    if (m_audioSource)
    {
        m_audioSource->stop();
        delete m_audioSource;
        m_audioSource = nullptr;
        m_inputDevice = nullptr;
    }

    if (m_running)
    {
        m_running = false;
        emit stateChanged(false);
    }
}

void AudioReactiveCapture::slotReadInput()
{
    if (m_inputDevice == nullptr)
        return;

    const QByteArray data = m_inputDevice->readAll();
    m_inputBytes += data.size();
    if (data.isEmpty())
        return;

    int bytesPerSample;
    switch (m_inputSampleFormat)
    {
        case QAudioFormat::UInt8: bytesPerSample = 1; break;
        case QAudioFormat::Int16: bytesPerSample = 2; break;
        default:                  bytesPerSample = 4; break;
    }

    const int frames = data.size() / (bytesPerSample * m_inputChannels);
    QVector<float> mono(frames, 0.0f);
    const char *raw = data.constData();

    for (int f = 0; f < frames; f++)
    {
        float acc = 0.0f;
        for (int c = 0; c < m_inputChannels; c++)
        {
            const int idx = f * m_inputChannels + c;
            switch (m_inputSampleFormat)
            {
                case QAudioFormat::UInt8:
                    acc += (reinterpret_cast<const quint8 *>(raw)[idx] - 128) / 128.0f;
                break;
                case QAudioFormat::Int16:
                    acc += reinterpret_cast<const qint16 *>(raw)[idx] / 32768.0f;
                break;
                case QAudioFormat::Int32:
                    acc += reinterpret_cast<const qint32 *>(raw)[idx] / 2147483648.0f;
                break;
                default:
                    acc += reinterpret_cast<const float *>(raw)[idx];
                break;
            }
        }
        mono[f] = acc / float(m_inputChannels);
    }

    emit samplesReady(mono, m_sampleRate);
}

QString AudioReactiveCapture::diagnostics() const
{
    if (m_loopback != nullptr)
        return m_loopback->diagnostics();
    if (m_audioSource != nullptr)
        return QString("Entrada %1 · %2 Hz · %3 canais · formato %4 · bytes %5 · estado %6")
                .arg(m_device.name).arg(m_sampleRate).arg(m_inputChannels)
                .arg(int(m_inputSampleFormat)).arg(m_inputBytes).arg(int(m_audioSource->state()));
    return QString();
}

void AudioReactiveCapture::slotLoopbackData(const QVector<float> &mono, int sampleRate)
{
    if (m_loopback == nullptr)
        return;
    m_sampleRate = sampleRate;
    emit samplesReady(mono, sampleRate);
}

#include "audioreactivecapture.moc"
