/*
  Q Light Controller Plus
  audiolab.cpp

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

#include <QJsonDocument>
#include <QLocale>
#include <QUuid>
#include <algorithm>
#include <cmath>

#include "audiolab.h"

void AudioLabHistory::load(const QString &json)
{
    m_entries.clear();
    const QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    for (const QJsonValue &v : root.value("hist").toArray())
    {
        const QJsonObject o = v.toObject();
        Entry e;
        e.freq = o.value("f").toDouble();
        if (!(e.freq >= 20 && e.freq <= 20000))
            continue;
        e.count = qMax(0, o.value("n").toInt(1));
        e.suspect = qMax(0, o.value("s").toInt(0));
        e.ring = qMax(0, o.value("r").toInt(0));
        if (e.count + e.suspect + e.ring == 0)
            e.count = 1;
        e.maxDb = o.value("max").toDouble(-120);
        e.q = o.value("q").toDouble(0);
        e.first = qint64(o.value("first").toDouble());
        e.last = qint64(o.value("last").toDouble());
        e.cut = o.value("cut").toBool();
        m_entries.append(e);
        if (m_entries.count() >= MaxEntries)
            break;
    }
}

QString AudioLabHistory::save() const
{
    QJsonArray arr;
    for (const Entry &e : m_entries)
        arr.append(QJsonObject{ { "f", std::round(e.freq * 10) / 10 }, { "n", e.count }, { "s", e.suspect }, { "r", e.ring },
                                { "max", std::round(e.maxDb * 10) / 10 }, { "q", std::round(e.q * 10) / 10 },
                                { "first", double(e.first) }, { "last", double(e.last) }, { "cut", e.cut } });
    return QString::fromUtf8(QJsonDocument(QJsonObject{ { "hist", arr } }).toJson(QJsonDocument::Compact));
}

int AudioLabHistory::indexOf(double freq) const
{
    int best = -1;
    double bestDist = MergeTolerance;
    for (int i = 0; i < m_entries.count(); i++)
    {
        const double d = std::fabs(m_entries.at(i).freq - freq) / freq;
        if (d <= bestDist)
        {
            bestDist = d;
            best = i;
        }
    }
    return best;
}

AudioLabHistory::Kind AudioLabHistory::kindFromString(const QString &k)
{
    if (k == "maybe" || k == "suspect")
        return Suspect;
    if (k == "ring")
        return Ring;
    return Feedback;
}

int AudioLabHistory::add(double freq, double db, double q, qint64 nowMs, Kind kind)
{
    if (!(freq >= 20 && freq <= 20000))
        return -1;
    if (!std::isfinite(db))
        db = -120;
    if (!std::isfinite(q) || q < 0)
        q = 0;

    int i = indexOf(freq);
    if (i >= 0)
    {
        Entry &e = m_entries[i];
        const int seen = e.count + e.suspect + e.ring;
        // weighted average: the frequency of a feedback drifts a little
        e.freq = (e.freq * seen + freq) / (seen + 1);
        if (kind == Feedback)
        {
            e.count++;
            e.cut = false;   // it came back: the correction was not enough
        }
        else if (kind == Suspect)
            e.suspect++;
        else
            e.ring++;
        e.maxDb = qMax(e.maxDb, db);
        if (q > 0)
            e.q = e.q > 0 ? qMax(e.q, q) : q;
        e.last = nowMs;
        return i;
    }

    Entry e;
    e.freq = freq;
    e.count = kind == Feedback ? 1 : 0;
    e.suspect = kind == Suspect ? 1 : 0;
    e.ring = kind == Ring ? 1 : 0;
    e.maxDb = db;
    e.q = q;
    e.first = e.last = nowMs;
    if (m_entries.count() >= MaxEntries)
    {
        // forget the least important: suspects before rings before feedbacks,
        // then the one seen least, then the oldest
        auto weight = [](const Entry &x) { return x.count * 100 + x.ring * 10 + x.suspect; };
        int drop = 0;
        for (int k = 1; k < m_entries.count(); k++)
        {
            const Entry &a = m_entries.at(k), &b = m_entries.at(drop);
            if (weight(a) < weight(b) || (weight(a) == weight(b) && a.last < b.last))
                drop = k;
        }
        m_entries.removeAt(drop);
    }
    m_entries.append(e);
    return m_entries.count() - 1;
}

bool AudioLabHistory::setCut(double freq, bool cut)
{
    const int i = indexOf(freq);
    if (i < 0)
        return false;
    m_entries[i].cut = cut;
    return true;
}

bool AudioLabHistory::remove(double freq)
{
    const int i = indexOf(freq);
    if (i < 0)
        return false;
    m_entries.removeAt(i);
    return true;
}

double AudioLabHistory::nearestThirdOctave(double freq)
{
    static const double bands[] = { 20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500,
                                    630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300,
                                    8000, 10000, 12500, 16000, 20000 };
    double best = bands[0];
    for (double b : bands)
        if (std::fabs(std::log(b / freq)) < std::fabs(std::log(best / freq)))
            best = b;
    return best;
}

QString AudioLabHistory::freqLabel(double freq)
{
    const QLocale pt(QLocale::Portuguese, QLocale::Portugal);
    if (freq >= 1000)
    {
        const double k = freq / 1000.0;
        return pt.toString(k, 'f', k >= 10 ? 1 : 2) + " kHz";
    }
    return pt.toString(qRound(freq)) + " Hz";
}

QJsonObject AudioLabHistory::advice(double freq, double measuredQ, int count)
{
    // a feedback is a narrow peak: a notch narrow enough not to hollow the
    // voice, but wide enough for the frequency drifting a little
    double q = measuredQ > 0 ? measuredQ : 10;
    q = std::round(qBound(6.0, q, 20.0));

    const double cut = count <= 1 ? -3 : count <= 3 ? -6 : -9;

    // value for the mid sweep knob: 2 significant digits
    const double mag = std::pow(10.0, std::floor(std::log10(freq)) - 1);
    const double sweep = std::round(freq / mag) * mag;

    QString note;
    if (freq < 150)
        note = QString::fromUtf8("Grave: liga o corte de graves (HPF / LOW CUT) do micro ou baixa o LOW.");
    else if (freq > 8000)
        note = QString::fromUtf8("Muito agudo, acima do MID da mesa: baixa um pouco o HI ou usa o EQ gráfico.");
    else
        note = QString::fromUtf8("Mesa analógica: MID em %1, corta só o necessário (o Q do MID é largo). "
                                 "EQ gráfico: banda %2.")
                   .arg(freqLabel(sweep), freqLabel(nearestThirdOctave(freq)));
    if (count >= 4)
        note += QString::fromUtf8(" Repete-se muito: afasta o micro da coluna/monitor ou baixa o ganho.");

    return QJsonObject{ { "f", std::round(freq * 10) / 10 }, { "q", q }, { "cutDb", cut },
                        { "band31", nearestThirdOctave(freq) }, { "sweep", sweep },
                        { "label", freqLabel(freq) }, { "note", note } };
}

QJsonArray AudioLabHistory::toJson() const
{
    QList<Entry> sorted = m_entries;
    std::stable_sort(sorted.begin(), sorted.end(), [](const Entry &a, const Entry &b)
    {
        if (a.count != b.count)
            return a.count > b.count;
        if (a.ring != b.ring)
            return a.ring > b.ring;
        if (a.suspect != b.suspect)
            return a.suspect > b.suspect;
        return a.last > b.last;
    });
    QJsonArray arr;
    for (const Entry &e : sorted)
    {
        QJsonObject o = advice(e.freq, e.q, qMax(1, e.count));
        o.insert("n", e.count);
        o.insert("s", e.suspect);
        o.insert("r", e.ring);
        o.insert("kind", e.count > 0 ? "fb" : e.ring > 0 ? "ring" : "maybe");
        o.insert("max", std::round(e.maxDb * 10) / 10);
        o.insert("first", double(e.first));
        o.insert("last", double(e.last));
        o.insert("cut", e.cut);
        arr.append(o);
    }
    return arr;
}

/*********************************************************************
 * Profiles
 *********************************************************************/

static QString cleanName(const QString &name)
{
    return name.simplified().left(60);
}

void AudioLabProfiles::ensureOne()
{
    if (m_profiles.isEmpty())
    {
        Profile p;
        p.id = "geral";
        p.name = "Geral";
        m_profiles.append(p);
    }
    if (activeIndex() < 0)
        m_active = m_profiles.first().id;
}

void AudioLabProfiles::load(const QString &json)
{
    m_profiles.clear();
    const QJsonObject root = QJsonDocument::fromJson(json.toUtf8()).object();
    for (const QJsonValue &v : root.value("profiles").toArray())
    {
        const QJsonObject o = v.toObject();
        Profile p;
        p.id = o.value("id").toString();
        p.name = cleanName(o.value("name").toString());
        if (p.id.isEmpty() || p.name.isEmpty())
            continue;
        bool dup = false;
        for (const Profile &q : m_profiles)
            dup = dup || q.id == p.id;
        if (dup)
            continue;
        p.note = o.value("note").toString().left(1000);
        p.created = qint64(o.value("created").toDouble());
        p.hist.load(QString::fromUtf8(QJsonDocument(QJsonObject{ { "hist", o.value("hist").toArray() } }).toJson(QJsonDocument::Compact)));
        for (const QJsonValue &c : o.value("curves").toArray())
            if (c.isObject() && p.curves.count() < MaxCurves)
                p.curves.append(c);
        m_profiles.append(p);
        if (m_profiles.count() >= MaxProfiles)
            break;
    }
    m_active = root.value("active").toString();
    ensureOne();
}

QString AudioLabProfiles::save() const
{
    QJsonArray arr;
    for (const Profile &p : m_profiles)
    {
        const QJsonArray hist = QJsonDocument::fromJson(p.hist.save().toUtf8()).object().value("hist").toArray();
        arr.append(QJsonObject{ { "id", p.id }, { "name", p.name }, { "note", p.note },
                                { "created", double(p.created) }, { "hist", hist }, { "curves", p.curves } });
    }
    return QString::fromUtf8(QJsonDocument(QJsonObject{ { "active", m_active }, { "profiles", arr } }).toJson(QJsonDocument::Compact));
}

int AudioLabProfiles::activeIndex() const
{
    for (int i = 0; i < m_profiles.count(); i++)
        if (m_profiles.at(i).id == m_active)
            return i;
    return -1;
}

AudioLabProfiles::Profile &AudioLabProfiles::active()
{
    ensureOne();
    return m_profiles[activeIndex()];
}

QString AudioLabProfiles::create(const QString &name, qint64 nowMs, bool copyActive)
{
    const QString n = cleanName(name);
    if (n.isEmpty() || m_profiles.count() >= MaxProfiles)
        return QString();
    Profile p;
    p.id = QUuid::createUuid().toString(QUuid::Id128).left(10);
    p.name = n;
    p.created = nowMs;
    if (copyActive && activeIndex() >= 0)
    {
        p.hist = active().hist;
        p.curves = active().curves;
        p.note = active().note;
    }
    m_profiles.append(p);
    m_active = p.id;
    return p.id;
}

bool AudioLabProfiles::use(const QString &id)
{
    for (const Profile &p : m_profiles)
        if (p.id == id)
        {
            m_active = id;
            return true;
        }
    return false;
}

bool AudioLabProfiles::rename(const QString &id, const QString &name)
{
    const QString n = cleanName(name);
    if (n.isEmpty())
        return false;
    for (Profile &p : m_profiles)
        if (p.id == id)
        {
            p.name = n;
            return true;
        }
    return false;
}

bool AudioLabProfiles::setNote(const QString &id, const QString &note)
{
    for (Profile &p : m_profiles)
        if (p.id == id)
        {
            p.note = note.left(1000);
            return true;
        }
    return false;
}

bool AudioLabProfiles::remove(const QString &id)
{
    for (int i = 0; i < m_profiles.count(); i++)
        if (m_profiles.at(i).id == id)
        {
            m_profiles.removeAt(i);
            ensureOne();
            return true;
        }
    return false;
}

QJsonObject AudioLabProfiles::summary() const
{
    QJsonArray arr;
    for (const Profile &p : m_profiles)
    {
        qint64 last = 0;
        for (const AudioLabHistory::Entry &e : p.hist.entries())
            last = qMax(last, e.last);
        arr.append(QJsonObject{ { "id", p.id }, { "name", p.name }, { "note", p.note },
                                { "n", p.hist.entries().count() }, { "last", double(last) } });
    }
    return QJsonObject{ { "active", m_active }, { "profiles", arr } };
}

QString AudioLabProfiles::addCurve(const QJsonObject &curve, qint64 nowMs)
{
    const QJsonArray in = curve.value("sp").toArray();
    if (in.isEmpty() || in.count() > MaxCurvePoints)
        return QString();
    QJsonArray sp;
    for (const QJsonValue &v : in)
        sp.append(qRound(qBound(-200.0, v.toDouble(-200), 20.0)));
    QString name = cleanName(curve.value("name").toString()).left(40);
    Profile &p = active();
    if (name.isEmpty())
        name = QString("Curva %1").arg(p.curves.count() + 1);
    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(8);
    while (p.curves.count() >= MaxCurves)
        p.curves.removeAt(0);
    p.curves.append(QJsonObject{ { "id", id }, { "name", name }, { "t", double(nowMs) }, { "sp", sp } });
    return id;
}

bool AudioLabProfiles::removeCurve(const QString &id)
{
    Profile &p = active();
    for (int i = 0; i < p.curves.count(); i++)
        if (p.curves.at(i).toObject().value("id").toString() == id)
        {
            p.curves.removeAt(i);
            return true;
        }
    return false;
}
