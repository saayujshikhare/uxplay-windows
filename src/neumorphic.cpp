#include "neumorphic.h"
#include "theme.h"

#include <QEvent>
#include <QFontMetrics>
#include <QGraphicsDropShadowEffect>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionSlider>

#include <cmath>

namespace {

QColor mix(const QColor &first, const QColor &second, qreal amount)
{
    const qreal t = qBound(0.0, amount, 1.0);
    return QColor::fromRgbF(
        first.redF() * (1.0 - t) + second.redF() * t,
        first.greenF() * (1.0 - t) + second.greenF() * t,
        first.blueF() * (1.0 - t) + second.blueF() * t,
        first.alphaF() * (1.0 - t) + second.alphaF() * t
    );
}

} // namespace

void drawNeuIcon(QPainter &p, NeuIcon icon, const QRectF &target,
                 const QColor &color)
{
    if (icon == NeuIcon::None) {
        return;
    }

    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    const qreal side = qMin(target.width(), target.height());
    p.translate(target.center().x() - side / 2.0,
                target.center().y() - side / 2.0);
    p.scale(side / 24.0, side / 24.0);

    QPen pen(color, 2.1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);

    switch (icon) {
    case NeuIcon::Play: {
        QPainterPath path;
        path.moveTo(8.5, 5.4);
        path.lineTo(19.0, 12.0);
        path.lineTo(8.5, 18.6);
        path.closeSubpath();
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawPath(path);
        break;
    }
    case NeuIcon::Pause: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(6.4, 5.0, 4.2, 14.0), 1.8, 1.8);
        p.drawRoundedRect(QRectF(13.4, 5.0, 4.2, 14.0), 1.8, 1.8);
        break;
    }
    case NeuIcon::Next: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath path;
        path.moveTo(5.5, 5.8);
        path.lineTo(14.0, 12.0);
        path.lineTo(5.5, 18.2);
        path.closeSubpath();
        p.drawPath(path);
        p.drawRoundedRect(QRectF(15.6, 5.5, 2.8, 13.0), 1.4, 1.4);
        break;
    }
    case NeuIcon::Previous: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath path;
        path.moveTo(18.5, 5.8);
        path.lineTo(10.0, 12.0);
        path.lineTo(18.5, 18.2);
        path.closeSubpath();
        p.drawPath(path);
        p.drawRoundedRect(QRectF(5.6, 5.5, 2.8, 13.0), 1.4, 1.4);
        break;
    }
    case NeuIcon::Rewind: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (qreal x : {3.6, 10.8}) {
            QPainterPath path;
            path.moveTo(x + 8.0, 6.3);
            path.lineTo(x, 12.0);
            path.lineTo(x + 8.0, 17.7);
            path.closeSubpath();
            p.drawPath(path);
        }
        break;
    }
    case NeuIcon::Forward: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        for (qreal x : {5.2, 12.4}) {
            QPainterPath path;
            path.moveTo(x, 6.3);
            path.lineTo(x + 8.0, 12.0);
            path.lineTo(x, 17.7);
            path.closeSubpath();
            p.drawPath(path);
        }
        break;
    }
    case NeuIcon::Music: {
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(9.5, 16.2), QPointF(9.5, 6.2));
        p.drawLine(QPointF(18.0, 14.4), QPointF(18.0, 4.6));
        p.drawLine(QPointF(9.5, 6.2), QPointF(18.0, 4.6));
        p.drawLine(QPointF(9.5, 9.0), QPointF(18.0, 7.4));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(7.4, 16.7), 2.9, 2.2);
        p.drawEllipse(QPointF(15.9, 14.9), 2.9, 2.2);
        break;
    }
    case NeuIcon::Dashboard: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawRoundedRect(QRectF(4.0, 4.0, 7.0, 7.0), 2.2, 2.2);
        p.drawRoundedRect(QRectF(13.0, 4.0, 7.0, 7.0), 2.2, 2.2);
        p.drawRoundedRect(QRectF(4.0, 13.0, 7.0, 7.0), 2.2, 2.2);
        p.drawRoundedRect(QRectF(13.0, 13.0, 7.0, 7.0), 2.2, 2.2);
        break;
    }
    case NeuIcon::Settings: {
        p.drawLine(QPointF(4.5, 7.0), QPointF(19.5, 7.0));
        p.drawLine(QPointF(4.5, 12.0), QPointF(19.5, 12.0));
        p.drawLine(QPointF(4.5, 17.0), QPointF(19.5, 17.0));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        p.drawEllipse(QPointF(9.0, 7.0), 2.5, 2.5);
        p.drawEllipse(QPointF(15.5, 12.0), 2.5, 2.5);
        p.drawEllipse(QPointF(8.0, 17.0), 2.5, 2.5);
        break;
    }
    case NeuIcon::Volume: {
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath speaker;
        speaker.moveTo(4.0, 9.5);
        speaker.lineTo(8.0, 9.5);
        speaker.lineTo(12.5, 5.8);
        speaker.lineTo(12.5, 18.2);
        speaker.lineTo(8.0, 14.5);
        speaker.lineTo(4.0, 14.5);
        speaker.closeSubpath();
        p.drawPath(speaker);
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(11.3, 8.6, 4.0, 6.8), -55 * 16, 110 * 16);
        p.drawArc(QRectF(11.6, 6.0, 7.5, 12.0), -52 * 16, 104 * 16);
        break;
    }
    case NeuIcon::AirPlay: {
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(5.0, 15.0), QPointF(5.0, 18.0));
        p.drawLine(QPointF(5.0, 18.0), QPointF(8.0, 18.0));
        p.drawLine(QPointF(16.0, 18.0), QPointF(19.0, 18.0));
        p.drawLine(QPointF(19.0, 18.0), QPointF(19.0, 6.0));
        p.drawLine(QPointF(19.0, 6.0), QPointF(5.0, 6.0));
        p.drawLine(QPointF(5.0, 6.0), QPointF(5.0, 15.0));
        p.setPen(Qt::NoPen);
        p.setBrush(color);
        QPainterPath triangle;
        triangle.moveTo(12.0, 11.0);
        triangle.lineTo(17.0, 16.0);
        triangle.lineTo(17.0, 21.0);
        triangle.lineTo(7.0, 21.0);
        triangle.lineTo(7.0, 16.0);
        triangle.closeSubpath();
        p.drawPath(triangle);
        break;
    }
    case NeuIcon::Spotify: {
        p.setPen(QPen(color, 2.0, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(QPointF(12.0, 12.0), 8.6, 8.6);
        p.drawArc(QRectF(6.5, 7.6, 12.5, 8.0), 205 * 16, 130 * 16);
        p.drawArc(QRectF(7.2, 11.0, 10.2, 7.0), 205 * 16, 130 * 16);
        p.drawArc(QRectF(8.0, 14.1, 8.0, 6.0), 205 * 16, 130 * 16);
        break;
    }
    case NeuIcon::Check: {
        p.setPen(QPen(color, 2.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawLine(QPointF(5.0, 12.5), QPointF(10.0, 17.2));
        p.drawLine(QPointF(10.0, 17.2), QPointF(19.2, 7.0));
        break;
    }
    case NeuIcon::None:
        break;
    }
    p.restore();
}

NeuButton::NeuButton(QWidget *parent)
    : QPushButton(parent)
{
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QAbstractButton::toggled, this, [this]() { update(); });
    syncShadow();
}

NeuButton::NeuButton(const QString &text, NeuIcon icon, Kind kind, QWidget *parent)
    : QPushButton(text, parent), m_kind(kind), m_icon(icon)
{
    setCursor(Qt::PointingHandCursor);
    setAttribute(Qt::WA_Hover, true);
    setFocusPolicy(Qt::StrongFocus);
    connect(this, &QAbstractButton::toggled, this, [this]() { update(); });
    syncShadow();
}

void NeuButton::setKind(Kind kind)
{
    if (m_kind == kind) {
        return;
    }
    m_kind = kind;
    syncShadow();
    updateGeometry();
    update();
}

void NeuButton::setIcon(NeuIcon icon)
{
    m_icon = icon;
    update();
}

void NeuButton::setIconSize(int size)
{
    m_iconSize = qMax(8, size);
    updateGeometry();
    update();
}

void NeuButton::setCircular(bool circular)
{
    m_circular = circular;
    update();
}

void NeuButton::setCornerRadius(qreal radius)
{
    m_cornerRadius = radius;
    update();
}

void NeuButton::setHorizontalPadding(int padding)
{
    m_horizontalPadding = qMax(0, padding);
    updateGeometry();
    update();
}

void NeuButton::syncShadow()
{
    QString level;
    if (m_kind == Kind::Accent) {
        level = QStringLiteral("accent");
    } else if (m_kind == Kind::Raised || m_kind == Kind::Danger) {
        level = QStringLiteral("raised");
    }

    if (level.isEmpty()) {
        if (graphicsEffect() && graphicsEffect()->property("neuShadowLevel").isValid()) {
            setGraphicsEffect(nullptr);
        }
        return;
    }

    auto *effect = qobject_cast<QGraphicsDropShadowEffect *>(graphicsEffect());
    if (!effect) {
        effect = new QGraphicsDropShadowEffect(this);
        setGraphicsEffect(effect);
    }
    Theme::updateShadow(effect, level);
}

QSize NeuButton::sizeHint() const
{
    if (m_circular || text().isEmpty()) {
        const int side = m_icon == NeuIcon::None && text().isEmpty()
            ? 42
            : qMax(42, m_iconSize + 26);
        return QSize(side, side);
    }

    const QFontMetrics metrics(font());
    int width = metrics.horizontalAdvance(text()) + m_horizontalPadding * 2;
    if (m_icon != NeuIcon::None) {
        width += m_iconSize + 9;
    }
    if (m_kind == Kind::Nav) {
        width = qMax(width, 170);
    }
    return QSize(width, 42);
}

QSize NeuButton::minimumSizeHint() const
{
    return sizeHint();
}

bool NeuButton::event(QEvent *event)
{
    if (event->type() == QEvent::HoverEnter) {
        updateHover(true);
    } else if (event->type() == QEvent::HoverLeave) {
        updateHover(false);
    } else if (event->type() == QEvent::EnabledChange) {
        update();
    }
    return QPushButton::event(event);
}

void NeuButton::updateHover(bool hovered)
{
    if (m_hovered == hovered) {
        return;
    }
    m_hovered = hovered;
    update();
}

void NeuButton::paintEvent(QPaintEvent *)
{
    const ThemePalette theme = Theme::palette();
    const bool light = Theme::mode() == ThemeMode::Light;
    const bool enabled = isEnabled();
    const bool down = isDown();
    const bool hovered = m_hovered || underMouse();
    const bool checked = isChecked();

    QRectF rect = QRectF(this->rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    qreal radius = m_cornerRadius > 0.0
        ? m_cornerRadius
        : (m_circular ? rect.height() / 2.0 : qMin(18.0, rect.height() / 2.0));

    QColor bgStart = Qt::transparent;
    QColor bgEnd = Qt::transparent;
    QColor border = Qt::transparent;
    QColor content = theme.text;
    bool drawBackground = true;

    switch (m_kind) {
    case Kind::Accent:
        bgStart = theme.accent.lighter(hovered ? 116 : 107);
        bgEnd = theme.accent2.lighter(hovered ? 108 : 100);
        if (down) {
            bgStart = theme.accent.darker(112);
            bgEnd = theme.accent2.darker(112);
        }
        border = Theme::alpha(Qt::white, 58);
        content = Qt::white;
        break;
    case Kind::Raised:
        bgStart = theme.surfaceRaised.lighter(hovered ? 112 : 106);
        bgEnd = theme.surface.darker(hovered ? 96 : 101);
        if (down || checked) {
            bgStart = theme.surfaceInset;
            bgEnd = theme.surfaceRaised.darker(102);
        }
        border = theme.highlight;
        content = theme.text;
        break;
    case Kind::Danger:
        bgStart = mix(theme.surfaceRaised, theme.danger, hovered ? 0.24 : 0.14);
        bgEnd = mix(theme.surface, theme.danger, 0.08);
        border = Theme::alpha(theme.danger, 120);
        content = theme.danger;
        break;
    case Kind::Ghost:
        drawBackground = hovered || checked;
        bgStart = Theme::alpha(theme.accent, light ? 26 : 30);
        bgEnd = Theme::alpha(theme.accent2, light ? 16 : 20);
        border = hovered || checked ? Theme::alpha(theme.accent, 85) : Qt::transparent;
        content = hovered || checked ? theme.text : theme.muted;
        break;
    case Kind::Nav:
        if (checked) {
            bgStart = Theme::alpha(theme.accent, light ? 64 : 74);
            bgEnd = Theme::alpha(theme.accent2, light ? 28 : 38);
            border = Theme::alpha(theme.accent, 125);
            content = theme.text;
        } else {
            drawBackground = hovered;
            bgStart = Theme::alpha(theme.accent, light ? 22 : 26);
            bgEnd = Theme::alpha(theme.accent2, 10);
            border = hovered ? Theme::alpha(theme.accent, 55) : Qt::transparent;
            content = theme.muted;
        }
        break;
    }

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    if (!enabled) {
        painter.setOpacity(0.42);
    }

    if (drawBackground) {
        QLinearGradient gradient(rect.topLeft(), rect.bottomRight());
        gradient.setColorAt(0.0, bgStart);
        gradient.setColorAt(1.0, bgEnd);
        painter.setPen(Qt::NoPen);
        painter.setBrush(gradient);
        painter.drawRoundedRect(rect, radius, radius);

        if (m_kind == Kind::Raised || m_kind == Kind::Accent) {
            const QColor highlight = m_kind == Kind::Accent
                ? Theme::alpha(Qt::white, 95)
                : Theme::alpha(Qt::white, light ? 185 : 42);
            QPainterPath topLine;
            topLine.moveTo(rect.left() + radius, rect.top() + 1.3);
            topLine.lineTo(rect.right() - radius, rect.top() + 1.3);
            painter.setPen(QPen(highlight, 1.2, Qt::SolidLine, Qt::RoundCap));
            painter.drawPath(topLine);
        }

        if (border.alpha() > 0) {
            painter.setPen(QPen(border, 1.0));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(rect, radius, radius);
        }
    }

    if (m_kind == Kind::Nav && checked) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(theme.accent);
        painter.drawRoundedRect(QRectF(rect.left() + 5.0,
                                       rect.center().y() - 10.0,
                                       3.5, 20.0), 1.8, 1.8);
    }

    if (hasFocus() && enabled) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Theme::alpha(theme.accent, 190), 1.6));
        painter.drawRoundedRect(rect.adjusted(2.0, 2.0, -2.0, -2.0),
                                qMax(4.0, radius - 2.0), qMax(4.0, radius - 2.0));
    }

    const QRectF iconRect(rect.center().x() - m_iconSize / 2.0,
                          rect.center().y() - m_iconSize / 2.0,
                          m_iconSize, m_iconSize);
    const QFontMetrics metrics(font());
    const int textWidth = text().isEmpty() ? 0 : metrics.horizontalAdvance(text());
    const int gap = 10;
    const int contentHeight = metrics.height();

    if (m_kind == Kind::Nav) {
        if (m_icon != NeuIcon::None) {
            QRectF navIcon(rect.left() + 21.0,
                           rect.center().y() - m_iconSize / 2.0,
                           m_iconSize, m_iconSize);
            drawNeuIcon(painter, m_icon, navIcon,
                        checked ? theme.accent : content);
        }
        if (!text().isEmpty()) {
            painter.setPen(content);
            QFont navFont = font();
            navFont.setWeight(QFont::DemiBold);
            painter.setFont(navFont);
            const QRectF textRect(rect.left() + 54.0, rect.top(),
                                  rect.width() - 64.0, rect.height());
            painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
        }
    } else if (!text().isEmpty() && m_icon == NeuIcon::None) {
        painter.setPen(content);
        painter.setFont(font());
        painter.drawText(rect, Qt::AlignCenter, text());
    } else if (!text().isEmpty()) {
        const qreal totalWidth = m_iconSize + gap + textWidth;
        const qreal startX = rect.center().x() - totalWidth / 2.0;
        QRectF shiftedIcon(startX,
                           rect.center().y() - m_iconSize / 2.0,
                           m_iconSize, m_iconSize);
        drawNeuIcon(painter, m_icon, shiftedIcon, content);
        painter.setPen(content);
        painter.setFont(font());
        QRectF textRect(startX + m_iconSize + gap,
                        rect.center().y() - contentHeight / 2.0,
                        textWidth + 2, contentHeight);
        painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, text());
    } else if (m_icon != NeuIcon::None) {
        drawNeuIcon(painter, m_icon, iconRect, content);
    }
}

CoverArtWidget::CoverArtWidget(QWidget *parent)
    : QWidget(parent)
{
    setFixedSize(m_diameter, m_diameter);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    Theme::addShadow(this, QStringLiteral("raised"));
}

void CoverArtWidget::setImage(const QImage &image)
{
    if (image.isNull()) {
        clearImage();
        return;
    }
    m_image = image;
    update();
}

void CoverArtWidget::clearImage()
{
    if (m_image.isNull()) {
        return;
    }
    m_image = QImage();
    update();
}

void CoverArtWidget::setDiameter(int diameter)
{
    m_diameter = qMax(80, diameter);
    setFixedSize(m_diameter, m_diameter);
    updateGeometry();
    update();
}

QSize CoverArtWidget::sizeHint() const
{
    return QSize(m_diameter, m_diameter);
}

void CoverArtWidget::paintEvent(QPaintEvent *)
{
    const ThemePalette theme = Theme::palette();
    const bool light = Theme::mode() == ThemeMode::Light;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::SmoothPixmapTransform, true);

    const QRectF circleRect = QRectF(rect()).adjusted(5.0, 5.0, -5.0, -5.0);
    QPainterPath clip;
    clip.addEllipse(circleRect);

    QLinearGradient placeholder(circleRect.topLeft(), circleRect.bottomRight());
    placeholder.setColorAt(0.0, Theme::alpha(theme.accent, light ? 90 : 75));
    placeholder.setColorAt(0.55, theme.surfaceRaised);
    placeholder.setColorAt(1.0, Theme::alpha(theme.accent2, light ? 60 : 55));
    painter.setPen(Qt::NoPen);
    painter.setBrush(placeholder);
    painter.drawEllipse(circleRect);

    if (!m_image.isNull()) {
        painter.save();
        painter.setClipPath(clip);
        const QSize scaled = m_image.size().scaled(circleRect.size().toSize(),
                                                    Qt::KeepAspectRatioByExpanding);
        const QImage fitted = m_image.scaled(scaled, Qt::KeepAspectRatioByExpanding,
                                             Qt::SmoothTransformation);
        const QRectF source((fitted.width() - circleRect.width()) / 2.0,
                            (fitted.height() - circleRect.height()) / 2.0,
                            circleRect.width(), circleRect.height());
        painter.drawImage(circleRect, fitted, source);
        QLinearGradient sheen(circleRect.topLeft(), circleRect.bottomRight());
        sheen.setColorAt(0.0, Theme::alpha(Qt::white, light ? 40 : 22));
        sheen.setColorAt(0.42, Theme::alpha(Qt::white, 0));
        sheen.setColorAt(1.0, Theme::alpha(Qt::black, light ? 16 : 50));
        painter.fillPath(clip, sheen);
        painter.restore();
    } else {
        const qreal iconSide = circleRect.width() * 0.32;
        drawNeuIcon(painter, NeuIcon::Music,
                    QRectF(circleRect.center().x() - iconSide / 2.0,
                           circleRect.center().y() - iconSide / 2.0,
                           iconSide, iconSide),
                    Theme::alpha(theme.text, light ? 110 : 135));
    }

    QLinearGradient ring(circleRect.topLeft(), circleRect.bottomRight());
    ring.setColorAt(0.0, Theme::alpha(Qt::white, light ? 235 : 92));
    ring.setColorAt(0.5, Theme::alpha(theme.accent, light ? 80 : 90));
    ring.setColorAt(1.0, Theme::alpha(theme.shadow, light ? 70 : 160));
    painter.setBrush(Qt::NoBrush);
    painter.setPen(QPen(QBrush(ring), 2.0));
    painter.drawEllipse(circleRect.adjusted(0.5, 0.5, -0.5, -0.5));

    if (light) {
        painter.setPen(QPen(Theme::alpha(Qt::white, 170), 1.2));
        painter.drawArc(circleRect.adjusted(2.0, 2.0, -2.0, -2.0), 105 * 16, 85 * 16);
    }
}

ToggleSwitch::ToggleSwitch(QWidget *parent)
    : QAbstractButton(parent)
{
    setCheckable(true);
    setCursor(Qt::PointingHandCursor);
    setFixedSize(sizeHint());
    connect(this, &QAbstractButton::toggled, this, [this]() { update(); });
}

QSize ToggleSwitch::sizeHint() const
{
    return QSize(52, 30);
}

QSize ToggleSwitch::minimumSizeHint() const
{
    return sizeHint();
}

void ToggleSwitch::paintEvent(QPaintEvent *)
{
    const ThemePalette theme = Theme::palette();
    const bool light = Theme::mode() == ThemeMode::Light;
    const bool on = isChecked();

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QRectF pill = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
    const qreal radius = pill.height() / 2.0;

    QLinearGradient background(pill.topLeft(), pill.bottomRight());
    if (on) {
        background.setColorAt(0.0, theme.accent);
        background.setColorAt(1.0, theme.accent2);
    } else {
        background.setColorAt(0.0, theme.groove.darker(106));
        background.setColorAt(1.0, theme.surfaceInset.lighter(106));
    }
    painter.setPen(QPen(on ? Theme::alpha(Qt::white, 55) : theme.border, 1.0));
    painter.setBrush(background);
    painter.drawRoundedRect(pill, radius, radius);

    const qreal knobRadius = pill.height() / 2.0 - 3.5;
    const qreal knobX = on
        ? pill.right() - knobRadius - 3.5
        : pill.left() + knobRadius + 3.5;
    const QPointF knobCenter(knobX, pill.center().y());

    if (!on) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(Theme::alpha(theme.shadow, light ? 55 : 140));
        painter.drawEllipse(knobCenter + QPointF(1.2, 1.5),
                            knobRadius, knobRadius);
    }
    QLinearGradient knob(knobCenter - QPointF(knobRadius, knobRadius),
                         knobCenter + QPointF(knobRadius, knobRadius));
    knob.setColorAt(0.0, Qt::white);
    knob.setColorAt(1.0, light ? QColor("#e4ebf9") : QColor("#dfe6ff"));
    painter.setPen(QPen(Theme::alpha(Qt::white, 190), 1.0));
    painter.setBrush(knob);
    painter.drawEllipse(knobCenter, knobRadius, knobRadius);

    if (hasFocus()) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Theme::alpha(theme.accent, 180), 1.5));
        painter.drawRoundedRect(pill.adjusted(2.0, 2.0, -2.0, -2.0),
                                radius - 2.0, radius - 2.0);
    }
}

ClickSlider::ClickSlider(Qt::Orientation orientation, QWidget *parent)
    : QSlider(orientation, parent)
{
    setCursor(Qt::PointingHandCursor);
}

void ClickSlider::mousePressEvent(QMouseEvent *event)
{
    if (event->button() == Qt::LeftButton && orientation() == Qt::Horizontal) {
        QStyleOptionSlider option;
        initStyleOption(&option);
        const QRect groove = style()->subControlRect(
            QStyle::CC_Slider, &option, QStyle::SC_SliderGroove, this);
        const QRect handle = style()->subControlRect(
            QStyle::CC_Slider, &option, QStyle::SC_SliderHandle, this);
        const QPoint position = event->position().toPoint();
        if (!handle.contains(position) && groove.width() > 0) {
            const int value = QStyle::sliderValueFromPosition(
                minimum(), maximum(),
                position.x() - groove.x(), groove.width(),
                option.upsideDown
            );
            setValue(value);
            emit clickedValue(value);
            event->accept();
            return;
        }
    }
    QSlider::mousePressEvent(event);
}
