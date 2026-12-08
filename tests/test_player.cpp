#include "audiofile.h"
#include "mainwindow.h"
#include "playbackengine.h"
#include "timelinewidget.h"
#include "waveform.h"
#include <QtTest>
#include <QElapsedTimer>
#include <QAudioDeviceInfo>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTemporaryDir>
#include <QtEndian>
#include <cmath>
#ifdef Q_OS_UNIX
#include <sys/resource.h>
#endif

class PlayerTests : public QObject {
    Q_OBJECT
private slots:
    void initTestCase();
    void filenameAndTime();
    void formats_data();
    void formats();
    void resamplingAndDownmix();
    void aggregateRanges();
    void waveformAndCache();
    void fractionalWindowRate();
    void unwritableCacheAndCancellation();
    void decoderQueue();
    void engineStates();
    void timelineInteraction();
    void windowDateJump();
    void preview();
    void longRecording();
    void audioDevicePlayback();
private:
    QString create(const QString &name, int rate = 16000, int channels = 1, int format = SF_FORMAT_WAV | SF_FORMAT_PCM_16);
    QAudioFormat output(int rate = 16000, int channels = 1);
    QTemporaryDir m_directory;
    QString m_path;
};

QAudioFormat PlayerTests::output(int rate, int channels)
{
    QAudioFormat format;
    format.setCodec("audio/pcm"); format.setSampleRate(rate); format.setChannelCount(channels);
    format.setSampleSize(16); format.setSampleType(QAudioFormat::SignedInt); format.setByteOrder(QAudioFormat::LittleEndian);
    return format;
}

QString PlayerTests::create(const QString &name, int rate, int channels, int format)
{
    const QString path = m_directory.filePath(name);
    SF_INFO info = {}; info.samplerate = rate; info.channels = channels; info.format = format;
#ifdef Q_OS_WIN
    SNDFILE *file = sf_wchar_open(reinterpret_cast<const wchar_t *>(path.utf16()), SFM_WRITE, &info);
#else
    SNDFILE *file = sf_open(QFile::encodeName(path).constData(), SFM_WRITE, &info);
#endif
    if (!file) return QString();
    QVector<float> data(rate * 3 * channels, 0);
    for (int second = 0; second < 3; ++second) {
        for (int i = 0; i < rate / 100; ++i) {
            const int frame = second * rate + rate / 2 + i;
            for (int c = 0; c < channels; ++c) data[frame * channels + c] = c % 2 ? -0.75f : 0.75f;
        }
    }
    const bool ok = sf_writef_float(file, data.constData(), rate * 3) == rate * 3;
    sf_close(file);
    return ok ? path : QString();
}

void PlayerTests::initTestCase()
{
    QVERIFY(m_directory.isValid());
    m_path = create(QStringLiteral("REC20261207235959.wav"));
    QVERIFY(!m_path.isEmpty());
    qRegisterMetaType<PlaybackEngine::State>("PlaybackEngine::State");
}

void PlayerTests::filenameAndTime()
{
    const QDateTime start = recordingStart(m_path);
    QVERIFY(start.isValid());
    QCOMPARE(start.addMSecs(1500).toString("yyyy-MM-dd HH:mm:ss.zzz"), QString("2026-12-08 00:00:00.500"));
    QVERIFY(!recordingStart("REC20260229120000.wav").isValid());
    QVERIFY(recordingStart("REC20240229120000.WAV").isValid());
    QCOMPARE(recordingStart("rec20261207235959.wav"), start);
    QCOMPARE(recordingStart("/recordings/REC20261207235959.wav"), start);
    QVERIFY(!recordingStart("REC20261207246000.wav").isValid());
    QVERIFY(!recordingStart("xREC20261207235959.wav").isValid());
    QVERIFY(!recordingStart("REC20261207235959.mp3").isValid());
    QVERIFY(!recordingStart("20261207235959.wav").isValid());
    QVERIFY(!recordingStart("REC2026120723595.wav").isValid());
    QVERIFY(!recordingStart("REC202612072359590.wav").isValid());
    QCOMPARE(elapsedText(30LL * 3600000 + 123), QString("30:00:00.123"));
    AudioInfo info; info.frames = 3456000000LL; info.sampleRate = 48000;
    QCOMPARE(info.durationMs(), 72000000LL);
}

void PlayerTests::formats_data()
{
    QTest::addColumn<int>("encoding");
    QTest::newRow("PCM16") << (SF_FORMAT_WAV | SF_FORMAT_PCM_16);
    QTest::newRow("PCM24") << (SF_FORMAT_WAV | SF_FORMAT_PCM_24);
    QTest::newRow("float") << (SF_FORMAT_WAV | SF_FORMAT_FLOAT);
    QTest::newRow("IMA_ADPCM") << (SF_FORMAT_WAV | SF_FORMAT_IMA_ADPCM);
    QTest::newRow("MS_ADPCM") << (SF_FORMAT_WAV | SF_FORMAT_MS_ADPCM);
    QTest::newRow("RF64") << (SF_FORMAT_RF64 | SF_FORMAT_PCM_16);
}

void PlayerTests::formats()
{
    QFETCH(int, encoding);
    const QString path = create(QStringLiteral("中文 空格 %1.wav").arg(encoding), 16000, 1, encoding);
    QVERIFY(!path.isEmpty());
    AudioInfo info; QString error;
    QVERIFY2(inspectAudio(path, &info, &error), qPrintable(error));
    QVERIFY(info.seekable); QCOMPARE(info.channels, 1);
    PcmDecoder decoder;
    QVERIFY2(decoder.open(info, output(), &error), qPrintable(error));
    QVERIFY2(decoder.seek(24000, &error), qPrintable(error));
    const QByteArray bytes = decoder.read(64, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QCOMPARE(bytes.size(), 128);
    QVERIFY(qAbs(qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(bytes.constData() + 80))) > 10000);
    QVERIFY(decoder.seek(info.frames, &error));
    QVERIFY(decoder.atEnd()); QVERIFY(decoder.read(64, &error).isEmpty());
}

void PlayerTests::resamplingAndDownmix()
{
    QString error; AudioInfo info;
    QVERIFY(inspectAudio(m_path, &info, &error));
    PcmDecoder decoder;
    QVERIFY(decoder.open(info, output(44100, 2), &error));
    qint64 frames = 0;
    while (!decoder.atEnd()) {
        const QByteArray bytes = decoder.read(1024, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        for (int i = 0; i < bytes.size(); i += 4) QCOMPARE(bytes.mid(i, 2), bytes.mid(i + 2, 2));
        frames += bytes.size() / 4;
    }
    QVERIFY(qAbs(frames - 132300) <= 1);
    const QString stereo = create("stereo.wav", 16000, 2);
    QVERIFY(inspectAudio(stereo, &info, &error));
    PcmDecoder mono;
    QVERIFY(mono.open(info, output(), &error));
    QVERIFY(mono.seek(8000, &error));
    const QByteArray bytes = mono.read(64, &error);
    for (char byte : bytes) QCOMPARE(byte, char(0));
    // An alternating Nyquist signal must be rejected when downsampling.
    const QString high = m_directory.filePath("high.wav");
    SF_INFO sf = {}; sf.samplerate = 48000; sf.channels = 1; sf.format = SF_FORMAT_WAV | SF_FORMAT_PCM_16;
    SNDFILE *file = sf_open(QFile::encodeName(high).constData(), SFM_WRITE, &sf);
    QVERIFY(file);
    QVector<short> samples(4800);
    for (int i = 0; i < samples.size(); ++i) samples[i] = i % 2 ? 30000 : -30000;
    sf_writef_short(file, samples.data(), samples.size()); sf_close(file);
    QVERIFY(inspectAudio(high, &info, &error));
    PcmDecoder low;
    QVERIFY(low.open(info, output(8000), &error));
    const QByteArray filtered = low.read(700, &error);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    for (int i = 100; i < 600; ++i)
        QVERIFY(qAbs(qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(filtered.constData() + i * 2))) < 1000);
}

void PlayerTests::aggregateRanges()
{
    WaveformData data; PeakBatch batch;
    for (int i = 0; i < 10003; ++i) { Peak peak; peak.minimum = -(i % 29) / 29.0f; peak.maximum = (i % 31) / 31.0f; batch.append(peak); }
    data.append(batch);
    for (int first = 0; first < batch.size(); first += 113) {
        const int end = qMin(batch.size(), first + 1001);
        Peak expected = batch[first];
        for (int i = first + 1; i < end; ++i) { expected.minimum = qMin(expected.minimum, batch[i].minimum); expected.maximum = qMax(expected.maximum, batch[i].maximum); }
        const Peak got = data.range(first, end);
        QCOMPARE(got.minimum, expected.minimum); QCOMPARE(got.maximum, expected.maximum);
    }
}

void PlayerTests::waveformAndCache()
{
    const QString stereo = create("antiphase.wav", 16000, 2);
    AudioInfo info; QString error; QVERIFY(inspectAudio(stereo, &info, &error));
    const QString cache = m_directory.filePath("cache");
    WaveformData data;
    for (int pass = 0; pass < 3; ++pass) {
        data.clear();
        WaveformWorker worker(info, cache, 7);
        QSignalSpy completed(&worker, &WaveformWorker::completed);
        QSignalSpy failed(&worker, &WaveformWorker::failed);
        connect(&worker, &WaveformWorker::batchReady, this, [&data](quint64 job, const PeakBatch &batch) { QCOMPARE(job, quint64(7)); data.append(batch); });
        worker.start();
        QTRY_COMPARE(completed.size(), 1);
        worker.wait();
        QCOMPARE(failed.size(), 0);
        QCOMPARE(completed.first().at(1).toBool(), pass == 1);
        QCOMPARE(data.binCount(), 150LL);
        const Peak pulse = data.range(25, 26);
        QVERIFY(pulse.maximum > 0.74f); QVERIFY(pulse.minimum < -0.74f);
        QCOMPARE(data.range(0, 10).maximum, 0.0f);
        if (pass == 1) {
            QFile file(WaveformWorker::cachePath(info, cache)); QVERIFY(file.open(QIODevice::ReadWrite));
            QVERIFY(file.seek(20)); QCOMPARE(file.write("BAD!", 4), 4LL);
        }
    }
}

void PlayerTests::fractionalWindowRate()
{
    const QString path = create("11025.wav", 11025);
    AudioInfo info; QString error; QVERIFY(inspectAudio(path, &info, &error));
    WaveformWorker worker(info, m_directory.filePath("fractional-cache"), 1);
    WaveformData data;
    connect(&worker, &WaveformWorker::batchReady, this, [&data](quint64, const PeakBatch &batch) { data.append(batch); });
    QSignalSpy completed(&worker, &WaveformWorker::completed);
    worker.start(); QTRY_COMPARE(completed.size(), 1); worker.wait();
    QCOMPARE(data.binCount(), 150LL);
    QVERIFY(data.range(125, 126).maximum > 0.74f);
}

void PlayerTests::unwritableCacheAndCancellation()
{
    AudioInfo info; QString error; QVERIFY(inspectAudio(m_path, &info, &error));
    const QString notDirectory = m_directory.filePath("not-a-directory");
    QFile file(notDirectory); QVERIFY(file.open(QIODevice::WriteOnly)); file.write("x"); file.close();
    WaveformWorker worker(info, notDirectory, 1);
    QSignalSpy warning(&worker, &WaveformWorker::warning), done(&worker, &WaveformWorker::completed);
    worker.start(); QTRY_COMPARE(done.size(), 1); worker.wait();
    QVERIFY(!warning.isEmpty());
    WaveformWorker cancelled(info, notDirectory, 2);
    QSignalSpy cancelledDone(&cancelled, &WaveformWorker::completed);
    cancelled.cancel(); cancelled.start(); QVERIFY(cancelled.wait(2000));
    QCoreApplication::processEvents(); QCOMPARE(cancelledDone.size(), 0);
}

void PlayerTests::decoderQueue()
{
    AudioInfo info; QString error; QVERIFY(inspectAudio(m_path, &info, &error));
    DecodeWorker worker(info, output());
    QSignalSpy failed(&worker, &DecodeWorker::failed);
    worker.start(); QTRY_VERIFY(worker.bufferedBytes() >= 32000);
    QVERIFY(worker.bufferedBytes() <= 64000);
    for (int i = 0; i < 100; ++i) worker.seek(i * 100);
    worker.seek(24000);
    QTRY_VERIFY(worker.bufferedBytes() >= 128);
    const QByteArray bytes = worker.take(128);
    QVERIFY(qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(bytes.constData() + 80)) > 24000);
    worker.seek(info.frames); QTRY_VERIFY(worker.finishedReading());
    worker.shutdown(); QCOMPARE(failed.size(), 0);
}

void PlayerTests::engineStates()
{
    PlaybackEngine engine; QString error;
    QVERIFY(engine.open(m_path, &error));
    QCOMPARE(engine.state(), PlaybackEngine::Stopped);
    engine.seekToMs(1500); QCOMPARE(engine.positionMs(), 1500LL);
    engine.seekToMs(-1); QCOMPARE(engine.positionMs(), 1500LL);
    engine.seekToMs(3001); QCOMPARE(engine.positionMs(), 1500LL);
    engine.stop(); QCOMPARE(engine.positionMs(), 0LL);
    engine.close(); QCOMPARE(engine.state(), PlaybackEngine::Closed);
}

void PlayerTests::timelineInteraction()
{
    TimelineWidget widget(false); widget.resize(1001, 250);
    WaveformData data;
    widget.setRecording(72000000, recordingStart(m_path), &data);
    widget.setViewport(36000000, 60000);
    QSignalSpy seeks(&widget, &TimelineWidget::seekRequested);
    QTest::mouseClick(&widget, Qt::LeftButton, Qt::NoModifier, QPoint(500, 100));
    QCOMPARE(seeks.size(), 1); QCOMPARE(seeks.first().first().toLongLong(), 36030000LL);
    QSignalSpy views(&widget, &TimelineWidget::viewportChanged);
    QWheelEvent wheel(QPointF(500, 100), QPointF(500, 100), QPoint(), QPoint(0, 120), 120, Qt::Vertical, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(&widget, &wheel);
    QCOMPARE(widget.viewSpan(), 48000LL); QCOMPARE(widget.timeAt(500), 36030000LL);
    QVERIFY(!views.isEmpty());
    widget.setViewport(0, 1000); QCOMPARE(widget.viewSpan(), 1000LL);
    const QPixmap image = widget.grab(); QVERIFY(!image.isNull());
}

void PlayerTests::windowDateJump()
{
    MainWindow window;
    QVERIFY(window.openFile(m_path));
    QLineEdit *target = window.findChild<QLineEdit *>("targetTime");
    QPushButton *jump = window.findChild<QPushButton *>("jump");
    QLabel *position = window.findChild<QLabel *>("position");
    QVERIFY(target && jump && position);
    target->setText("2026-12-08 00:00:00.500"); QTest::mouseClick(jump, Qt::LeftButton);
    QVERIFY(position->text().contains("00:00:01.500"));
    const QString invalidName = create("20261207235959.wav");
    QVERIFY(window.openFile(invalidName)); QVERIFY(!target->isEnabled()); QVERIFY(!jump->isEnabled());
    TimelineWidget *timeline = window.findChild<TimelineWidget *>("detail");
    QTest::mouseClick(timeline, Qt::LeftButton, Qt::NoModifier, QPoint(timeline->width() / 2, 50));
    QVERIFY(!position->text().contains("相对时间 00:00:00.000"));
}

void PlayerTests::longRecording()
{
    const QString path = QString::fromLocal8Bit(qgetenv("MYVR_LONG_AUDIO"));
    if (path.isEmpty()) QSKIP("Set MYVR_LONG_AUDIO to a 20-hour WAV/RF64 fixture.");
    AudioInfo info; QString error;
    QVERIFY2(inspectAudio(path, &info, &error), qPrintable(error));
    QCOMPARE(info.durationMs(), 72000000LL);
    PcmDecoder decoder;
    QVERIFY(decoder.open(info, output(info.sampleRate), &error));
    for (qint64 ms : {500LL, 36000500LL, 71999500LL}) {
        QVERIFY(decoder.seek(ms * info.sampleRate / 1000, &error));
        const QByteArray bytes = decoder.read(100, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(qAbs(qFromLittleEndian<qint16>(reinterpret_cast<const uchar *>(bytes.constData()))) > 20000);
    }
    WaveformData data;
    WaveformWorker worker(info, m_directory.filePath("long-cache"), 1);
    QSignalSpy done(&worker, &WaveformWorker::completed), failed(&worker, &WaveformWorker::failed);
    connect(&worker, &WaveformWorker::batchReady, this, [&data](quint64, const PeakBatch &batch) { data.append(batch); });
    QElapsedTimer timer; timer.start(); worker.start();
    while (done.isEmpty() && failed.isEmpty() && timer.elapsed() < 240000) QTest::qWait(50);
    worker.cancel(); worker.wait();
    QCOMPARE(failed.size(), 0); QCOMPARE(done.size(), 1);
    QTRY_COMPARE(data.binCount(), 3600000LL);
    QVERIFY(data.range(3599975, 3599976).maximum > 0.7f);
    qInfo("20h analysis: %lld ms, %lld bins", timer.elapsed(), data.binCount());
#ifdef Q_OS_UNIX
    struct rusage usage = {};
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
#ifdef Q_OS_MAC
        qInfo("Peak resident memory: %.2f MiB", usage.ru_maxrss / 1048576.0);
#else
        qInfo("Peak resident memory: %.2f MiB", usage.ru_maxrss / 1024.0);
#endif
    }
#endif
}

void PlayerTests::preview()
{
    const QString path = QString::fromLocal8Bit(qgetenv("MYVR_PREVIEW_AUDIO"));
    const QString image = QString::fromLocal8Bit(qgetenv("MYVR_SCREENSHOT"));
    if (path.isEmpty() || image.isEmpty()) QSKIP("Set MYVR_PREVIEW_AUDIO and MYVR_SCREENSHOT for a visual preview.");
    MainWindow window; window.show();
    QVERIFY(window.openFile(path));
    QTest::qWait(500);
    window.findChild<TimelineWidget *>("detail")->setViewport(0, 60000);
    QVERIFY(window.grab().save(image));
}

void PlayerTests::audioDevicePlayback()
{
    if (!qEnvironmentVariableIsSet("MYVR_AUDIO_TEST")) QSKIP("Set MYVR_AUDIO_TEST=1 for real output-device playback.");
    PlaybackEngine engine; QString error; QSignalSpy failure(&engine, &PlaybackEngine::failed);
    QVERIFY(engine.open(m_path, &error)); engine.setVolume(0); engine.play();
    QVERIFY2(failure.isEmpty(), failure.isEmpty() ? "" : qPrintable(failure.first().first().toString()));
    QCOMPARE(engine.state(), PlaybackEngine::Playing);
    QTRY_VERIFY(engine.positionMs() >= 200);
    engine.pause(); const qint64 position = engine.positionMs(); QTest::qWait(100);
    QCOMPARE(engine.positionMs(), position); QCOMPARE(engine.state(), PlaybackEngine::Paused);
    engine.seekToMs(1500); QCOMPARE(engine.state(), PlaybackEngine::Paused); QCOMPARE(engine.positionMs(), 1500LL);
    engine.play(); QTRY_VERIFY(engine.positionMs() > 1600);
    engine.seekToMs(2500); QCOMPARE(engine.state(), PlaybackEngine::Playing);
    QElapsedTimer tail; tail.start();
    QSignalSpy done(&engine, &PlaybackEngine::playbackFinished);
    QTRY_COMPARE(done.size(), 1); QCOMPARE(engine.positionMs(), 3000LL);
    QVERIFY2(tail.elapsed() >= 300, "The final audio buffer must drain before completion.");
    QCOMPARE(failure.size(), 0);
}

QTEST_MAIN(PlayerTests)
#include "test_player.moc"
