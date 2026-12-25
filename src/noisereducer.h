#ifndef NOISEREDUCER_H
#define NOISEREDUCER_H

#include <QVector>
#include <kiss_fftr.h>

// Streaming, interleaved floating-point audio. Only the decode thread owns it.
class NoiseReducer {
public:
    enum Mode { Off, Light, Standard };
    NoiseReducer() = default;
    ~NoiseReducer();
    NoiseReducer(const NoiseReducer &) = delete;
    NoiseReducer &operator=(const NoiseReducer &) = delete;
    bool reset(int sampleRate, int channels, Mode mode);
    QVector<double> process(const QVector<double> &input, bool final = false);
private:
    void processWindow(QVector<double> &output);
    kiss_fftr_cfg m_forward = nullptr;
    kiss_fftr_cfg m_inverse = nullptr;
    Mode m_mode = Off;
    int m_channels = 0;
    int m_size = 0;
    int m_hop = 0;
    int m_bins = 0;
    int m_bucketFrames = 0;
    qint64 m_windows = 0;
    qint64 m_start = 0;
    qint64 m_received = 0;
    QVector<double> m_input, m_overlap, m_power, m_minima, m_gain;
    QVector<float> m_window, m_time;
    QVector<kiss_fft_cpx> m_spectrum;
};

#endif
