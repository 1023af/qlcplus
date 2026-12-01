/*
  Q Light Controller Plus
  projectbackup.cpp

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

#include <QStandardPaths>
#include <QRegularExpression>
#include <QFileInfo>
#include <QDebug>
#include <QFile>
#include <QDir>

#include "projectbackup.h"

#define TIME_FORMAT "yyyy-MM-dd HH-mm-ss"

QString ProjectBackup::kindName(Kind kind)
{
    return kind == Manual ? QStringLiteral("manual") : QStringLiteral("auto");
}

QString ProjectBackup::versionsDir(const QString &projectFile)
{
    QFileInfo fi(projectFile);
    return fi.absolutePath() + "/" + fi.fileName() + " versoes";
}

QString ProjectBackup::autosaveFile(const QString &projectFile)
{
    if (projectFile.isEmpty())
    {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (dir.isEmpty())
            dir = QDir::tempPath();
        QDir().mkpath(dir);
        return dir + "/NewProject.autosave.qxw";
    }

    QString name = projectFile;
    if (name.endsWith(".qxw", Qt::CaseInsensitive))
        name.chop(4);
    return name + ".autosave.qxw";
}

QString ProjectBackup::copyAs(const QString &source, const QString &projectFile,
                              Kind kind, const QDateTime &when)
{
    QDir dir(versionsDir(projectFile));
    if (!dir.exists() && !QDir().mkpath(dir.absolutePath()))
    {
        qWarning() << "[ProjectBackup] cannot create" << dir.absolutePath();
        return QString();
    }

    QString base = QFileInfo(projectFile).completeBaseName();
    QString target = dir.absoluteFilePath(QString("%1 %2 %3.qxw")
                                          .arg(base, when.toString(TIME_FORMAT), kindName(kind)));
    // two saves in the same second: keep both
    for (int n = 2; QFile::exists(target); n++)
        target = dir.absoluteFilePath(QString("%1 %2 %3 (%4).qxw")
                                      .arg(base, when.toString(TIME_FORMAT), kindName(kind)).arg(n));

    if (!QFile::copy(source, target))
    {
        qWarning() << "[ProjectBackup] cannot copy" << source << "to" << target;
        return QString();
    }
    return target;
}

QString ProjectBackup::backupBeforeSave(const QString &projectFile, int maxVersions)
{
    QFileInfo fi(projectFile);
    if (projectFile.isEmpty() || !fi.exists() || fi.size() == 0)
        return QString();

    QString copy = copyAs(projectFile, projectFile, Manual, fi.lastModified());
    prune(projectFile, Manual, maxVersions);
    return copy;
}

QString ProjectBackup::snapshot(const QString &sourceFile, const QString &projectFile,
                                int minIntervalSecs, int maxVersions)
{
    if (projectFile.isEmpty() || !QFileInfo::exists(sourceFile))
        return QString();

    const QDateTime now = QDateTime::currentDateTime();
    for (const Version &v : versions(projectFile))
    {
        if (v.kind == Auto)
        {
            if (v.time.secsTo(now) < minIntervalSecs)
                return QString();
            break;   // newest auto version is old enough
        }
    }

    QString copy = copyAs(sourceFile, projectFile, Auto, now);
    prune(projectFile, Auto, maxVersions);
    return copy;
}

QList<ProjectBackup::Version> ProjectBackup::versions(const QString &projectFile)
{
    QList<Version> list;
    QDir dir(versionsDir(projectFile));
    if (projectFile.isEmpty() || !dir.exists())
        return list;

    static const QRegularExpression re(
        "(\\d{4}-\\d{2}-\\d{2} \\d{2}-\\d{2}-\\d{2}) (manual|auto)( \\(\\d+\\))?\\.qxw$");
    const QString base = QFileInfo(projectFile).completeBaseName();

    for (const QFileInfo &fi : dir.entryInfoList(QStringList() << "*.qxw", QDir::Files))
    {
        if (!fi.fileName().startsWith(base + " "))
            continue;
        QRegularExpressionMatch m = re.match(fi.fileName());
        if (!m.hasMatch())
            continue;
        Version v;
        v.path = fi.absoluteFilePath();
        v.time = QDateTime::fromString(m.captured(1), TIME_FORMAT);
        v.kind = m.captured(2) == "manual" ? Manual : Auto;
        v.size = fi.size();
        list.append(v);
    }

    std::sort(list.begin(), list.end(), [](const Version &a, const Version &b)
    {
        if (a.time != b.time)
            return a.time > b.time;
        return a.path > b.path;
    });
    return list;
}

bool ProjectBackup::hasNewerAutosave(const QString &projectFile, const QString &autosave)
{
    QFileInfo as(autosave);
    if (!as.exists() || as.size() == 0)
        return false;
    QFileInfo pf(projectFile);
    if (!pf.exists())
        return true;
    return as.lastModified() > pf.lastModified();
}

void ProjectBackup::prune(const QString &projectFile, Kind kind, int maxVersions)
{
    int kept = 0;
    for (const Version &v : versions(projectFile))
    {
        if (v.kind != kind)
            continue;
        if (++kept > qMax(1, maxVersions))
            QFile::remove(v.path);
    }
}
