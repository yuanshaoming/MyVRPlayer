#include "timelinewidget.h"
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <QWheelEvent>
#include <cmath>

TimelineWidget::TimelineWidget(bool overview, QWidget *parent) : QWidget(parent), m_overview(overview)
{
    setMinimumHeight(overview ? 100 : 220);
    setMouseTracking(true);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setToolTip(QString::fromUtf8("左键点击定位；滚轮缩放；中键拖动平移"));
}

void TimelineWidget::setRecording(qint64 duration, const QDateTime &start, const WaveformData *data)
{
    m_duration = duration; m_start = start; m_data = data;
    m_position = m_viewStart = m_selectionStart = 0;
    m_viewSpan = m_selectionSpan = duration;
    update();
}

void TimelineWidget::setPosition(qint64 position) { m_position = position; update(); }

void TimelineWidget::setViewport(qint64 start, qint64 span)
{
    span = qBound(qMin(qint64(1000), m_duration), span, m_duration);
    start = qBound(qint64(0), start, qMax(qint64(0), m_duration - span));
    if (m_overview) { m_selectionStart = start; m_selectionSpan = span; }
    else { m_viewStart = start; m_viewSpan = span; }
    update();
}

qint64 TimelineWidget::timeAt(int x) const
{
    if (width() <= 1) return m_viewStart;
    return qBound(qint64(0), m_viewStart + qint64(double(qBound(0, x, width() - 1))
                  / (width() - 1) * m_viewSpan), m_duration);
}

void TimelineWidget::paintEvent(QPaintEvent *)
{
    QPainter painter(this);
    painter.fillRect(rect(), QColor("#172332"));
    const int top = 30, bottom = height() - 20;
    const int center = (top + bottom) / 2;
    if (!m_duration || !m_viewSpan) {
        painter.setPen(QColor("#aab8c8"));
        painter.drawText(rect(), Qt::AlignCenter, QString::fromUtf8("打开 WAV 文件以查看录音时间线"));
        return;
    }
    const double scale = double(width() - 1) / m_viewSpan;
    const qint64 analyzedEnd = m_data ? qMin(m_duration, m_data->binCount() * 20) : 0;
    const int pendingX = qBound(0, int((analyzedEnd - m_viewStart) * scale), width());
    if (analyzedEnd < m_viewStart + m_viewSpan) {
        const QRect pending(pendingX, top, width() - pendingX, bottom - top);
        painter.fillRect(pending, QBrush(QColor("#263545"), Qt::BDiagPattern));
        painter.setPen(QColor("#aab8c8"));
        if (pending.width() > 70) painter.drawText(pending, Qt::AlignCenter, QString::fromUtf8("待分析"));
    }
    painter.setPen(QColor("#34465b"));
    painter.drawLine(0, center, width(), center);
    painter.setPen(QColor("#4bd4bc"));
    if (m_data) {
        const double amplitude = (bottom - top) / 2.0;
        for (int x = 0; x < width(); ++x) {
            const qint64 firstMs = timeAt(x), endMs = timeAt(x + 1);
            const qint64 first = firstMs / 20;
            if (first >= m_data->binCount()) break;
            const Peak peak = m_data->range(first, qMax(first + 1, (endMs + 19) / 20));
            painter.drawLine(x, center - int(qBound(-1.0f, peak.maximum, 1.0f) * amplitude),
                             x, center - int(qBound(-1.0f, peak.minimum, 1.0f) * amplitude));
        }
    }
    const qint64 steps[] = {100, 200, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000,
                            120000, 300000, 600000, 1800000, 3600000, 7200000, 21600000, 86400000};
    qint64 step = steps[sizeof(steps) / sizeof(steps[0]) - 1];
    for (qint64 candidate : steps) if (candidate * scale >= 145) { step = candidate; break; }
    painter.setPen(QColor("#b7c9db"));
    // Align calendar ticks to the recording clock, not merely to file start.
    const qint64 origin = m_start.isValid() ? m_start.toMSecsSinceEpoch() : 0;
    const qint64 firstTick = ((origin + m_viewStart + step - 1) / step) * step - origin;
    int labelRight = -8;
    for (qint64 ms = firstTick; ms <= m_viewStart + m_viewSpan; ms += step) {
        const int x = int((ms - m_viewStart) * scale);
        painter.drawLine(x, top - 5, x, top);
        QString label;
        if (m_start.isValid()) label = m_start.addMSecs(ms).toString(step < 1000 ? "HH:mm:ss.zzz" : "MM-dd HH:mm:ss");
        else label = elapsedText(ms);
        const int textWidth = painter.fontMetrics().width(label);
        const int labelLeft = qBound(2, x + 4, qMax(2, width() - textWidth - 2));
        if (labelLeft >= labelRight + 8) {
            painter.drawText(labelLeft, 18, label);
            labelRight = labelLeft + textWidth;
        }
    }
    if (m_overview && m_selectionSpan < m_duration) {
        const QRectF selection(m_selectionStart * scale, top, m_selectionSpan * scale, bottom - top);
        painter.fillRect(selection, QColor(103, 165, 244, 35));
        painter.setPen(QColor("#73adff")); painter.drawRect(selection);
    }
    if (m_position >= m_viewStart && m_position <= m_viewStart + m_viewSpan) {
        const int x = int((m_position - m_viewStart) * scale);
        painter.setPen(QPen(QColor("#ffca74"), 2));
        painter.drawLine(x, top, x, bottom);
    }
}

void TimelineWidget::mousePressEvent(QMouseEvent *event)
{
    if (!m_duration) return;
    if (event->button() == Qt::LeftButton) emit seekRequested(timeAt(event->pos().x()));
    if (event->button() == Qt::MiddleButton && !m_overview) {
        m_dragging = true; m_dragX = event->pos().x(); m_dragStart = m_viewStart;
        setCursor(Qt::ClosedHandCursor);
    }
}

void TimelineWidget::mouseMoveEvent(QMouseEvent *event)
{
    if (!m_duration) return;
    if (m_dragging) {
        const qint64 offset = qint64(double(event->pos().x() - m_dragX) / qMax(1, width() - 1) * m_viewSpan);
        setViewport(m_dragStart - offset, m_viewSpan);
        emit viewportChanged(m_viewStart, m_viewSpan);
        return;
    }
    const qint64 ms = timeAt(event->pos().x());
    const QString relative = QString::fromUtf8("相对时间 %1").arg(elapsedText(ms));
    QToolTip::showText(event->globalPos(), m_start.isValid()
        ? m_start.addMSecs(ms).toString("yyyy-MM-dd HH:mm:ss.zzz") + QLatin1Char('\n') + relative : relative, this);
}

void TimelineWidget::mouseReleaseEvent(QMouseEvent *event)
{
    if (event->button() == Qt::MiddleButton) { m_dragging = false; unsetCursor(); }
}

void TimelineWidget::wheelEvent(QWheelEvent *event)
{
    if (!m_duration) return;
    const qint64 start = m_overview ? m_selectionStart : m_viewStart;
    const qint64 span = m_overview ? m_selectionSpan : m_viewSpan;
    const qint64 anchor = timeAt(event->pos().x());
    const double factor = std::pow(1.25, -event->angleDelta().y() / 120.0);
    const qint64 newSpan = qBound(qMin(qint64(1000), m_duration), qint64(span * factor), m_duration);
    const double ratio = span ? qBound(0.0, double(anchor - start) / span, 1.0) : 0.5;
    const qint64 newStart = qBound(qint64(0), anchor - qint64(ratio * newSpan), m_duration - newSpan);
    setViewport(newStart, newSpan);
    emit viewportChanged(newStart, newSpan);
    event->accept();
}
