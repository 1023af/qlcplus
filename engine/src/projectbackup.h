/*
  Q Light Controller Plus
  projectbackup.h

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

#ifndef PROJECTBACKUP_H
#define PROJECTBACKUP_H

#include <QDateTime>
#include <QString>
#include <QList>

/** @addtogroup engine Engine
 * @{
 */

/**
 * Previous versions of a project, so a bad change can be undone.
 *
 * Next to "Show.qxw" a folder "Show.qxw versoes" keeps copies named
 * "Show 2026-12-01 19-55-03 manual.qxw":
 *  - "manual": the file as it was right before each File > Save
 *  - "auto":   snapshots of the autosave, at most one every few minutes
 * Each kind keeps its newest copies only (see maxVersions).
 *
 * Only file operations, no UI: the application decides when to call them.
 */
class ProjectBackup final
{
public:
    enum Kind { Manual, Auto };

    struct Version
    {
        QString path;
        QDateTime time;
        Kind kind;
        qint64 size;
    };

    /** Folder holding the versions of @a projectFile */
    static QString versionsDir(const QString &projectFile);

    /** Autosave file of @a projectFile. Unsaved projects use the user's
     *  application data folder instead of the current directory */
    static QString autosaveFile(const QString &projectFile);

    /** Copy the current @a projectFile into the versions folder before it
     *  gets overwritten by a save. Returns the copy path, empty if there
     *  was nothing to copy */
    static QString backupBeforeSave(const QString &projectFile, int maxVersions = 20);

    /** Keep @a sourceFile (the autosave just written) as an "auto" version
     *  of @a projectFile, unless the newest auto version is younger than
     *  @a minIntervalSecs. Returns the copy path, empty if skipped */
    static QString snapshot(const QString &sourceFile, const QString &projectFile,
                            int minIntervalSecs = 300, int maxVersions = 20);

    /** All the versions of @a projectFile, newest first */
    static QList<Version> versions(const QString &projectFile);

    /** True if @a autosave exists and is newer than @a projectFile (or the
     *  project does not exist): work that was never saved by hand */
    static bool hasNewerAutosave(const QString &projectFile, const QString &autosave);

    /** Delete the oldest versions of @a kind beyond @a maxVersions */
    static void prune(const QString &projectFile, Kind kind, int maxVersions);

    static QString kindName(Kind kind);

private:
    static QString copyAs(const QString &source, const QString &projectFile,
                          Kind kind, const QDateTime &when);
};

/** @} */

#endif
