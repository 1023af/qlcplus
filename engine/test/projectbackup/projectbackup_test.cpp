/*
  Q Light Controller Plus - Unit test
  projectbackup_test.cpp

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

#include <QtTest>

#include "projectbackup_test.h"
#include "projectbackup.h"

QString ProjectBackup_Test::write(const QString &name, const QByteArray &data)
{
    QString path = m_dir->filePath(name);
    QFile f(path);
    if (f.open(QIODevice::WriteOnly) == false)
        return QString();
    f.write(data);
    f.close();
    return path;
}

void ProjectBackup_Test::init()
{
    delete m_dir;
    m_dir = new QTemporaryDir();
    QVERIFY(m_dir->isValid());
}

void ProjectBackup_Test::paths()
{
    QString pf = m_dir->filePath("Hamlet.qxw");
    QCOMPARE(ProjectBackup::versionsDir(pf), m_dir->path() + "/Hamlet.qxw versoes");
    QCOMPARE(ProjectBackup::autosaveFile(pf), m_dir->filePath("Hamlet.autosave.qxw"));

    // unsaved projects never land in the current directory
    QString unsaved = ProjectBackup::autosaveFile(QString());
    QVERIFY(unsaved.endsWith("NewProject.autosave.qxw"));
    QVERIFY(QFileInfo(unsaved).isAbsolute());
}

void ProjectBackup_Test::backupBeforeSave()
{
    QString pf = m_dir->filePath("Hamlet.qxw");
    QVERIFY(ProjectBackup::backupBeforeSave(pf).isEmpty());   // nothing yet

    write("Hamlet.qxw", "versao 1");
    QString copy = ProjectBackup::backupBeforeSave(pf);
    QVERIFY(QFile::exists(copy));
    QVERIFY(copy.endsWith(" manual.qxw"));
    QFile f(copy);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), QByteArray("versao 1"));

    // same second: a second copy is kept, not overwritten
    QString copy2 = ProjectBackup::backupBeforeSave(pf);
    QVERIFY(copy2 != copy && QFile::exists(copy2));

    QList<ProjectBackup::Version> list = ProjectBackup::versions(pf);
    QCOMPARE(list.count(), 2);
    QCOMPARE(list.first().kind, ProjectBackup::Manual);
    QCOMPARE(list.first().size, qint64(8));
}

void ProjectBackup_Test::pruneKeepsNewest()
{
    QString pf = write("Show.qxw", "x");
    QDir().mkpath(ProjectBackup::versionsDir(pf));
    for (int i = 0; i < 6; i++)
    {
        QFile f(ProjectBackup::versionsDir(pf) + QString("/Show 2026-01-0%1 10-00-00 manual.qxw").arg(i + 1));
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("m");
    }
    QFile a(ProjectBackup::versionsDir(pf) + "/Show 2026-01-01 09-00-00 auto.qxw");
    QVERIFY(a.open(QIODevice::WriteOnly));
    a.write("a");
    a.close();

    ProjectBackup::prune(pf, ProjectBackup::Manual, 3);
    QList<ProjectBackup::Version> list = ProjectBackup::versions(pf);
    QCOMPARE(list.count(), 4);                                // 3 manual + the auto one
    QCOMPARE(list.first().time.date(), QDate(2026, 1, 6));   // newest first
    QCOMPARE(list.last().kind, ProjectBackup::Auto);         // other kind untouched
}

void ProjectBackup_Test::snapshotInterval()
{
    QString pf = write("Show.qxw", "projeto");
    QString as = write("Show.autosave.qxw", "autosave 1");

    QString s1 = ProjectBackup::snapshot(as, pf, 300);
    QVERIFY(QFile::exists(s1));
    QVERIFY(s1.endsWith(" auto.qxw"));
    QVERIFY(ProjectBackup::snapshot(as, pf, 300).isEmpty());   // too soon
    QVERIFY(!ProjectBackup::snapshot(as, pf, 0).isEmpty());     // interval passed
    QVERIFY(ProjectBackup::snapshot(as, QString(), 0).isEmpty()); // unsaved project
    QVERIFY(ProjectBackup::snapshot(m_dir->filePath("missing"), pf, 0).isEmpty());
}

static void touch(const QString &path, int secsFromNow)
{
    QFile f(path);
    QVERIFY(f.open(QIODevice::ReadWrite));
    QVERIFY(f.setFileTime(QDateTime::currentDateTime().addSecs(secsFromNow), QFileDevice::FileModificationTime));
}

void ProjectBackup_Test::newerAutosave()
{
    QString pf = m_dir->filePath("Show.qxw");
    QString as = m_dir->filePath("Show.autosave.qxw");
    QVERIFY(!ProjectBackup::hasNewerAutosave(pf, as));

    write("Show.autosave.qxw", "a");
    QVERIFY(ProjectBackup::hasNewerAutosave(pf, as));         // project never saved

    write("Show.qxw", "p");
    touch(pf, 60);
    QVERIFY(!ProjectBackup::hasNewerAutosave(pf, as));        // saved after the autosave
    touch(as, 120);
    QVERIFY(ProjectBackup::hasNewerAutosave(pf, as));
}

void ProjectBackup_Test::otherProjectsIgnored()
{
    QString pf = write("Show.qxw", "x");
    QDir().mkpath(ProjectBackup::versionsDir(pf));
    QFile f(ProjectBackup::versionsDir(pf) + "/Outro 2026-01-01 10-00-00 manual.qxw");
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("o");
    f.close();
    QFile g(ProjectBackup::versionsDir(pf) + "/Show notas.qxw");
    QVERIFY(g.open(QIODevice::WriteOnly));
    g.write("n");
    g.close();
    QVERIFY(ProjectBackup::versions(pf).isEmpty());
}

QTEST_APPLESS_MAIN(ProjectBackup_Test)
