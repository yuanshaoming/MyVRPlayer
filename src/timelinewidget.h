#ifndef TIMELINEWIDGET_H
#define TIMELINEWIDGET_H

#include "waveform.h"
#include <QWidget>

class TimelineWidget : public QWidget {
    Q_OBJECT
public:
    explicit TimelineWidget(bool overview, QWidget *parent = nullptr);
    void setRecording(qint64 duration, const QDateTime &start, const WaveformData *data);
    void setPosition(qint64 position);
    void setViewport(qint64 start, qint64 span);
    qint64 viewStart() const { return m_viewStart; }
    qint64 viewSpan() const { return m_viewSpan; }
    qint64 timeAt(int x) const;
signals:
    void seekRequested(qint64 milliseconds);
    void viewportChanged(qint64 start, qint64 span);
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
private:
    bool m_overview;
    const WaveformData *m_data = nullptr;
    QDateTime m_start;
    qint64 m_duration = 0;
    qint64 m_position = 0;
    qint64 m_viewStart = 0;
    qint64 m_viewSpan = 0;
    qint64 m_selectionStart = 0;
    qint64 m_selectionSpan = 0;
    int m_dragX = 0;
    qint64 m_dragStart = 0;
    bool m_dragging = false;
};

#endif
