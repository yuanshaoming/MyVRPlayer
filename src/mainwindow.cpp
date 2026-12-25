#include "mainwindow.h"
#include <QAction>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <cmath>
#include <QMenuBar>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QStandardPaths>
#include <QStatusBar>
#include <QVBoxLayout>


MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QString::fromUtf8("录音时间线播放器"));
    resize(1100, 720);
    QWidget *body = new QWidget(this);
    setCentralWidget(body);
    QVBoxLayout *layout = new QVBoxLayout(body);
    layout->setContentsMargins(18, 14, 18, 14);
    layout->setSpacing(10);
    QPushButton *open = new QPushButton(QString::fromUtf8("打开 WAV…"));
    open->setObjectName("openFile");
    QHBoxLayout *header = new QHBoxLayout;
    header->addWidget(open);
    QLabel *hint = new QLabel(QString::fromUtf8("文件名：RECyyyyMMddHHmmss.wav  ·  左键定位 / 滚轮缩放 / 中键平移"));
    header->addWidget(hint); header->addStretch(); layout->addLayout(header);
    m_information = new QLabel(QString::fromUtf8("尚未打开录音文件"));
    m_information->setTextFormat(Qt::PlainText);
    m_information->setWordWrap(true);
    m_information->setTextInteractionFlags(Qt::TextSelectableByMouse);
    layout->addWidget(m_information);
    layout->addWidget(new QLabel(QString::fromUtf8("全程概览")));
    m_overview = new TimelineWidget(true); m_overview->setObjectName("overview");
    layout->addWidget(m_overview, 1);
    layout->addWidget(new QLabel(QString::fromUtf8("局部时间线 · 相对幅度（固定满幅刻度）")));
    m_detail = new TimelineWidget(false); m_detail->setObjectName("detail");
    layout->addWidget(m_detail, 3);
    m_scroll = new QScrollBar(Qt::Horizontal); m_scroll->setRange(0, 1000000);
    layout->addWidget(m_scroll);
    QHBoxLayout *jump = new QHBoxLayout;
    jump->addWidget(new QLabel(QString::fromUtf8("非静音阈值")));
    m_threshold = new QSpinBox; m_threshold->setObjectName("silenceThreshold");
    m_threshold->setRange(-80, 0); m_threshold->setValue(-40);
    m_threshold->setSuffix(QString::fromUtf8(" dBFS"));
    m_threshold->setToolTip(QString::fromUtf8("默认 -40 dBFS 为数字满幅的 1%；连续静音至少 1 秒才分段。"));
    jump->addWidget(m_threshold);
    m_jump = new QPushButton(QString::fromUtf8("跳转")); m_jump->setObjectName("jump");
    m_jump->setToolTip(QString::fromUtf8("跳至下一非静音段"));
    jump->addWidget(m_jump); jump->addStretch(); layout->addLayout(jump);
    QHBoxLayout *controls = new QHBoxLayout;
    m_play = new QPushButton(QString::fromUtf8("播放")); m_play->setObjectName("play");
    QPushButton *stop = new QPushButton(QString::fromUtf8("停止")); stop->setObjectName("stop");
    QPushButton *back = new QPushButton(QString::fromUtf8("−5 秒"));
    QPushButton *forward = new QPushButton(QString::fromUtf8("+5 秒"));
    for (QPushButton *button : {m_play, stop, back, forward}) controls->addWidget(button);
    controls->addStretch(); controls->addWidget(new QLabel(QString::fromUtf8("降噪")));
    QComboBox *denoise = new QComboBox; denoise->setObjectName("noiseReduction");
    denoise->addItems(QStringList() << QString::fromUtf8("关闭") << QString::fromUtf8("轻度") << QString::fromUtf8("标准"));
    denoise->setToolTip(QString::fromUtf8("仅影响播放；轻度优先保留细节，标准加强降噪。切换时可能短暂停顿。"));
    controls->addWidget(denoise);
    controls->addWidget(new QLabel(QString::fromUtf8("音量")));
    QSlider *volume = new QSlider(Qt::Horizontal); volume->setRange(0, 100); volume->setValue(80); volume->setMaximumWidth(160);
    controls->addWidget(volume); layout->addLayout(controls);
    m_position = new QLabel(QString::fromUtf8("相对时间 00:00:00.000"));
    m_position->setObjectName("position"); layout->addWidget(m_position);
    m_progress = new QProgressBar; m_progress->setRange(0, 100); m_progress->setMaximumWidth(160);
    m_analysisStatus = new QLabel(QString::fromUtf8("等待打开文件"));
    statusBar()->addWidget(m_analysisStatus, 1); statusBar()->addPermanentWidget(m_progress);
    m_fileControls = QList<QWidget *>() << m_play << stop << back << forward << m_threshold << m_jump << m_scroll << denoise;
    for (QWidget *control : m_fileControls) control->setEnabled(false);
    QAction *openAction = menuBar()->addMenu(QString::fromUtf8("文件"))->addAction(QString::fromUtf8("打开 WAV…"));
    openAction->setShortcut(QKeySequence::Open);
    connect(openAction, &QAction::triggered, this, &MainWindow::chooseFile);
    connect(open, &QPushButton::clicked, this, &MainWindow::chooseFile);
    connect(m_jump, &QPushButton::clicked, this, &MainWindow::jumpToNextSound);
    connect(m_threshold, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this, [this](int) { rebuildActivityIndex(); });
    connect(m_play, &QPushButton::clicked, this, [this]() {
        if (m_player.state() == PlaybackEngine::Playing) m_player.pause(); else m_player.play();
    });
    connect(stop, &QPushButton::clicked, &m_player, &PlaybackEngine::stop);
    connect(back, &QPushButton::clicked, this, [this]() { seek(qMax(qint64(0), m_player.positionMs() - 5000), true); });
    connect(forward, &QPushButton::clicked, this, [this]() { seek(qMin(m_player.info().durationMs(), m_player.positionMs() + 5000), true); });
    connect(volume, &QSlider::valueChanged, &m_player, &PlaybackEngine::setVolume);
    connect(denoise, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            &m_player, &PlaybackEngine::setNoiseReduction);
    connect(&m_player, &PlaybackEngine::positionChanged, this, &MainWindow::updatePosition);
    connect(&m_player, &PlaybackEngine::stateChanged, this, [this](PlaybackEngine::State state) {
        m_play->setText(state == PlaybackEngine::Playing ? QString::fromUtf8("暂停") : QString::fromUtf8("播放"));
        if (state == PlaybackEngine::Closed) {
            ++m_indexJob; m_waveformReady = false;
            for (QWidget *control : m_fileControls) control->setEnabled(false);
        }
    });
    connect(&m_player, &PlaybackEngine::failed, this, [this](const QString &error) { QMessageBox::warning(this, QString::fromUtf8("播放提示"), error); });
    connect(m_overview, &TimelineWidget::seekRequested, this, [this](qint64 ms) { seek(ms, true); });
    connect(m_detail, &TimelineWidget::seekRequested, this, [this](qint64 ms) { seek(ms, false); });
    connect(m_detail, &TimelineWidget::viewportChanged, this, &MainWindow::setViewport);
    connect(m_overview, &TimelineWidget::viewportChanged, this, &MainWindow::setViewport);
    connect(m_scroll, &QScrollBar::valueChanged, this, [this](int value) {
        const qint64 span = m_detail->viewSpan();
        setViewport(qint64(double(value) / 1000000 * (m_player.info().durationMs() - span)), span);
    });
}

MainWindow::~MainWindow()
{
    cancelAnalysis();
    disconnect(&m_player, nullptr, this, nullptr);
    m_player.close();
}

void MainWindow::chooseFile()
{
    QString directory = QSettings().value("lastAudioDirectory").toString();
    if (!QFileInfo(directory).isDir()) directory.clear();
    const QString path = QFileDialog::getOpenFileName(this, QString::fromUtf8("打开录音"), directory, QString::fromUtf8("WAV 录音 (*.wav *.WAV);;所有文件 (*)"));
    if (!path.isEmpty()) openFile(path);
}

void MainWindow::cancelAnalysis()
{
    ++m_job;
    ++m_indexJob; m_waveformReady = false;
    if (m_analyzer) { m_analyzer->cancel(); m_analyzer->wait(); delete m_analyzer; m_analyzer = nullptr; }
}

bool MainWindow::openFile(const QString &path)
{
    QString error;
    if (!m_player.open(path, &error)) { QMessageBox::warning(this, QString::fromUtf8("打开失败"), error); return false; }
    cancelAnalysis();
    m_waveform.clear();
    m_start = recordingStart(path);
    const AudioInfo &info = m_player.info();
    QSettings().setValue("lastAudioDirectory", QFileInfo(info.path).absolutePath());
    const qint64 duration = info.durationMs();
    const QString range = m_start.isValid()
        ? QString::fromUtf8("录音时间 %1 → %2（录音当地时间）").arg(m_start.toString("yyyy-MM-dd HH:mm:ss"), m_start.addMSecs(duration).toString("yyyy-MM-dd HH:mm:ss.zzz"))
        : QString::fromUtf8("文件名不符合 RECyyyyMMddHHmmss.wav 或日期无效；可使用相对时间播放与点击定位。");
    m_information->setText(QString::fromUtf8("%1\n%2 · %3 Hz · %4 声道 · 时长 %5\n%6")
        .arg(QFileInfo(path).fileName(), info.encoding).arg(info.sampleRate).arg(info.channels).arg(elapsedText(duration), range));
    setWindowTitle(QFileInfo(path).fileName() + QString::fromUtf8(" — 录音时间线播放器"));
    m_overview->setRecording(duration, m_start, &m_waveform);
    m_detail->setRecording(duration, m_start, &m_waveform);
    setViewport(0, qMin(duration, qint64(60000)));
    for (QWidget *control : m_fileControls) control->setEnabled(true);
    m_jump->setEnabled(false);
    updatePosition(0);
    m_progress->setValue(0); m_analysisStatus->setText(QString::fromUtf8("正在分析波形，可播放和点击定位；分析完成后可跳转至下一段声音"));
    m_analyzer = new WaveformWorker(info, QStandardPaths::writableLocation(QStandardPaths::CacheLocation), m_job, this);
    connect(m_analyzer, &WaveformWorker::batchReady, this, [this](quint64 job, const PeakBatch &batch) {
        if (job != m_job) return;
        m_waveform.append(batch); m_overview->update(); m_detail->update();
    });
    connect(m_analyzer, &WaveformWorker::progress, this, [this](quint64 job, int percent) { if (job == m_job) m_progress->setValue(percent); });
    connect(m_analyzer, &WaveformWorker::completed, this, [this](quint64 job, bool) {
        if (job != m_job || m_player.state() == PlaybackEngine::Closed) return;
        m_waveformReady = true;
        rebuildActivityIndex();
    });
    connect(m_analyzer, &WaveformWorker::failed, this, [this](quint64 job, const QString &message) {
        if (job == m_job) m_analysisStatus->setText(QString::fromUtf8("波形分析失败：") + message);
    });
    connect(m_analyzer, &WaveformWorker::warning, this, [this](quint64 job, const QString &message) {
        if (job == m_job) statusBar()->showMessage(message, 15000);
    });
    m_analyzer->start();
    return true;
}

void MainWindow::setViewport(qint64 start, qint64 span)
{
    m_detail->setViewport(start, span);
    start = m_detail->viewStart(); span = m_detail->viewSpan();
    m_overview->setViewport(start, span);
    const qint64 maximum = m_player.info().durationMs() - span;
    const QSignalBlocker blocker(m_scroll);
    m_scroll->setValue(maximum ? int(double(start) / maximum * 1000000) : 0);
    m_scroll->setPageStep(maximum ? qMax(1, int(double(span) / qMax(qint64(1), m_player.info().durationMs()) * 1000000)) : 1000000);
}

void MainWindow::seek(qint64 ms, bool center)
{
    m_player.seekToMs(ms);
    if (center) setViewport(ms - m_detail->viewSpan() / 2, m_detail->viewSpan());
}

void MainWindow::updatePosition(qint64 ms)
{
    m_overview->setPosition(ms); m_detail->setPosition(ms);
    QString text = QString::fromUtf8("相对时间 %1 / %2").arg(elapsedText(ms), elapsedText(m_player.info().durationMs()));
    if (m_start.isValid()) text.prepend(m_start.addMSecs(ms).toString("yyyy-MM-dd HH:mm:ss.zzz") + QString::fromUtf8("    "));
    m_position->setText(text);
    if (m_player.state() == PlaybackEngine::Playing && (ms < m_detail->viewStart() || ms > m_detail->viewStart() + m_detail->viewSpan()))
        setViewport(ms - m_detail->viewSpan() / 4, m_detail->viewSpan());
}

void MainWindow::rebuildActivityIndex()
{
    const quint64 job = ++m_indexJob;
    m_jump->setEnabled(false);
    if (!m_waveformReady || m_player.state() == PlaybackEngine::Closed) return;
    m_activity.reset(float(std::pow(10.0, m_threshold->value() / 20.0)), m_player.info().durationMs());
    m_analysisStatus->setText(QString::fromUtf8("正在生成声音段索引"));
    m_progress->setValue(0);
    QTimer::singleShot(0, this, [this, job]() { advanceActivityIndex(job); });
}

void MainWindow::advanceActivityIndex(quint64 job)
{
    if (job != m_indexJob || !m_waveformReady) return;
    const bool ready = m_activity.advance(m_waveform);
    m_progress->setValue(m_waveform.binCount() ? int(m_activity.processedBins() * 100 / m_waveform.binCount()) : 100);
    if (ready) {
        m_analysisStatus->setText(QString::fromUtf8("声音段索引已就绪"));
        m_jump->setEnabled(true);
    } else {
        QTimer::singleShot(0, this, [this, job]() { advanceActivityIndex(job); });
    }
}

void MainWindow::jumpToNextSound()
{
    if (!m_jump->isEnabled()) return;
    const qint64 ms = m_activity.nextStart(m_player.positionMs());
    if (ms < 0) {
        statusBar()->showMessage(QString::fromUtf8("后面没有符合当前阈值的非静音段"), 10000);
        return;
    }
    statusBar()->clearMessage();
    seek(ms, true);
}
