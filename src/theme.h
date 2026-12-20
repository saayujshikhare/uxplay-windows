#pragma once

#include <QColor>
#include <QString>

class QApplication;
class QGraphicsDropShadowEffect;
class QWidget;

enum class ThemeMode {
    Dark,
    Light
};

struct ThemePalette {
    QColor window;
    QColor surface;
    QColor surfaceRaised;
    QColor surfaceInset;
    QColor accent;
    QColor accent2;
    QColor accentSoft;
    QColor text;
    QColor muted;
    QColor faint;
    QColor border;
    QColor highlight;
    QColor shadow;
    QColor danger;
    QColor success;
    QColor groove;
    QColor handle;
    QColor selection;
};

namespace Theme {

ThemeMode mode();
const ThemePalette &palette();
void setMode(ThemeMode mode);

QColor alpha(const QColor &color, int alpha);
QString styleSheet(ThemeMode mode);

// Applies the palette and style sheet to every widget and refreshes the
// neumorphic shadows. Safe to call again when the user switches theme.
void apply(QApplication *app, ThemeMode mode);
void repolish(QWidget *widget);

// Adds one soft, raised shadow to a widget. Levels: card, raised, accent,
// small, pill. The shadow is updated automatically on a theme switch.
QGraphicsDropShadowEffect *addShadow(QWidget *widget,
                                     const QString &level = QStringLiteral("card"));
void updateShadow(QGraphicsDropShadowEffect *effect, const QString &level);

} // namespace Theme
