#ifndef AUDIOFILE_H
#define AUDIOFILE_H

#include <QAudioFormat>
#include <QDateTime>
#include <QString>
#include <QVector>
#include <sndfile.h>

struct AudioInfo {
    QString path;
    QString encoding;
    qint64 frames = 0;
    int sampleRate = 0;
    int channels = 0;
    bool seekable = false;
    qint64 durationMs() const;
};

// UTC is used only as a timezone-neutral calendar, never as an assertion that
// the recorder clock is UTC. This avoids host timezone and DST adjustments.
QDateTime recordingStart(const QString &path);
QString elapsedText(qint64 milliseconds);
SNDFILE *openSoundFile(const QString &path, SF_INFO *info);
bool inspectAudio(const QString &path, AudioInfo *info, QString *error);

class PcmDecoder {
public:
    ~PcmDecoder();
    bool open(const AudioInfo &info, const QAudioFormat &output, QString *error);
    bool seek(qint64 sourceFrame, QString *error, int prerollFrames = 0);
    QByteArray read(int outputFrames, QString *error);
    QVector<double> readFrames(int outputFrames, QString *error);
    QByteArray encodePcm(const QVector<double> &samples) const;
    bool atEnd() const;
private:
    bool fill(qint64 throughFrame, QString *error);
    float sample(qint64 frame, int channel) const;
    SNDFILE *m_file = nullptr;
    AudioInfo m_info;
    QAudioFormat m_output;
    QVector<float> m_input;
    qint64 m_firstFrame = 0;
    qint64 m_nextFrame = 0;
    double m_position = 0;
    double m_seekPosition = 0;
    int m_prerollRemaining = 0;
};

#endif
