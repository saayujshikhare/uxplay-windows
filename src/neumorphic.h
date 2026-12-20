#pragma once

#include <QAbstractButton>
#include <QColor>
#include <QImage>
#include <QPushButton>
#include <QRectF>
#include <QSlider>
#include <QWidget>

class QPainter;

enum class NeuIcon {
    None,
    Play,
    Pause,
    Next,
    Previous,
    Rewind,
    Forward,
    Music,
    Dashboard,
    Settings,
    Volume,
    AirPlay,
    Spotify,
    Check
};

Q_DECLARE_METATYPE(NeuIcon)

void drawNeuIcon(QPainter &painter, NeuIcon icon, const QRectF &rect,
                 const QColor &color);

class NeuButton : public QPushButton {
    Q_OBJECT

public:
    enum class Kind {
        Raised,
        Accent,
        Ghost,
        Nav,
        Danger
    };

    explicit NeuButton(QWidget *parent = nullptr);
    NeuButton(const QString &text, NeuIcon icon, Kind kind,
              QWidget *parent = nullptr);

    void setKind(Kind kind);
    Kind kind() const { return m_kind; }
    void setIcon(NeuIcon icon);
    NeuIcon icon() const { return m_icon; }
    void setIconSize(int size);
    int iconSize() const { return m_iconSize; }
    void setCircular(bool circular);
    bool isCircular() const { return m_circular; }
    void setCornerRadius(qreal radius);
    void setHorizontalPadding(int padding);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
    bool event(QEvent *event) override;

private:
    void syncShadow();
    void updateHover(bool hovered);

    Kind m_kind = Kind::Raised;
    NeuIcon m_icon = NeuIcon::None;
    int m_iconSize = 20;
    bool m_circular = false;
    qreal m_cornerRadius = 0;
    int m_horizontalPadding = 22;
    bool m_hovered = false;
};

class CoverArtWidget : public QWidget {
    Q_OBJECT

public:
    explicit CoverArtWidget(QWidget *parent = nullptr);

    void setImage(const QImage &image);
    void clearImage();
    QImage image() const { return m_image; }
    void setDiameter(int diameter);
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QImage m_image;
    int m_diameter = 250;
};

class ToggleSwitch : public QAbstractButton {
    Q_OBJECT

public:
    explicit ToggleSwitch(QWidget *parent = nullptr);

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;
};

// A slider that jumps to the clicked position on the groove. Drag handling
// for the handle still comes from QSlider.
class ClickSlider : public QSlider {
    Q_OBJECT

public:
    explicit ClickSlider(Qt::Orientation orientation, QWidget *parent = nullptr);

signals:
    void clickedValue(int value);

protected:
    void mousePressEvent(QMouseEvent *event) override;
};
