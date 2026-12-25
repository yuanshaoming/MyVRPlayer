#ifndef PLAYBACKENGINE_H
#define PLAYBACKENGINE_H

#include "audiofile.h"
#include "noisereducer.h"
#include <QAudioOutput>
#include <QMutex>
#include <QThread>
#include <QTimer>
#include <QWaitCondition>

class DecodeWorker : public QThread {
    Q_OBJECT
public:
    DecodeWorker(const AudioInfo &info, const QAudioFormat &format, QObject *parent = nullptr);
    ~DecodeWorker() override;
    void seek(qint64 sourceFrame, NoiseReducer::Mode mode = NoiseReducer::Off);
    QByteArray take(int maxBytes);
    int bufferedBytes() const;
    bool finishedReading() const;
    void shutdown();
signals:
    void failed(const QString &message);
protected:
    void run() override;
private:
    AudioInfo m_info;
    QAudioFormat m_format;
    mutable QMutex m_mutex;
    QWaitCondition m_changed;
    QByteArray m_buffer;
    qint64 m_seekFrame = 0;
    NoiseReducer::Mode m_mode = NoiseReducer::Off;
    quint64 m_generation = 1;
    bool m_quit = false;
    bool m_eof = false;
    int m_capacity;
};

class PlaybackEngine : public QObject {
    Q_OBJECT
public:
    enum State { Closed, Stopped, Playing, Paused };
    explicit PlaybackEngine(QObject *parent = nullptr);
    ~PlaybackEngine() override;
    bool open(const QString &path, QString *error);
    void close();
    const AudioInfo &info() const { return m_info; }
    State state() const { return m_state; }
    qint64 positionMs() const { return m_positionMs; }
    NoiseReducer::Mode noiseReduction() const { return m_noiseReduction; }
public slots:
    void play();
    void pause();
    void stop();
    void seekToMs(qint64 position);
    void setVolume(int percent);
    void setNoiseReduction(int mode);
signals:
    void positionChanged(qint64 milliseconds);
    void stateChanged(PlaybackEngine::State state);
    void playbackFinished();
    void failed(const QString &message);
private:
    void pump();
    void resetOutput();
    void updatePosition();
    void setState(State state);
    AudioInfo m_info;
    DecodeWorker *m_worker = nullptr;
    QAudioOutput *m_audio = nullptr;
    QIODevice *m_sink = nullptr;
    QTimer m_timer;
    QByteArray m_pending;
    State m_state = Closed;
    qint64 m_positionMs = 0;
    qint64 m_baseMs = 0;
    qint64 m_submittedBytes = 0;
    QAudioFormat m_format;
    int m_volume = 80;
    NoiseReducer::Mode m_noiseReduction = NoiseReducer::Off;
    quint64 m_session = 0;
};

#endif
