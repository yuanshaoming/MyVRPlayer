#include "noisereducer.h"
#include <cmath>
#include <limits>

NoiseReducer::~NoiseReducer()
{
    kiss_fftr_free(m_forward);
    kiss_fftr_free(m_inverse);
}

bool NoiseReducer::reset(int sampleRate, int channels, Mode mode)
{
    kiss_fftr_free(m_forward); m_forward = nullptr;
    kiss_fftr_free(m_inverse); m_inverse = nullptr;
    m_mode = mode;
    m_channels = channels;
    m_windows = m_received = 0;
    m_input.clear(); m_overlap.clear(); m_power.clear(); m_minima.clear(); m_gain.clear();
    if (mode == Off) return true;
    m_size = 32;
    while (m_size < sampleRate * 0.032) m_size *= 2;
    m_hop = m_size / 2;
    m_bins = m_hop + 1;
    m_bucketFrames = qMax(1, int(std::ceil(0.125 * sampleRate / m_hop)));
    m_start = -m_hop;
    m_forward = kiss_fftr_alloc(m_size, 0, nullptr, nullptr);
    m_inverse = kiss_fftr_alloc(m_size, 1, nullptr, nullptr);
    if (!m_forward || !m_inverse) return false;
    m_input.fill(0, m_hop * channels);
    m_overlap.fill(0, m_size * channels);
    m_power.fill(0, m_bins * channels);
    m_minima.fill(std::numeric_limits<double>::infinity(), 8 * m_bins * channels);
    m_gain.fill(1, m_bins * channels);
    m_time.resize(m_size); m_spectrum.resize(m_bins); m_window.resize(m_size);
    const double pi = 3.14159265358979323846;
    // Two square-root Hann windows give unity overlap at a half-window hop.
    for (int i = 0; i < m_size; ++i) m_window[i] = float(std::sin(pi * i / m_size));
    return true;
}

QVector<double> NoiseReducer::process(const QVector<double> &input, bool final)
{
    if (m_mode == Off) return input;
    m_received += input.size() / m_channels;
    m_input += input;
    QVector<double> output;
    output.reserve(input.size() + m_size * m_channels);
    while (m_input.size() >= m_size * m_channels || (final && m_start < m_received)) {
        if (m_input.size() < m_size * m_channels) m_input.resize(m_size * m_channels);
        processWindow(output);
        m_input.remove(0, m_hop * m_channels);
        m_start += m_hop;
    }
    return output;
}

void NoiseReducer::processWindow(QVector<double> &output)
{
    const int bands = m_bins * m_channels;
    const int bucket = int(m_windows / m_bucketFrames % 8);
    if (m_windows % m_bucketFrames == 0) {
        for (int i = 0; i < bands; ++i)
            m_minima[bucket * bands + i] = std::numeric_limits<double>::infinity();
    }
    // Start conservatively; a file may begin with useful sound, not noise.
    const double confidence = qMin(1.0, double(m_windows) / (m_bucketFrames * 4));
    const double floor = m_mode == Light ? 0.50 : 0.25;
    const double strength = m_mode == Light ? 2.0 : 3.5;
    QVector<double> target(m_bins), noise(m_bins);
    for (int c = 0; c < m_channels; ++c) {
        for (int i = 0; i < m_size; ++i)
            m_time[i] = float(qBound(-1.0, m_input[i * m_channels + c], 1.0)) * m_window[i];
        kiss_fftr(m_forward, m_time.constData(), m_spectrum.data());
        for (int k = 0; k < m_bins; ++k) {
            const int band = c * m_bins + k;
            const double power = double(m_spectrum[k].r) * m_spectrum[k].r
                + double(m_spectrum[k].i) * m_spectrum[k].i;
            m_power[band] = m_windows ? 0.7 * m_power[band] + 0.3 * power : power;
            double &minimum = m_minima[bucket * bands + band];
            minimum = qMin(minimum, m_power[band]);
            noise[k] = minimum;
            for (int b = 0; b < 8; ++b) noise[k] = qMin(noise[k], m_minima[b * bands + band]);
        }
        for (int k = 0; k < m_bins; ++k) {
            // Do not learn a sustained narrow-band useful sound as broadband
            // noise. Bound its noise estimate by nearby, non-adjacent bands.
            double surrounding = 0;
            for (int offset = 4; offset <= 8; ++offset)
                surrounding += noise[qMax(0, k - offset)] + noise[qMin(m_bins - 1, k + offset)];
            const double estimate = qMin(noise[k], 3 * surrounding / 10);
            const double power = double(m_spectrum[k].r) * m_spectrum[k].r
                + double(m_spectrum[k].i) * m_spectrum[k].i;
            const double ratio = confidence * strength * estimate / (qMax(power, m_power[c * m_bins + k]) + 1e-20);
            target[k] = std::sqrt(qMax(floor * floor, 1.0 - ratio));
        }
        for (int k = 0; k < m_bins; ++k) {
            const int band = c * m_bins + k;
            const double smooth = (target[qMax(0, k - 1)] + 2 * target[k] + target[qMin(m_bins - 1, k + 1)]) / 4;
            // Recover rapidly for onsets, reduce gain gradually to avoid pumping.
            const double history = smooth > m_gain[band] ? 0.1 : 0.8;
            m_gain[band] = history * m_gain[band] + (1 - history) * smooth;
            m_spectrum[k].r *= float(m_gain[band]);
            m_spectrum[k].i *= float(m_gain[band]);
        }
        kiss_fftri(m_inverse, m_spectrum.constData(), m_time.data());
        for (int i = 0; i < m_size; ++i)
            m_overlap[i * m_channels + c] += m_time[i] * m_window[i] / m_size;
    }
    for (int i = 0; i < m_hop; ++i) {
        if (m_start + i < 0 || m_start + i >= m_received) continue;
        for (int c = 0; c < m_channels; ++c) output.append(m_overlap[i * m_channels + c]);
    }
    for (int i = 0; i < m_hop * m_channels; ++i) {
        m_overlap[i] = m_overlap[i + m_hop * m_channels];
        m_overlap[i + m_hop * m_channels] = 0;
    }
    ++m_windows;
}
