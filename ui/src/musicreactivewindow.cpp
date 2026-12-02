/*
  Q Light Controller Plus
  musicreactivewindow.cpp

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

#include <QDoubleSpinBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QComboBox>
#include <QCheckBox>
#include <QCloseEvent>
#include <QSettings>
#include <QSpinBox>
#include <QSlider>
#include <QPainter>
#include <QLabel>
#include <QTimer>
#include <cmath>

#include "musicreactivewindow.h"
#include "functionselection.h"
#include "musicreactive.h"
#include "function.h"
#include "doc.h"

#define COL_ENABLED   0
#define COL_TRIGGER   1
#define COL_ACTION    2
#define COL_FUNCTION  3
#define COL_HOLD      4
#define COL_MIN       5
#define COL_MAX       6

typedef MusicReactiveConfig MRC;

MusicReactiveWindow *MusicReactiveWindow::s_instance = nullptr;

/*****************************************************************************
 * LevelMeter: a vertical bar with peak hold and a hit flash
 *****************************************************************************/

class LevelMeter final : public QWidget
{
public:
    LevelMeter(const QString &title, const QColor &color, QWidget *parent = nullptr)
        : QWidget(parent), m_title(title), m_color(color), m_level(0), m_peak(0), m_flash(0)
    {
        setMinimumSize(56, 160);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    }

    void setLevel(double level, bool hit)
    {
        m_level = qBound(0.0, level, 1.0);
        m_peak = qMax(m_level, m_peak - 0.02);
        m_flash = hit ? 1.0 : m_flash * 0.7;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const int labelH = fontMetrics().height() + 6;
        const QRectF bar(8, 4, width() - 16, height() - labelH - 8);

        p.setPen(Qt::NoPen);
        p.setBrush(palette().color(QPalette::Base).darker(130));
        p.drawRoundedRect(bar, 4, 4);

        QRectF fill = bar;
        fill.setTop(bar.bottom() - bar.height() * m_level);
        QColor c = m_color;
        if (m_flash > 0.05)
            c = c.lighter(100 + int(80 * m_flash));
        p.setBrush(c);
        p.drawRoundedRect(fill, 4, 4);

        const double peakY = bar.bottom() - bar.height() * m_peak;
        p.setPen(QPen(m_color.lighter(150), 2));
        p.drawLine(QPointF(bar.left() + 2, peakY), QPointF(bar.right() - 2, peakY));

        p.setPen(palette().color(QPalette::WindowText));
        p.drawText(QRectF(0, height() - labelH, width(), labelH), Qt::AlignCenter, m_title);
    }

private:
    QString m_title;
    QColor m_color;
    double m_level, m_peak, m_flash;
};

/*****************************************************************************
 * Window
 *****************************************************************************/

void MusicReactiveWindow::createAndShow(QWidget *parent, Doc *doc)
{
    if (s_instance == nullptr)
    {
        s_instance = new MusicReactiveWindow(parent, doc);
        s_instance->setAttribute(Qt::WA_DeleteOnClose);
        s_instance->resize(900, 620);
    }
    s_instance->show();
    s_instance->raise();
    s_instance->activateWindow();
}

MusicReactiveWindow::MusicReactiveWindow(QWidget *parent, Doc *doc)
    : QWidget(parent, Qt::Window)
    , m_doc(doc)
    , m_updating(false)
{
    setWindowTitle(tr("Music Reactive"));
    setWindowIcon(QIcon(":/audioinput.png"));
    buildUi();
    refreshDevices();
    loadFromConfig();

    MusicReactive *mr = m_doc->musicReactive();
    connect(mr, &MusicReactive::snapshotUpdated, this, &MusicReactiveWindow::slotSnapshot);
    connect(mr, &MusicReactive::runningChanged, this, &MusicReactiveWindow::slotRunningChanged);
    connect(mr, &MusicReactive::errorOccurred, this, &MusicReactiveWindow::slotError);
    connect(m_doc, &Doc::loaded, this, &MusicReactiveWindow::slotDocLoaded);
    connect(m_doc, &Doc::cleared, this, &MusicReactiveWindow::slotDocLoaded);
    updateRunningState(mr->isRunning());

    // show whether the source is really sending audio
    QTimer *signalTimer = new QTimer(this);
    signalTimer->setInterval(500);
    connect(signalTimer, &QTimer::timeout, this, [this]()
    {
        MusicReactive *engine = m_doc->musicReactive();
        if (!engine->isRunning())
            return;
        const QString base = tr("Listening to: %1").arg(m_deviceCombo->currentText());
        m_statusLabel->setText((engine->receivingAudio() ? base :
                                base + " - " + tr("no audio arriving: play something or choose another source"))
                               + "\n" + tr("Diagnostic: ") + engine->diagnostics());
    });
    signalTimer->start();
}

void MusicReactiveWindow::closeEvent(QCloseEvent *event)
{
    // a capture nobody sees keeps the device busy: stop it unless asked not to
    if (!m_backgroundCheck->isChecked() && m_doc->musicReactive()->isRunning())
        m_doc->musicReactive()->stop();
    QWidget::closeEvent(event);
}

MusicReactiveWindow::~MusicReactiveWindow()
{
    // closeEvent() stopped the engine unless "keep listening" is on
    s_instance = nullptr;
}

void MusicReactiveWindow::buildUi()
{
    QVBoxLayout *main = new QVBoxLayout(this);

    /* Source */
    QGroupBox *sourceBox = new QGroupBox(tr("Audio source"), this);
    QHBoxLayout *sourceLay = new QHBoxLayout(sourceBox);
    m_deviceCombo = new QComboBox(sourceBox);
    m_deviceCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_deviceCombo->setToolTip(tr("Microphone, line-in, or the sound played by this computer "
                                 "(\"System sound\")"));
    m_refreshButton = new QPushButton(tr("Refresh"), sourceBox);
    m_startButton = new QPushButton(tr("Start"), sourceBox);
    m_startButton->setCheckable(true);
    m_startButton->setMinimumWidth(110);
    sourceLay->addWidget(m_deviceCombo, 1);
    sourceLay->addWidget(m_refreshButton);
    sourceLay->addWidget(m_startButton);
    main->addWidget(sourceBox);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);
    main->addWidget(m_statusLabel);

    /* Meters + settings */
    QHBoxLayout *middle = new QHBoxLayout;

    QGroupBox *meterBox = new QGroupBox(tr("Analysis"), this);
    QHBoxLayout *meterLay = new QHBoxLayout(meterBox);
    m_meters[0] = new LevelMeter(tr("Bass"), QColor(230, 70, 70), meterBox);
    m_meters[1] = new LevelMeter(tr("Mid"), QColor(240, 190, 60), meterBox);
    m_meters[2] = new LevelMeter(tr("Treble"), QColor(80, 170, 240), meterBox);
    m_meters[3] = new LevelMeter(tr("Volume"), QColor(140, 200, 120), meterBox);
    for (LevelMeter *m : m_meters)
        meterLay->addWidget(m);

    QVBoxLayout *bpmLay = new QVBoxLayout;
    m_bpmLabel = new QLabel("--", meterBox);
    QFont f = m_bpmLabel->font();
    f.setPointSize(f.pointSize() * 3);
    f.setBold(true);
    m_bpmLabel->setFont(f);
    m_bpmLabel->setAlignment(Qt::AlignCenter);
    m_bpmLabel->setMinimumWidth(120);
    QLabel *bpmCaption = new QLabel(tr("BPM"), meterBox);
    bpmCaption->setAlignment(Qt::AlignCenter);
    m_beatLed = new QLabel(meterBox);
    m_beatLed->setFixedSize(36, 36);
    m_beatLed->setStyleSheet("border-radius: 18px; background: #333;");
    bpmLay->addStretch();
    bpmLay->addWidget(m_bpmLabel);
    bpmLay->addWidget(bpmCaption);
    bpmLay->addWidget(m_beatLed, 0, Qt::AlignHCenter);
    bpmLay->addStretch();
    meterLay->addLayout(bpmLay);
    middle->addWidget(meterBox, 3);

    QGroupBox *setBox = new QGroupBox(tr("Settings"), this);
    QGridLayout *setLay = new QGridLayout(setBox);
    m_sensitivitySlider = new QSlider(Qt::Horizontal, setBox);
    m_sensitivitySlider->setRange(-100, 100);  // log scale 0.1 .. 10
    m_sensitivityLabel = new QLabel(setBox);
    m_autoGainCheck = new QCheckBox(tr("Automatic gain"), setBox);
    m_autoGainCheck->setToolTip(tr("Adapt to the loudness of the music, so that quiet and loud "
                                   "sources use the whole range"));
    m_thresholdSpin = new QDoubleSpinBox(setBox);
    m_thresholdSpin->setRange(1.05, 10.0);
    m_thresholdSpin->setSingleStep(0.1);
    m_thresholdSpin->setToolTip(tr("How much louder than the recent average a sound must be to "
                                   "count as a hit. Lower = more hits"));
    m_syncTempoCheck = new QCheckBox(tr("Drive the QLC+ BPM from the music"), setBox);
    m_syncTempoCheck->setToolTip(tr("Functions using a beat based tempo follow the detected BPM"));

    setLay->addWidget(new QLabel(tr("Sensitivity"), setBox), 0, 0);
    setLay->addWidget(m_sensitivitySlider, 0, 1);
    setLay->addWidget(m_sensitivityLabel, 0, 2);
    setLay->addWidget(m_autoGainCheck, 1, 0, 1, 3);
    setLay->addWidget(new QLabel(tr("Hit threshold"), setBox), 2, 0);
    setLay->addWidget(m_thresholdSpin, 2, 1, 1, 2);
    setLay->addWidget(m_syncTempoCheck, 3, 0, 1, 3);

    m_backgroundCheck = new QCheckBox(tr("Keep listening when this window is closed"), setBox);
    m_backgroundCheck->setToolTip(tr("Off: closing the window stops the audio capture and releases the device"));
    m_backgroundCheck->setChecked(QSettings().value("musicreactive/background", false).toBool());
    connect(m_backgroundCheck, &QCheckBox::toggled, this, [](bool on)
    {
        QSettings().setValue("musicreactive/background", on);
    });
    setLay->addWidget(m_backgroundCheck, 4, 0, 1, 3);
    setLay->setRowStretch(5, 1);
    middle->addWidget(setBox, 2);
    main->addLayout(middle, 2);

    /* Rules */
    QGroupBox *rulesBox = new QGroupBox(tr("Rules"), this);
    QVBoxLayout *rulesLay = new QVBoxLayout(rulesBox);
    m_rulesTable = new QTableWidget(0, 7, rulesBox);
    m_rulesTable->setHorizontalHeaderLabels(QStringList() << tr("On") << tr("Listen to")
                                            << tr("Action") << tr("Function") << tr("Flash (ms)")
                                            << tr("Min %") << tr("Max %"));
    m_rulesTable->horizontalHeader()->setSectionResizeMode(COL_FUNCTION, QHeaderView::Stretch);
    m_rulesTable->verticalHeader()->hide();
    m_rulesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rulesTable->setSelectionMode(QAbstractItemView::SingleSelection);
    rulesLay->addWidget(m_rulesTable);

    QHBoxLayout *ruleButtons = new QHBoxLayout;
    m_addRuleButton = new QPushButton(QIcon(":/edit_add.png"), tr("Add rule"), rulesBox);
    m_removeRuleButton = new QPushButton(QIcon(":/edit_remove.png"), tr("Remove rule"), rulesBox);
    QLabel *help = new QLabel(tr("Flash: run on every hit for the given time · Toggle: start/stop "
                                 "on every hit · Intensity: always running, intensity follows the level"),
                              rulesBox);
    help->setWordWrap(true);
    ruleButtons->addWidget(m_addRuleButton);
    ruleButtons->addWidget(m_removeRuleButton);
    ruleButtons->addWidget(help, 1);
    rulesLay->addLayout(ruleButtons);
    main->addWidget(rulesBox, 3);

    connect(m_refreshButton, &QPushButton::clicked, this, &MusicReactiveWindow::refreshDevices);
    connect(m_startButton, &QPushButton::clicked, this, &MusicReactiveWindow::slotStartStop);
    connect(m_deviceCombo, QOverload<int>::of(&QComboBox::activated),
            this, &MusicReactiveWindow::slotDeviceChanged);
    connect(m_sensitivitySlider, &QSlider::valueChanged, this, &MusicReactiveWindow::slotSettingsChanged);
    connect(m_autoGainCheck, &QCheckBox::toggled, this, &MusicReactiveWindow::slotSettingsChanged);
    connect(m_thresholdSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged),
            this, &MusicReactiveWindow::slotSettingsChanged);
    connect(m_syncTempoCheck, &QCheckBox::toggled, this, &MusicReactiveWindow::slotSettingsChanged);
    connect(m_addRuleButton, &QPushButton::clicked, this, &MusicReactiveWindow::slotAddRule);
    connect(m_removeRuleButton, &QPushButton::clicked, this, &MusicReactiveWindow::slotRemoveRule);
}

void MusicReactiveWindow::refreshDevices()
{
    m_devices = AudioReactiveCapture::availableDevices();
    const MRC &cfg = m_doc->musicReactiveConfig();

    m_deviceCombo->clear();
    int selected = -1;
    for (int i = 0; i < m_devices.count(); i++)
    {
        const AudioReactiveCapture::Device &d = m_devices.at(i);
        m_deviceCombo->addItem(d.name);
        const bool kindMatch = (d.kind == AudioReactiveCapture::Loopback) ==
                               (cfg.sourceKind == MRC::SystemLoopback);
        if (kindMatch && d.id == cfg.deviceId)
            selected = i;
    }

    if (m_devices.isEmpty())
    {
        m_deviceCombo->addItem(tr("No audio device found"));
        m_deviceCombo->setEnabled(false);
        return;
    }

    m_deviceCombo->setEnabled(true);
    if (selected < 0)
    {
        // nothing chosen yet: prefer the system sound, the most common use
        selected = 0;
        slotDeviceChanged(0);
    }
    m_deviceCombo->setCurrentIndex(selected);
}

void MusicReactiveWindow::loadFromConfig()
{
    m_updating = true;
    const MRC &cfg = m_doc->musicReactiveConfig();
    m_sensitivitySlider->setValue(int(std::lround(std::log10(cfg.sensitivity) * 100.0)));
    m_sensitivityLabel->setText(QString("x%1").arg(cfg.sensitivity, 0, 'f', 2));
    m_autoGainCheck->setChecked(cfg.autoGain);
    m_thresholdSpin->setValue(cfg.onsetThreshold);
    m_syncTempoCheck->setChecked(cfg.syncTempo);
    fillRulesTable();
    m_updating = false;
}

void MusicReactiveWindow::fillRulesTable()
{
    m_rulesTable->setRowCount(0);
    const MRC &cfg = m_doc->musicReactiveConfig();
    for (int i = 0; i < cfg.rules.count(); i++)
        addRuleRow(i);
}

void MusicReactiveWindow::addRuleRow(int ruleIndex)
{
    const MRC::Rule &rule = m_doc->musicReactiveConfig().rules.at(ruleIndex);
    const int row = m_rulesTable->rowCount();
    m_rulesTable->insertRow(row);

    QCheckBox *enabled = new QCheckBox(m_rulesTable);
    enabled->setChecked(rule.enabled);
    connect(enabled, &QCheckBox::toggled, this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_ENABLED, enabled);

    QComboBox *trigger = new QComboBox(m_rulesTable);
    trigger->addItems(QStringList() << tr("Bass") << tr("Mid") << tr("Treble") << tr("Beat") << tr("Volume"));
    trigger->setCurrentIndex(int(rule.trigger));
    connect(trigger, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_TRIGGER, trigger);

    QComboBox *action = new QComboBox(m_rulesTable);
    action->addItems(QStringList() << tr("Flash") << tr("Toggle") << tr("Intensity"));
    action->setCurrentIndex(int(rule.action));
    connect(action, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_ACTION, action);

    Function *func = m_doc->function(rule.functionId);
    QPushButton *funcButton = new QPushButton(func ? func->name() : tr("Choose function..."), m_rulesTable);
    funcButton->setProperty("functionId", rule.functionId);
    connect(funcButton, &QPushButton::clicked, this, &MusicReactiveWindow::slotSelectFunction);
    m_rulesTable->setCellWidget(row, COL_FUNCTION, funcButton);

    QSpinBox *hold = new QSpinBox(m_rulesTable);
    hold->setRange(10, 60000);
    hold->setSingleStep(10);
    hold->setValue(rule.holdMs);
    connect(hold, QOverload<int>::of(&QSpinBox::valueChanged), this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_HOLD, hold);

    QSpinBox *minI = new QSpinBox(m_rulesTable);
    minI->setRange(0, 100);
    minI->setValue(int(std::lround(rule.minIntensity * 100)));
    connect(minI, QOverload<int>::of(&QSpinBox::valueChanged), this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_MIN, minI);

    QSpinBox *maxI = new QSpinBox(m_rulesTable);
    maxI->setRange(0, 100);
    maxI->setValue(int(std::lround(rule.maxIntensity * 100)));
    connect(maxI, QOverload<int>::of(&QSpinBox::valueChanged), this, &MusicReactiveWindow::slotRuleEdited);
    m_rulesTable->setCellWidget(row, COL_MAX, maxI);
}

void MusicReactiveWindow::storeRules()
{
    QList<MRC::Rule> rules;
    for (int row = 0; row < m_rulesTable->rowCount(); row++)
    {
        MRC::Rule r;
        r.enabled = qobject_cast<QCheckBox *>(m_rulesTable->cellWidget(row, COL_ENABLED))->isChecked();
        r.trigger = MRC::Trigger(qobject_cast<QComboBox *>(m_rulesTable->cellWidget(row, COL_TRIGGER))->currentIndex());
        r.action = MRC::Action(qobject_cast<QComboBox *>(m_rulesTable->cellWidget(row, COL_ACTION))->currentIndex());
        r.functionId = m_rulesTable->cellWidget(row, COL_FUNCTION)->property("functionId").toUInt();
        r.holdMs = qobject_cast<QSpinBox *>(m_rulesTable->cellWidget(row, COL_HOLD))->value();
        r.minIntensity = qobject_cast<QSpinBox *>(m_rulesTable->cellWidget(row, COL_MIN))->value() / 100.0;
        r.maxIntensity = qobject_cast<QSpinBox *>(m_rulesTable->cellWidget(row, COL_MAX))->value() / 100.0;
        rules.append(r);
    }

    MusicReactive *mr = m_doc->musicReactive();
    // functions no longer driven by a rule must not stay overridden
    mr->releaseAll();
    m_doc->musicReactiveConfig().rules = rules;
    m_doc->setModified();
}

void MusicReactiveWindow::updateRunningState(bool running)
{
    m_startButton->setChecked(running);
    m_startButton->setText(running ? tr("Stop") : tr("Start"));
    m_deviceCombo->setEnabled(!running && !m_devices.isEmpty());
    m_refreshButton->setEnabled(!running);
    if (running)
        m_statusLabel->setText(tr("Listening to: %1").arg(m_deviceCombo->currentText()));
    else if (m_statusLabel->text().startsWith(tr("Listening to")))
        m_statusLabel->clear();
    if (!running)
        slotSnapshot();
}

void MusicReactiveWindow::slotStartStop()
{
    MusicReactive *mr = m_doc->musicReactive();
    if (mr->isRunning())
    {
        mr->stop();
    }
    else
    {
        m_statusLabel->clear();
        if (!mr->start())
            m_startButton->setChecked(false);
    }
}

void MusicReactiveWindow::slotDeviceChanged(int index)
{
    if (index < 0 || index >= m_devices.count())
        return;

    const AudioReactiveCapture::Device &d = m_devices.at(index);
    MRC &cfg = m_doc->musicReactiveConfig();
    cfg.sourceKind = d.kind == AudioReactiveCapture::Loopback ? MRC::SystemLoopback : MRC::InputDevice;
    cfg.deviceId = d.id;
    cfg.deviceName = d.name;
    m_doc->setModified();
}

void MusicReactiveWindow::slotSettingsChanged()
{
    if (m_updating)
        return;

    MRC &cfg = m_doc->musicReactiveConfig();
    cfg.sensitivity = std::pow(10.0, m_sensitivitySlider->value() / 100.0);
    cfg.autoGain = m_autoGainCheck->isChecked();
    cfg.onsetThreshold = m_thresholdSpin->value();
    cfg.syncTempo = m_syncTempoCheck->isChecked();
    m_sensitivityLabel->setText(QString("x%1").arg(cfg.sensitivity, 0, 'f', 2));
    m_doc->musicReactive()->applySettings();
    m_doc->setModified();
}

void MusicReactiveWindow::slotSnapshot()
{
    const MusicReactive::Snapshot &s = m_doc->musicReactive()->lastSnapshot();
    for (int b = 0; b < 3; b++)
        m_meters[b]->setLevel(s.level[b], s.hit[b]);
    m_meters[3]->setLevel(s.volume, s.hit[0] || s.hit[1] || s.hit[2]);

    m_bpmLabel->setText(s.bpm > 0 ? QString::number(int(std::lround(s.bpm))) : QStringLiteral("--"));
    if (s.beat)
    {
        m_beatLed->setStyleSheet("border-radius: 18px; background: #f04040;");
        QTimer::singleShot(100, m_beatLed, [this]()
        {
            m_beatLed->setStyleSheet("border-radius: 18px; background: #333;");
        });
    }
}

void MusicReactiveWindow::slotRunningChanged(bool running)
{
    updateRunningState(running);
}

void MusicReactiveWindow::slotError(const QString &message)
{
    m_statusLabel->setText(tr("Cannot start: %1").arg(message));
    updateRunningState(false);
}

void MusicReactiveWindow::slotAddRule()
{
    m_doc->musicReactiveConfig().rules.append(MRC::Rule());
    addRuleRow(m_doc->musicReactiveConfig().rules.count() - 1);
    m_doc->setModified();
    m_rulesTable->selectRow(m_rulesTable->rowCount() - 1);
}

void MusicReactiveWindow::slotRemoveRule()
{
    const int row = m_rulesTable->currentRow();
    if (row < 0)
        return;
    m_rulesTable->removeRow(row);
    storeRules();
}

void MusicReactiveWindow::slotRuleEdited()
{
    if (m_updating)
        return;
    storeRules();
}

void MusicReactiveWindow::slotSelectFunction()
{
    QPushButton *button = qobject_cast<QPushButton *>(sender());
    if (button == nullptr)
        return;

    FunctionSelection fs(this, m_doc);
    fs.setMultiSelection(false);
    if (fs.exec() != QDialog::Accepted || fs.selection().isEmpty())
        return;

    const quint32 fid = fs.selection().first();
    Function *func = m_doc->function(fid);
    button->setProperty("functionId", fid);
    button->setText(func ? func->name() : tr("Choose function..."));
    storeRules();
}

void MusicReactiveWindow::slotDocLoaded()
{
    refreshDevices();
    loadFromConfig();
}
