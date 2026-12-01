/*
  Q Light Controller Plus
  audioenvelope.h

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

#ifndef AUDIOENVELOPE_H
#define AUDIOENVELOPE_H

#include <QtGlobal>
#include <QtMath>

/** @addtogroup engine_audio Audio
 * @{
 */

/**
 * Sound-to-light envelope follower for a single audio level (0-255).
 *
 * Raw spectrum levels change on every capture buffer and, sent straight to
 * DMX, make fixtures flicker. Lighting consoles smooth them with:
 *  - Gain:    input sensitivity, in percent (100 = unchanged)
 *  - Attack:  time (ms) to rise towards a louder level (0 = instant)
 *  - Release: time (ms) to fall towards a quieter level (0 = instant)
 *
 * Attack and release are one-pole time constants: after 'attack' ms of a
 * constant louder input, the output has covered ~63% of the distance.
 * With the defaults (gain 100, attack 0, release 0) the output equals the
 * input, so existing projects behave exactly as before.
 */
class AudioEnvelope final
{
public:
    AudioEnvelope() = default;

    static constexpr int DefaultGain = 100;
    static constexpr int MinGain = 10;
    static constexpr int MaxGain = 400;
    static constexpr int MaxTimeMs = 5000;

    void setGain(int percent) { m_gain = qBound(MinGain, percent, MaxGain); }
    int gain() const { return m_gain; }

    void setAttack(int ms) { m_attackMs = qBound(0, ms, MaxTimeMs); }
    int attack() const { return m_attackMs; }

    void setRelease(int ms) { m_releaseMs = qBound(0, ms, MaxTimeMs); }
    int release() const { return m_releaseMs; }

    /** True when gain/attack/release are all at their defaults */
    bool isDefault() const
    {
        return m_gain == DefaultGain && m_attackMs == 0 && m_releaseMs == 0;
    }

    /** Feed a new raw level, @a elapsedMs after the previous one,
     *  and return the smoothed level */
    uchar process(uchar input, qint64 elapsedMs)
    {
        double target = qMin(255.0, double(input) * double(m_gain) / 100.0);
        int timeConstant = target > m_level ? m_attackMs : m_releaseMs;

        if (timeConstant <= 0)
            m_level = target;
        else if (elapsedMs > 0)
            m_level += (target - m_level) * (1.0 - qExp(-double(elapsedMs) / double(timeConstant)));

        return value();
    }

    /** Current smoothed level */
    uchar value() const { return uchar(qBound(0, qRound(m_level), 255)); }

    /** Drop the smoothing state (e.g. when capture restarts) */
    void reset() { m_level = 0.0; }

private:
    int m_gain = DefaultGain;
    int m_attackMs = 0;
    int m_releaseMs = 0;
    double m_level = 0.0;
};

/** @} */

#endif // AUDIOENVELOPE_H
