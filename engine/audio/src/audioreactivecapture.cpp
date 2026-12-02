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
#include <QTimer>
#include <QElapsedTimer>

#include "audioreactivecapture.h"

#if defined(Q_OS_WIN)
#include <atomic>
#include <thread>
#include <mutex>
#include <memory>
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <functiondiscoverykeys_devpkey.h>
#include <mmreg.h>

/*****************************************************************************
 * WASAPI loopback (Windows)
 *****************************************************************************/

/* Everything the capture thread touches lives here, owned by a shared
   pointer: if a driver call never returns, stop() can give the thread up
   without the GUI waiting for it and without anything being freed under it */
struct WasapiShared
{
    std::atomic<bool> stop { false };
    std::atomic<int> result { 0 };       ///< 0 opening, 1 running, -1 failed
    std::atomic<bool> finished { false };
    std::atomic<int> sampleRate { 0 };
    std::atomic<qint64> packets { 0 };
    std::atomic<qint64> frames { 0 };
    std::atomic<qint64> silentFeeds { 0 };
    std::atomic<qint64> errors { 0 };
    std::atomic<quint32> lastError { 0 };
    std::mutex mutex;                    ///< guards the fields below
    QString error;
    QString formatText;
    QVector<float> buffer;
};

class WasapiLoopback final
{
public:
    WasapiLoopback() = default;
    ~WasapiLoopback() { stop(); }

    /** @a endpointId empty = default output device. Returns false and
     *  sets @a error when the stream cannot be opened. */
    bool start(const QString &endpointId, QString &error)
    {
        stop();
        m_shared = std::make_shared<WasapiShared>();
        std::shared_ptr<WasapiShared> shared = m_shared;
        m_thread = std::thread([shared, endpointId]() { run(shared, endpointId); });

        // wait for the stream to be opened (or to fail), not forever
        QElapsedTimer waited;
        waited.start();
        while (m_shared->result.load() == 0 && waited.elapsed() < 4000)
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

        if (m_shared->result.load() == 1)
            return true;

        if (m_shared->result.load() == 0)
            error = QObject::tr("Windows did not open the device within 4 seconds");
        else
        {
            std::lock_guard<std::mutex> lock(m_shared->mutex);
            error = m_shared->error;
        }
        stop();
        return false;
    }

    /** Never blocks for long: a thread stuck in the driver is left behind */
    void stop()
    {
        if (!m_shared)
            return;
        m_shared->stop = true;
        if (m_thread.joinable())
        {
            QElapsedTimer t;
            t.start();
            while (!m_shared->finished.load() && t.elapsed() < 1500)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            if (m_shared->finished.load())
                m_thread.join();
            else
            {
                qWarning() << "[MusicReactive] capture thread did not stop in 1.5 s: left behind";
                m_thread.detach();
            }
            qDebug() << "[MusicReactive] loopback stopped in" << t.elapsed() << "ms";
        }
        m_shared.reset();
    }

    /** GUI thread: the audio collected since the last call */
    QVector<float> take(int &sampleRate)
    {
        QVector<float> batch;
        if (!m_shared)
            return batch;
        std::lock_guard<std::mutex> lock(m_shared->mutex);
        batch.swap(m_shared->buffer);
        sampleRate = m_shared->sampleRate.load();
        return batch;
    }

    QString diagnostics() const
    {
        if (!m_shared)
            return QString();
        QString format;
        {
            std::lock_guard<std::mutex> lock(m_shared->mutex);
            format = m_shared->formatText;
        }
        QString text = QString("WASAPI loopback %1 · %2 Hz · pacotes %3 · frames %4 · silêncio %5")
                .arg(format).arg(m_shared->sampleRate.load())
                .arg(m_shared->packets.load()).arg(m_shared->frames.load())
                .arg(m_shared->silentFeeds.load());
        if (m_shared->errors.load() > 0)
            text += QString(" · erros %1 (último 0x%2)").arg(m_shared->errors.load())
                    .arg(m_shared->lastError.load(), 8, 16, QLatin1Char('0'));
        if (m_shared->finished.load())
            text += QString(" · captura terminou");
        return text;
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

private:
    static void push(const std::shared_ptr<WasapiShared> &sh, const QVector<float> &mono)
    {
        std::lock_guard<std::mutex> lock(sh->mutex);
        sh->buffer += mono;
        // the GUI thread did not collect for 2 s: drop the oldest audio
        const int maxSamples = qMax(1, sh->sampleRate.load()) * 2;
        if (sh->buffer.size() > maxSamples)
            sh->buffer.remove(0, sh->buffer.size() - maxSamples);
    }

    static void run(std::shared_ptr<WasapiShared> sh, QString endpointId)
    {
        const bool comInit = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        IMMDeviceEnumerator *enumerator = nullptr;
        IMMDevice *device = nullptr;
        IAudioClient *client = nullptr;
        IAudioCaptureClient *capture = nullptr;
        WAVEFORMATEX *format = nullptr;

        auto fail = [&](const QString &msg, HRESULT hr)
        {
            {
                std::lock_guard<std::mutex> lock(sh->mutex);
                sh->error = QString("%1 (0x%2)").arg(msg).arg(quint32(hr), 8, 16, QLatin1Char('0'));
            }
            sh->result = -1;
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

        {
            const int channels = qMax(1, int(format->nChannels));
            bool isFloat = format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
            const int bits = format->wBitsPerSample;
            if (format->wFormatTag == WAVE_FORMAT_EXTENSIBLE)
            {
                const WAVEFORMATEXTENSIBLE *ext = reinterpret_cast<WAVEFORMATEXTENSIBLE *>(format);
                // KSDATAFORMAT_SUBTYPE_IEEE_FLOAT is {00000003-0000-0010-8000-00aa00389b71}:
                // compare the format tag part, avoiding a link dependency on ksguid
                isFloat = ext->SubFormat.Data1 == WAVE_FORMAT_IEEE_FLOAT &&
                          ext->SubFormat.Data2 == 0x0000 && ext->SubFormat.Data3 == 0x0010;
            }
            sh->sampleRate = int(format->nSamplesPerSec);
            {
                std::lock_guard<std::mutex> lock(sh->mutex);
                sh->formatText = QString("%1 canais %2 bit %3").arg(channels).arg(bits)
                                     .arg(isFloat ? "float" : "int");
            }
            qDebug() << "[MusicReactive] loopback opened:" << channels << "ch" << bits << "bit"
                     << (isFloat ? "float" : "int") << sh->sampleRate.load() << "Hz";
            sh->result = 1;

            QVector<float> mono;
            ULONGLONG silentSince = GetTickCount64();

            while (!sh->stop.load())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));

                bool gotData = false;
                // bounded: a driver that keeps reporting packets cannot keep
                // this loop from seeing stop
                for (int guard = 0; guard < 64 && !sh->stop.load(); guard++)
                {
                    UINT32 packet = 0;
                    hr = capture->GetNextPacketSize(&packet);
                    if (FAILED(hr))
                    {
                        sh->errors++;
                        sh->lastError = quint32(hr);
                        break;
                    }
                    if (packet == 0)
                        break;

                    BYTE *data = nullptr;
                    UINT32 frames = 0;
                    DWORD flags = 0;
                    hr = capture->GetBuffer(&data, &frames, &flags, nullptr, nullptr);
                    if (FAILED(hr))
                    {
                        sh->errors++;
                        sh->lastError = quint32(hr);
                        break;
                    }

                    mono.resize(int(frames));
                    for (UINT32 f = 0; f < frames; f++)
                    {
                        float acc = 0.0f;
                        if (data != nullptr && !(flags & AUDCLNT_BUFFERFLAGS_SILENT))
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
                                else if (bits == 24)
                                {
                                    const uint8_t *b = reinterpret_cast<const uint8_t *>(data) + idx * 3;
                                    const int32_t v = int32_t((uint32_t(b[0]) << 8) | (uint32_t(b[1]) << 16) | (uint32_t(b[2]) << 24));
                                    acc += v / 2147483648.0f;
                                }
                            }
                        }
                        mono[int(f)] = acc / float(channels);
                    }

                    capture->ReleaseBuffer(frames);
                    sh->packets++;
                    sh->frames += frames;
                    if (frames == 0)
                        break;
                    push(sh, mono);
                    gotData = true;
                }

                // A device lost (unplugged, format changed) never recovers: stop here
                if (hr == AUDCLNT_E_DEVICE_INVALIDATED || hr == AUDCLNT_E_SERVICE_NOT_RUNNING)
                {
                    std::lock_guard<std::mutex> lock(sh->mutex);
                    sh->error = QString("Device lost (0x%1)").arg(quint32(hr), 8, 16, QLatin1Char('0'));
                    break;
                }

                // Nothing is playing: WASAPI sends no packets at all, feed
                // silence so that the meters fall back to zero
                const ULONGLONG now = GetTickCount64();
                if (gotData)
                    silentSince = now;
                else if (now - silentSince >= 50)
                {
                    mono.fill(0.0f, sh->sampleRate.load() * int(now - silentSince) / 1000);
                    push(sh, mono);
                    sh->silentFeeds++;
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
        if (sh->result.load() == 0)
            sh->result = -1;
        sh->finished = true;
    }

    std::shared_ptr<WasapiShared> m_shared;
    std::thread m_thread;
};

#else

/* Other platforms: the system output is reached through monitor capture
   devices (PulseAudio/PipeWire), listed as normal inputs */
class WasapiLoopback final
{
public:
    bool start(const QString &, QString &error)
    {
        error = QObject::tr("Loopback capture is only available on Windows");
        return false;
    }
    void stop() {}
    QVector<float> take(int &) { return QVector<float>(); }
    QString diagnostics() const { return QString(); }
    static QList<AudioReactiveCapture::Device> devices() { return {}; }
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
    , m_pollTimer(new QTimer(this))
{
    m_pollTimer->setInterval(20);
    connect(m_pollTimer, &QTimer::timeout, this, &AudioReactiveCapture::slotPollLoopback);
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
        m_loopback = new WasapiLoopback();
        if (!m_loopback->start(device.id, m_error))
        {
            qWarning() << "[MusicReactive] loopback start failed:" << m_error;
            delete m_loopback;
            m_loopback = nullptr;
            return false;
        }
        m_pollTimer->start();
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
    m_pollTimer->stop();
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

void AudioReactiveCapture::slotPollLoopback()
{
    if (m_loopback == nullptr)
        return;
    int rate = 0;
    const QVector<float> mono = m_loopback->take(rate);
    if (mono.isEmpty() || rate <= 0)
        return;
    m_sampleRate = rate;
    emit samplesReady(mono, rate);
}

