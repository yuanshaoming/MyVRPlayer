#include "audiofile.h"
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QtEndian>
#include <cmath>
#include <cstring>

qint64 AudioInfo::durationMs() const
{
    return sampleRate ? frames / sampleRate * 1000 + frames % sampleRate * 1000 / sampleRate : 0;
}

QDateTime recordingStart(const QString &path)
{
    const QString name = QFileInfo(path).fileName();
    const QRegularExpression pattern(QString::fromUtf8("^REC([0-9]{14})\\.wav$"), QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = pattern.match(name);
    if (!match.hasMatch()) return QDateTime();
    const QString digits = match.captured(1);
    const QDate date(digits.mid(0, 4).toInt(), digits.mid(4, 2).toInt(), digits.mid(6, 2).toInt());
    const QTime time(digits.mid(8, 2).toInt(), digits.mid(10, 2).toInt(), digits.mid(12, 2).toInt());
    return date.isValid() && time.isValid() ? QDateTime(date, time, Qt::UTC) : QDateTime();
}

QString elapsedText(qint64 ms)
{
    ms = qMax(qint64(0), ms);
    return QString::fromUtf8("%1:%2:%3.%4").arg(ms / 3600000, 2, 10, QLatin1Char('0'))
        .arg(ms / 60000 % 60, 2, 10, QLatin1Char('0')).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0'))
        .arg(ms % 1000, 3, 10, QLatin1Char('0'));
}

SNDFILE *openSoundFile(const QString &path, SF_INFO *info)
{
#ifdef Q_OS_WIN
    return sf_wchar_open(reinterpret_cast<const wchar_t *>(path.utf16()), SFM_READ, info);
#else
    return sf_open(QFile::encodeName(path).constData(), SFM_READ, info);
#endif
}

bool inspectAudio(const QString &path, AudioInfo *info, QString *error)
{
    SF_INFO sf = {};
    SNDFILE *file = openSoundFile(path, &sf);
    if (!file) { *error = QString::fromUtf8(sf_strerror(nullptr)); return false; }
    const int container = sf.format & SF_FORMAT_TYPEMASK;
    const bool valid = (container == SF_FORMAT_WAV || container == SF_FORMAT_WAVEX || container == SF_FORMAT_RF64)
        && sf.frames > 0 && sf.samplerate > 0 && sf.channels > 0 && sf.channels <= 32;
    if (valid) {
        info->path = QFileInfo(path).absoluteFilePath();
        info->frames = sf.frames;
        info->sampleRate = sf.samplerate;
        info->channels = sf.channels;
        info->seekable = sf.seekable != 0;
        SF_FORMAT_INFO format = {};
        format.format = sf.format & SF_FORMAT_SUBMASK;
        sf_command(file, SFC_GET_FORMAT_INFO, &format, sizeof(format));
        info->encoding = QString::fromUtf8(format.name ? format.name : "Unknown WAV encoding");
    } else {
        *error = QString::fromUtf8("仅支持有效的 WAV/WAVEX/RF64 文件（1～32 声道）。");
    }
    sf_close(file);
    if (valid && !info->seekable) { *error = QString::fromUtf8("该文件不支持随机定位。"); return false; }
    return valid;
}

PcmDecoder::~PcmDecoder()
{
    if (m_file) sf_close(m_file);
}

bool PcmDecoder::open(const AudioInfo &info, const QAudioFormat &output, QString *error)
{
    if (m_file) { sf_close(m_file); m_file = nullptr; }
    SF_INFO sf = {};
    m_file = openSoundFile(info.path, &sf);
    if (!m_file) { *error = QString::fromUtf8(sf_strerror(nullptr)); return false; }
    m_info = info;
    m_output = output;
    return seek(0, error);
}

bool PcmDecoder::seek(qint64 frame, QString *error, int prerollFrames)
{
    // Keep the filter history before a seek target, including for block codecs.
    const double position = qMax(0.0, frame - prerollFrames * (double(m_info.sampleRate) / m_output.sampleRate()));
    const qint64 first = qMax(qint64(0), qint64(position) - 32);
    if (sf_seek(m_file, first, SEEK_SET) != first) {
        *error = QString::fromUtf8(sf_strerror(m_file)); return false;
    }
    m_position = position;
    m_seekPosition = double(frame);
    m_prerollRemaining = prerollFrames;
    m_firstFrame = m_nextFrame = first;
    m_input.clear();
    return true;
}

bool PcmDecoder::fill(qint64 through, QString *error)
{
    if (m_nextFrame > through || m_nextFrame >= m_info.frames) return true;
    QVector<float> block(4096 * m_info.channels);
    while (m_nextFrame <= through && m_nextFrame < m_info.frames) {
        const sf_count_t count = sf_readf_float(m_file, block.data(), 4096);
        if (count <= 0) {
            *error = sf_error(m_file) ? QString::fromUtf8(sf_strerror(m_file)) : QString::fromUtf8("音频数据提前结束。");
            return false;
        }
        const int old = m_input.size();
        m_input.resize(old + int(count) * m_info.channels);
        std::memcpy(m_input.data() + old, block.constData(), size_t(count) * m_info.channels * sizeof(float));
        m_nextFrame += count;
    }
    return true;
}

float PcmDecoder::sample(qint64 frame, int channel) const
{
    frame = qBound(qint64(0), frame, m_info.frames - 1);
    return m_input.at(int(frame - m_firstFrame) * m_info.channels + channel);
}

QByteArray PcmDecoder::read(int count, QString *error)
{
    return encodePcm(readFrames(count, error));
}

QVector<double> PcmDecoder::readFrames(int count, QString *error)
{
    QVector<double> samples;
    samples.reserve(count * m_output.channelCount());
    const double step = double(m_info.sampleRate) / m_output.sampleRate();
    const bool sameRate = m_info.sampleRate == m_output.sampleRate();
    const double cutoff = qMin(1.0, 1.0 / step) * 0.94;
    const double pi = 3.14159265358979323846;
    for (int n = 0; n < count && !atEnd(); ++n) {
        const qint64 center = qint64(m_position);
        const int radius = sameRate ? 0 : 32;
        if (!fill(center + radius, error)) return QVector<double>();
        double values[32] = {};
        if (sameRate) {
            for (int c = 0; c < m_info.channels; ++c) values[c] = sample(center, c);
        } else {
            // Bounded windowed-sinc interpolation with a low-pass cutoff for
            // downsampling. Source-frame coordinates remain the time base.
            double weightSum = 0;
            for (int k = -radius + 1; k <= radius; ++k) {
                const double distance = center + k - m_position;
                const double x = distance * cutoff;
                const double sinc = std::abs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
                const double weight = cutoff * sinc * (0.5 + 0.5 * std::cos(pi * distance / radius));
                weightSum += weight;
                for (int c = 0; c < m_info.channels; ++c) values[c] += sample(center + k, c) * weight;
            }
            for (int c = 0; c < m_info.channels; ++c) values[c] /= weightSum;
        }
        for (int c = 0; c < m_output.channelCount(); ++c) {
            double value = 0;
            if (m_output.channelCount() == 1) {
                for (int s = 0; s < m_info.channels; ++s) value += values[s] / m_info.channels;
            } else if (m_info.channels == 1) {
                value = values[0];
            } else {
                // Stereo downmix: even source channels to L, odd channels to R.
                int sources = 0;
                for (int s = c; s < m_info.channels; s += 2) { value += values[s]; ++sources; }
                if (sources) value /= sources;
            }
            if (!std::isfinite(value)) value = 0;
            samples.append(value);
        }
        m_position += step;
        if (m_prerollRemaining && --m_prerollRemaining == 0) m_position = m_seekPosition;
    }
    const qint64 discard = qMax(qint64(0), qint64(m_position) - 33 - m_firstFrame);
    const int remove = int(qMin(discard, qint64(m_input.size() / m_info.channels)));
    if (remove) { m_input.remove(0, remove * m_info.channels); m_firstFrame += remove; }
    return samples;
}

QByteArray PcmDecoder::encodePcm(const QVector<double> &samples) const
{
    QByteArray bytes;
    bytes.reserve(samples.size() * 2);
    for (double value : samples) {
        const qint16 pcm = qint16(qBound(-32768, int(std::lround(qBound(-1.0, value, 1.0) * 32767)), 32767));
        const quint16 encoded = m_output.byteOrder() == QAudioFormat::LittleEndian
            ? qToLittleEndian(quint16(pcm)) : qToBigEndian(quint16(pcm));
        bytes.append(reinterpret_cast<const char *>(&encoded), 2);
    }
    return bytes;
}

bool PcmDecoder::atEnd() const { return m_position >= double(m_info.frames); }
