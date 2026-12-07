#ifndef WAVEFORM_H
#define WAVEFORM_H

#include "audiofile.h"
#include <QThread>
#include <QVector>
#include <atomic>

struct Peak {
    float minimum = 0;
    float maximum = 0;
};
typedef QVector<Peak> PeakBatch;
Q_DECLARE_METATYPE(PeakBatch)

class WaveformData {
public:
    void clear();
    void append(const PeakBatch &batch);
    qint64 binCount() const;
    Peak range(qint64 first, qint64 end) const;
private:
    void appendLevel(int level, const Peak &peak);
    QVector<PeakBatch> m_levels;
};

class WaveformWorker : public QThread {
    Q_OBJECT
public:
    WaveformWorker(const AudioInfo &info, const QString &cacheDirectory, quint64 job, QObject *parent = nullptr);
    ~WaveformWorker() override;
    void cancel();
    static QString cachePath(const AudioInfo &info, const QString &directory);
signals:
    void batchReady(quint64 job, const PeakBatch &batch);
    void progress(quint64 job, int percent);
    void completed(quint64 job, bool fromCache);
    void failed(quint64 job, const QString &message);
    void warning(quint64 job, const QString &message);
protected:
    void run() override;
private:
    bool loadCache(const QString &path);
    AudioInfo m_info;
    QString m_cacheDirectory;
    quint64 m_job;
    std::atomic<bool> m_cancelled;
};

#endif
