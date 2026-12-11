#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "playbackengine.h"
#include "timelinewidget.h"
#include <QMainWindow>

class QLabel;
class QSpinBox;
class QPushButton;
class QScrollBar;
class QProgressBar;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
    bool openFile(const QString &path);
private:
    void chooseFile();
    void jumpToNextSound();
    void rebuildActivityIndex();
    void advanceActivityIndex(quint64 job);
    void setViewport(qint64 start, qint64 span);
    void seek(qint64 ms, bool center);
    void updatePosition(qint64 ms);
    void cancelAnalysis();
    PlaybackEngine m_player;
    WaveformData m_waveform;
    ActivityIndex m_activity;
    bool m_waveformReady = false;
    quint64 m_indexJob = 0;
    WaveformWorker *m_analyzer = nullptr;
    quint64 m_job = 0;
    QDateTime m_start;
    QLabel *m_information;
    QLabel *m_position;
    QLabel *m_analysisStatus;
    TimelineWidget *m_overview;
    TimelineWidget *m_detail;
    QScrollBar *m_scroll;
    QSpinBox *m_threshold;
    QPushButton *m_jump;
    QPushButton *m_play;
    QProgressBar *m_progress;
    QList<QWidget *> m_fileControls;
};

#endif
