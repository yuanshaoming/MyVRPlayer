#include "playbackengine.h"
#include <QAudioDeviceInfo>
#include <QMutexLocker>

DecodeWorker::DecodeWorker(const AudioInfo &info, const QAudioFormat &format, QObject *parent)
    : QThread(parent), m_info(info), m_format(format),
      m_capacity(format.sampleRate() * format.channelCount() * 2 * 2)
{
}

DecodeWorker::~DecodeWorker() { shutdown(); }

void DecodeWorker::shutdown()
{
    { QMutexLocker lock(&m_mutex); m_quit = true; m_changed.wakeAll(); }
    wait();
}

void DecodeWorker::seek(qint64 frame)
{
    QMutexLocker lock(&m_mutex);
    m_seekFrame = frame;
    ++m_generation;
    m_buffer.clear();
    m_eof = false;
    m_changed.wakeAll();
}

QByteArray DecodeWorker::take(int maxBytes)
{
    QMutexLocker lock(&m_mutex);
    const QByteArray data = m_buffer.left(maxBytes);
    m_buffer.remove(0, data.size());
    m_changed.wakeAll();
    return data;
}

int DecodeWorker::bufferedBytes() const { QMutexLocker lock(&m_mutex); return m_buffer.size(); }
bool DecodeWorker::finishedReading() const { QMutexLocker lock(&m_mutex); return m_eof && m_buffer.isEmpty(); }

void DecodeWorker::run()
{
    PcmDecoder decoder;
    QString error;
    if (!decoder.open(m_info, m_format, &error)) { emit failed(error); return; }
    quint64 generation = 0;
    const int frameBytes = m_format.channelCount() * 2;
    while (true) {
        m_mutex.lock();
        if (m_quit) { m_mutex.unlock(); return; }
        if (generation != m_generation) {
            generation = m_generation;
            const qint64 frame = m_seekFrame;
            m_mutex.unlock();
            if (!decoder.seek(frame, &error)) { emit failed(error); return; }
            continue;
        }
        const int room = m_capacity - m_buffer.size();
        if (m_eof || room < frameBytes) {
            m_changed.wait(&m_mutex);
            m_mutex.unlock();
            continue;
        }
        const int count = qMin(2048, room / frameBytes);
        m_mutex.unlock();
        const QByteArray block = decoder.read(count, &error);
        if (!error.isEmpty()) { emit failed(error); return; }
        QMutexLocker lock(&m_mutex);
        if (generation != m_generation) continue;
        m_buffer.append(block);
        m_eof = decoder.atEnd();
    }
}

PlaybackEngine::PlaybackEngine(QObject *parent) : QObject(parent)
{
    m_timer.setInterval(20);
    connect(&m_timer, &QTimer::timeout, this, &PlaybackEngine::pump);
}

PlaybackEngine::~PlaybackEngine() { blockSignals(true); close(); }

bool PlaybackEngine::open(const QString &path, QString *error)
{
    AudioInfo info;
    if (!inspectAudio(path, &info, error)) return false;
    close();
    m_info = info;
    const QAudioDeviceInfo device = QAudioDeviceInfo::defaultOutputDevice();
    // Only signed 16-bit output is needed; source precision remains intact in
    // waveform analysis. Prefer the source rate, then common device rates.
    const QList<int> rates = QList<int>() << info.sampleRate << device.preferredFormat().sampleRate() << 48000 << 44100;
    const QList<int> channels = QList<int>() << qMin(info.channels, 2) << 2 << 1;
    bool supported = false;
    for (int rate : rates) {
        for (int count : channels) {
            QAudioFormat format;
            format.setCodec(QString::fromUtf8("audio/pcm"));
            format.setSampleRate(rate);
            format.setChannelCount(count);
            format.setSampleSize(16);
            format.setSampleType(QAudioFormat::SignedInt);
            format.setByteOrder(QAudioFormat::LittleEndian);
            if (rate > 0 && !device.isNull() && device.isFormatSupported(format)) {
                m_format = format; supported = true; break;
            }
        }
        if (supported) break;
    }
    // Keep file/timeline inspection available even without an audio device.
    if (supported) {
        m_audio = new QAudioOutput(device, m_format, this);
        m_audio->setBufferSize(m_format.bytesForDuration(100000));
        m_audio->setVolume(m_volume / 100.0);
        m_worker = new DecodeWorker(info, m_format, this);
        const quint64 session = m_session;
        connect(m_worker, &DecodeWorker::failed, this, [this, session](const QString &message) {
            if (session != m_session) return;
            close();
            emit failed(message);
        });
        m_worker->start();
    }
    setState(Stopped);
    emit positionChanged(0);
    return true;
}

void PlaybackEngine::close()
{
    ++m_session;
    m_timer.stop();
    resetOutput();
    delete m_audio; m_audio = nullptr;
    if (m_worker) { m_worker->shutdown(); delete m_worker; m_worker = nullptr; }
    m_info = AudioInfo();
    m_positionMs = m_baseMs = 0;
    setState(Closed);
}

void PlaybackEngine::setState(State state)
{
    if (m_state == state) return;
    m_state = state;
    emit stateChanged(state);
}

void PlaybackEngine::resetOutput()
{
    if (m_audio) m_audio->reset();
    m_sink = nullptr;
    m_pending.clear();
    m_submittedBytes = 0;
}

void PlaybackEngine::play()
{
    if (m_state == Closed || m_state == Playing) return;
    if (!m_audio) { emit failed(QString::fromUtf8("没有支持 16 位 PCM 的音频输出设备；仍可查看波形和定位。")); return; }
    if (m_positionMs >= m_info.durationMs()) seekToMs(0);
    if (m_sink && m_audio->state() == QAudio::SuspendedState) {
        m_audio->resume();
    } else {
        m_sink = m_audio->start();
    }
    if (!m_sink || m_audio->error() != QAudio::NoError) {
        emit failed(QString::fromUtf8("无法打开音频输出设备。")); return;
    }
    setState(Playing);
    m_timer.start();
    pump();
}

void PlaybackEngine::pause()
{
    if (m_state != Playing) return;
    updatePosition();
    m_timer.stop();
    m_audio->suspend();
    setState(Paused);
}

void PlaybackEngine::stop()
{
    if (m_state == Closed) return;
    m_timer.stop();
    setState(Stopped);
    seekToMs(0);
}

void PlaybackEngine::seekToMs(qint64 ms)
{
    if (m_state == Closed || ms < 0 || ms > m_info.durationMs()) return;
    const bool playing = m_state == Playing;
    resetOutput();
    m_positionMs = m_baseMs = ms;
    if (m_worker) {
        const qint64 frame = ms == m_info.durationMs() ? m_info.frames
            : ms / 1000 * m_info.sampleRate + ms % 1000 * m_info.sampleRate / 1000;
        m_worker->seek(frame);
    }
    if (playing) m_sink = m_audio->start();
    emit positionChanged(ms);
}

void PlaybackEngine::setVolume(int percent)
{
    m_volume = qBound(0, percent, 100);
    if (m_audio) m_audio->setVolume(m_volume / 100.0);
}

void PlaybackEngine::updatePosition()
{
    if (!m_audio || !m_sink) return;
    // Qt 5 processedUSecs reports output progress; bound it by submitted PCM.
    const qint64 frames = m_submittedBytes / (m_format.channelCount() * 2);
    const qint64 submittedUs = frames / m_format.sampleRate() * 1000000
        + frames % m_format.sampleRate() * 1000000 / m_format.sampleRate();
    const qint64 processed = qMin(m_audio->processedUSecs(), submittedUs);
    m_positionMs = qBound(m_baseMs, m_baseMs + processed / 1000, m_info.durationMs());
    emit positionChanged(m_positionMs);
}

void PlaybackEngine::pump()
{
    if (m_state != Playing || !m_sink) return;
    if (m_audio->error() != QAudio::NoError && m_audio->error() != QAudio::UnderrunError) {
        pause(); emit failed(QString::fromUtf8("音频设备中断或输出失败。")); return;
    }
    const int frameBytes = m_format.channelCount() * 2;
    int room = m_audio->bytesFree() / frameBytes * frameBytes;
    if (room > 0) {
        if (m_pending.isEmpty()) m_pending = m_worker->take(room);
        if (!m_pending.isEmpty()) {
            const qint64 written = m_sink->write(m_pending.constData(), qMin(room, m_pending.size()));
            if (written < 0) { pause(); emit failed(QString::fromUtf8("音频写入失败。")); return; }
            m_pending.remove(0, int(written));
            m_submittedBytes += written;
        }
    }
    updatePosition();
    if (m_worker->finishedReading() && m_pending.isEmpty() && m_audio->state() == QAudio::IdleState) {
        // Idle after the producer is exhausted means the output tail drained.
        m_timer.stop();
        resetOutput();
        m_positionMs = m_info.durationMs();
        setState(Stopped);
        emit positionChanged(m_positionMs);
        emit playbackFinished();
    }
}
