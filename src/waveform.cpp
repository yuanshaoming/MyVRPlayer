#include "waveform.h"
#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QSaveFile>
#include <cmath>
#include <limits>
#include <algorithm>

static Peak mergePeaks(const Peak &a, const Peak &b)
{
    Peak value;
    value.minimum = qMin(a.minimum, b.minimum);
    value.maximum = qMax(a.maximum, b.maximum);
    return value;
}

void WaveformData::clear() { m_levels.clear(); }
qint64 WaveformData::binCount() const { return m_levels.isEmpty() ? 0 : m_levels.first().size(); }

void WaveformData::appendLevel(int level, const Peak &peak)
{
    if (m_levels.size() <= level) m_levels.append(PeakBatch());
    m_levels[level].append(peak);
    const int size = m_levels[level].size();
    if (size % 2 == 0) appendLevel(level + 1, mergePeaks(m_levels[level].at(size - 2), m_levels[level].at(size - 1)));
}

void WaveformData::append(const PeakBatch &batch)
{
    for (const Peak &peak : batch) appendLevel(0, peak);
}

Peak WaveformData::range(qint64 first, qint64 end) const
{
    first = qMax(qint64(0), first);
    end = qMin(end, binCount());
    Peak result;
    bool havePeak = false;
    while (first < end) {
        int level = 0;
        qint64 width = 1;
        while (level + 1 < m_levels.size() && first % (width * 2) == 0 && first + width * 2 <= end) {
            ++level; width *= 2;
        }
        const Peak peak = m_levels.at(level).at(int(first / width));
        result = havePeak ? mergePeaks(result, peak) : peak;
        havePeak = true;
        first += width;
    }
    return result;
}

void ActivityIndex::reset(float threshold, qint64 durationMs)
{
    m_segments.clear();
    m_current = SoundSegment();
    m_threshold = threshold;
    m_durationMs = durationMs;
    m_bin = 0;
    m_silentBins = 0;
    m_active = m_ready = false;
}

bool ActivityIndex::advance(const WaveformData &data, int maxBins)
{
    if (m_ready) return true;
    const qint64 end = qMin(data.binCount(), m_bin + maxBins);
    for (; m_bin < end; ++m_bin) {
        const Peak peak = data.range(m_bin, m_bin + 1);
        if (qMax(qAbs(peak.minimum), qAbs(peak.maximum)) >= m_threshold) {
            if (!m_active) m_current.startMs = m_bin * 20;
            m_active = true;
            m_current.endMs = qMin((m_bin + 1) * 20, m_durationMs);
            m_silentBins = 0;
        } else if (m_active && ++m_silentBins == 50) {
            m_segments.append(m_current);
            m_active = false;
        }
    }
    if (m_bin == data.binCount()) {
        if (m_active) m_segments.append(m_current);
        m_active = false;
        m_ready = true;
    }
    return m_ready;
}

qint64 ActivityIndex::nextStart(qint64 positionMs) const
{
    if (!m_ready) return -1;
    const auto next = std::upper_bound(m_segments.constBegin(), m_segments.constEnd(), positionMs,
        [](qint64 position, const SoundSegment &segment) { return position < segment.startMs; });
    return next == m_segments.constEnd() ? -1 : next->startMs;
}

WaveformWorker::WaveformWorker(const AudioInfo &info, const QString &directory, quint64 job, QObject *parent)
    : QThread(parent), m_info(info), m_cacheDirectory(directory), m_job(job), m_cancelled(false)
{
    qRegisterMetaType<PeakBatch>("PeakBatch");
}

WaveformWorker::~WaveformWorker() { cancel(); wait(); }
void WaveformWorker::cancel() { m_cancelled.store(true); }

QString WaveformWorker::cachePath(const AudioInfo &info, const QString &directory)
{
    const QFileInfo file(info.path);
    const QString signature = file.canonicalFilePath() + QLatin1Char('\n') + QString::number(file.size())
        + QLatin1Char('\n') + QString::number(file.lastModified().toMSecsSinceEpoch())
        + QLatin1Char('\n') + QString::number(info.frames) + QLatin1Char('/') + QString::number(info.sampleRate)
        + QLatin1Char('/') + QString::number(info.channels) + QString::fromUtf8("/peaks-v1-50hz");
    return QDir(directory).filePath(QString::fromLatin1(QCryptographicHash::hash(signature.toUtf8(), QCryptographicHash::Sha256).toHex())
                                    + QString::fromUtf8(".peaks"));
}

static void configure(QDataStream &stream)
{
    stream.setVersion(QDataStream::Qt_5_6);
    stream.setByteOrder(QDataStream::LittleEndian);
    stream.setFloatingPointPrecision(QDataStream::SinglePrecision);
}

static QByteArray encode(const PeakBatch &batch)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    configure(stream);
    for (const Peak &peak : batch) stream << peak.minimum << peak.maximum;
    return bytes;
}

bool WaveformWorker::loadCache(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
    const qint64 expected = (m_info.frames * 50 + m_info.sampleRate - 1) / m_info.sampleRate;
    QDataStream header(&file); configure(header);
    quint32 magic = 0; qint64 count = 0;
    header >> magic >> count;
    if (magic != 0x56525031 || count != expected || count > std::numeric_limits<int>::max()
        || file.size() != 12 + count * 8 + 32) return false;
    // Validate before publishing any peaks, so corrupt cache is never drawn.
    QCryptographicHash hash(QCryptographicHash::Sha256);
    qint64 remaining = count * 8;
    while (remaining > 0) {
        if (m_cancelled.load()) return false;
        const QByteArray bytes = file.read(qMin(qint64(65536), remaining));
        if (bytes.isEmpty()) return false;
        hash.addData(bytes); remaining -= bytes.size();
    }
    if (file.read(32) != hash.result() || !file.seek(12)) return false;
    for (qint64 offset = 0; offset < count;) {
        if (m_cancelled.load()) return false;
        const int size = int(qMin(qint64(4096), count - offset));
        PeakBatch batch; batch.reserve(size);
        for (int i = 0; i < size; ++i) {
            Peak peak; header >> peak.minimum >> peak.maximum;
            batch.append(peak);
        }
        emit batchReady(m_job, batch);
        offset += size;
        emit progress(m_job, int(offset * 100 / count));
    }
    emit completed(m_job, true);
    return true;
}

void WaveformWorker::run()
{
    const QString path = cachePath(m_info, m_cacheDirectory);
    if (loadCache(path) || m_cancelled.load()) return;
    SF_INFO sf = {};
    SNDFILE *file = openSoundFile(m_info.path, &sf);
    if (!file) { emit failed(m_job, QString::fromUtf8(sf_strerror(nullptr))); return; }
    const qint64 expected = (m_info.frames * 50 + m_info.sampleRate - 1) / m_info.sampleRate;
    if (expected > std::numeric_limits<int>::max()) {
        sf_close(file); emit failed(m_job, QString::fromUtf8("录音过长，超出波形索引容量。")); return;
    }
    QDir().mkpath(m_cacheDirectory);
    QSaveFile cache(path);
    bool cacheEnabled = cache.open(QIODevice::WriteOnly);
    if (!cacheEnabled) emit warning(m_job, QString::fromUtf8("缓存目录不可写，本次波形仅保留在内存中。"));
    if (cacheEnabled) {
        QDataStream header(&cache); configure(header);
        header << quint32(0x56525031) << expected;
        cacheEnabled = header.status() == QDataStream::Ok;
    }
    QCryptographicHash hash(QCryptographicHash::Sha256);
    PeakBatch batch; batch.reserve(4096);
    QVector<float> buffer(8192 * m_info.channels);
    qint64 frame = 0;
    qint64 bin = 0;
    Peak peak;
    bool havePeak = false;
    QElapsedTimer updateTimer; updateTimer.start();
    const auto flush = [&]() {
        if (batch.isEmpty()) return;
        if (cacheEnabled) {
            const QByteArray bytes = encode(batch);
            if (cache.write(bytes) != bytes.size()) cacheEnabled = false;
            hash.addData(bytes);
        }
        emit batchReady(m_job, batch);
        batch.clear();
        emit progress(m_job, int(frame * 100 / m_info.frames));
        updateTimer.restart();
    };
    while (frame < m_info.frames && !m_cancelled.load()) {
        const sf_count_t count = sf_readf_float(file, buffer.data(), 8192);
        if (count <= 0) {
            const QString error = sf_error(file) ? QString::fromUtf8(sf_strerror(file)) : QString::fromUtf8("音频数据提前结束。");
            sf_close(file); emit failed(m_job, error); return;
        }
        for (sf_count_t i = 0; i < count; ++i, ++frame) {
            const qint64 nextBin = frame * 50 / m_info.sampleRate;
            if (nextBin != bin && havePeak) {
                batch.append(peak); havePeak = false; bin = nextBin;
                if (batch.size() == 4096) flush();
            }
            for (int c = 0; c < m_info.channels; ++c) {
                float value = buffer[int(i) * m_info.channels + c];
                if (!std::isfinite(value)) value = 0;
                if (!havePeak) { peak.minimum = peak.maximum = value; havePeak = true; }
                else { peak.minimum = qMin(peak.minimum, value); peak.maximum = qMax(peak.maximum, value); }
            }
        }
        if (updateTimer.elapsed() >= 200) flush();
    }
    sf_close(file);
    if (m_cancelled.load()) return;
    if (havePeak) batch.append(peak);
    flush();
    if (cacheEnabled) {
        const QByteArray digest = hash.result();
        if (cache.write(digest) != digest.size() || !cache.commit()) cacheEnabled = false;
    }
    if (!cacheEnabled) {
        if (cache.isOpen()) cache.cancelWriting();
        emit warning(m_job, QString::fromUtf8("波形缓存保存失败，下次打开将重新分析。"));
    }
    emit progress(m_job, 100);
    emit completed(m_job, false);
}
