/*
  Q Light Controller Plus
  audiolab.h

  Audio Lab (QLC+ Ultimate): history of the feedback frequencies found by
  the /audiolab page and the EQ advice for each one. The analysis itself
  (RTA, feedback detector) runs in the browser that has the microphone;
  QLC+ keeps the history in the project and shares the live frames with
  every open page. Nothing here touches the lights or the sound desk.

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

#ifndef AUDIOLAB_H
#define AUDIOLAB_H

#include <QJsonObject>
#include <QJsonArray>
#include <QString>
#include <QList>

/** @addtogroup webaccess Web Access
 * @{
 */

class AudioLabHistory
{
public:
    struct Entry
    {
        double freq = 0;     //! Hz, weighted average of the hits
        int count = 0;       //! times it was a feedback (drives the EQ advice)
        int suspect = 0;     //! times it was only suspicious (narrow peak, maybe music)
        int ring = 0;        //! times the room rang there (near feedback)
        double maxDb = -120; //! loudest level seen (dBFS of the measuring device)
        double q = 0;        //! narrowest measured Q
        qint64 first = 0;    //! ms since epoch
        qint64 last = 0;
        bool cut = false;    //! marked "already corrected on the desk"
    };

    /** Two detections closer than this (fraction of the frequency, about a
     *  quarter tone) are the same feedback frequency */
    static constexpr double MergeTolerance = 0.03;
    static constexpr int MaxEntries = 100;

    enum Kind { Feedback, Suspect, Ring };
    static Kind kindFromString(const QString &k);

    /** Parse the JSON kept in the project; bad input = empty history */
    void load(const QString &json);
    QString save() const;

    /** Add a detection. Returns the index of the entry (new or merged).
     *  Frequencies outside 20 Hz - 20 kHz are ignored (-1). */
    int add(double freq, double db, double q, qint64 nowMs, Kind kind = Feedback);

    /** Mark the entry nearest to @a freq (within the tolerance) as corrected */
    bool setCut(double freq, bool cut);
    bool remove(double freq);
    void clear() { m_entries.clear(); }

    const QList<Entry> &entries() const { return m_entries; }
    int indexOf(double freq) const;

    /** Entries sorted by count (most frequent first) with the EQ advice */
    QJsonArray toJson() const;

    /** EQ advice for one feedback frequency:
     *  { f, q, cutDb (negative), band31 (nearest 1/3 octave graphic EQ
     *    band, Hz), sweep (rounded value for the mid sweep of an analog
     *    desk), note } */
    static QJsonObject advice(double freq, double measuredQ, int count);

    /** Nearest ISO 1/3 octave centre (31 band graphic EQ) */
    static double nearestThirdOctave(double freq);

    /** "1,25 kHz" / "315 Hz" */
    static QString freqLabel(double freq);

private:
    QList<Entry> m_entries;
};

/**
 * Profiles: one history per microphone / room ("Mic roxo · Salão"), kept on
 * this PC (not in the project), so the next play starts from what was learnt.
 * JSON: { active: id, profiles: [ { id, name, note, created, hist: [...] } ] }
 */
class AudioLabProfiles
{
public:
    struct Profile
    {
        QString id;
        QString name;
        QString note;          //! free text: gain, HPF, where the mic was…
        qint64 created = 0;
        AudioLabHistory hist;
        QJsonArray curves;     //! saved RTA curves: { id, name, t, sp: [dB × ≤512] }
    };

    static constexpr int MaxProfiles = 40;
    static constexpr int MaxCurves = 8;
    static constexpr int MaxCurvePoints = 512;

    /** Bad or empty input = one profile "Geral" */
    void load(const QString &json);
    QString save() const;

    const QList<Profile> &profiles() const { return m_profiles; }
    int activeIndex() const;
    Profile &active();
    QString activeId() const { return m_active; }

    /** New profile (name trimmed, max 60 chars, empty = refused), made active.
     *  Returns its id, empty when refused or full */
    QString create(const QString &name, qint64 nowMs, bool copyActive = false);
    bool use(const QString &id);
    bool rename(const QString &id, const QString &name);
    bool setNote(const QString &id, const QString &note);
    /** The last profile is never removed (an empty "Geral" takes its place) */
    bool remove(const QString &id);

    /** Save an RTA curve in the active profile ({ name, sp: [...] }, checked
     *  and trimmed); the oldest goes when there are MaxCurves. Returns its id */
    QString addCurve(const QJsonObject &curve, qint64 nowMs);
    bool removeCurve(const QString &id);

    /** { active, profiles: [ { id, name, note, n (frequencies), last } ] } */
    QJsonObject summary() const;

private:
    void ensureOne();
    QList<Profile> m_profiles;
    QString m_active;
};

/** @} */

#endif
