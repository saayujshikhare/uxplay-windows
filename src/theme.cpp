#include "theme.h"

#include <QApplication>
#include <QGraphicsDropShadowEffect>
#include <QPalette>
#include <QStyle>
#include <QWidget>

namespace {
ThemeMode g_mode = ThemeMode::Dark;

ThemePalette darkPalette()
{
    ThemePalette p;
    p.window = QColor("#131823");
    p.surface = QColor("#1a2030");
    p.surfaceRaised = QColor("#232b3f");
    p.surfaceInset = QColor("#151b29");
    p.accent = QColor("#7284ff");
    p.accent2 = QColor("#9a7cf5");
    p.accentSoft = QColor(114, 132, 255, 46);
    p.text = QColor("#f1f4ff");
    p.muted = QColor("#929dbb");
    p.faint = QColor("#67728f");
    p.border = QColor("#2c364d");
    p.highlight = QColor(255, 255, 255, 20);
    p.shadow = QColor("#05070c");
    p.danger = QColor("#ff7d93");
    p.success = QColor("#5bd8b0");
    p.groove = QColor("#141a27");
    p.handle = QColor("#f2f5ff");
    p.selection = QColor(114, 132, 255, 72);
    return p;
}

ThemePalette lightPalette()
{
    ThemePalette p;
    p.window = QColor("#dbe4f5");
    p.surface = QColor("#e2eaf8");
    p.surfaceRaised = QColor("#eef3fd");
    p.surfaceInset = QColor("#d4dff2");
    p.accent = QColor("#6678f2");
    p.accent2 = QColor("#927cf5");
    p.accentSoft = QColor(102, 120, 242, 38);
    p.text = QColor("#3b4561");
    p.muted = QColor("#7783a1");
    p.faint = QColor("#98a4be");
    p.border = QColor("#cdd8ec");
    p.highlight = QColor(255, 255, 255, 190);
    p.shadow = QColor("#a6b5d3");
    p.danger = QColor("#dc5f79");
    p.success = QColor("#2e9d82");
    p.groove = QColor("#c9d5e9");
    p.handle = QColor("#f8faff");
    p.selection = QColor(102, 120, 242, 56);
    return p;
}

QString css(const QColor &color)
{
    if (color.alpha() == 255) {
        return color.name(QColor::HexRgb);
    }
    return QStringLiteral("rgba(%1, %2, %3, %4)")
        .arg(color.red())
        .arg(color.green())
        .arg(color.blue())
        .arg(color.alpha());
}

QString gradient(const QColor &start, const QColor &end)
{
    return QStringLiteral("qlineargradient(x1:0, y1:0, x2:1, y2:1, "
                          "stop:0 %1, stop:1 %2)")
        .arg(css(start), css(end));
}

} // namespace

namespace Theme {

ThemeMode mode()
{
    return g_mode;
}

const ThemePalette &palette()
{
    static const ThemePalette dark = darkPalette();
    static const ThemePalette light = lightPalette();
    return g_mode == ThemeMode::Light ? light : dark;
}

void setMode(ThemeMode mode)
{
    g_mode = mode;
}

QColor alpha(const QColor &color, int alphaValue)
{
    QColor result = color;
    result.setAlpha(qBound(0, alphaValue, 255));
    return result;
}

QString styleSheet(ThemeMode mode)
{
    const ThemePalette p = mode == ThemeMode::Light ? lightPalette() : darkPalette();

    const QString raisedGradient =
        gradient(p.surfaceRaised.lighter(104), p.surface.darker(102));
    const QString accentGradient = gradient(p.accent, p.accent2);
    const QString accentSoftGradient =
        gradient(alpha(p.accent, mode == ThemeMode::Light ? 46 : 58),
                 alpha(p.accent2, mode == ThemeMode::Light ? 26 : 34));

    QString sheet;
    sheet += QStringLiteral(R"QSS(
* {
    outline: 0;
}
QWidget {
    color: %TEXT%;
    font-family: "Segoe UI Variable Text", "Segoe UI", "Inter", sans-serif;
    font-size: 13px;
}
QMainWindow, QWidget#appRoot, QDialog {
    background-color: %WINDOW%;
}
QWidget#dashboardPage, QWidget#settingsPage, QWidget#pageContent {
    background: transparent;
}
QFrame#sidebar {
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 30px;
}
QLabel#brandTitle {
    font-size: 30px;
    font-weight: 800;
    color: %TEXT%;
}
QLabel#brandTag {
    font-size: 10px;
    font-weight: 800;
    color: %ACCENT%;
}
QLabel#brandSubtitle {
    color: %MUTED%;
    font-size: 12px;
}
QLabel#pageTitle {
    font-size: 28px;
    font-weight: 800;
    color: %TEXT%;
}
QLabel#pageSubtitle {
    color: %MUTED%;
    font-size: 13px;
}
QLabel#overline {
    color: %MUTED%;
    font-size: 10px;
    font-weight: 800;
}
QLabel#sectionTitle {
    color: %TEXT%;
    font-size: 17px;
    font-weight: 700;
}
QLabel#cardTitle {
    color: %TEXT%;
    font-size: 21px;
    font-weight: 700;
}
QLabel#mutedLabel {
    color: %MUTED%;
    font-size: 12px;
}
QLabel#smallMutedLabel {
    color: %FAINT%;
    font-size: 11px;
}
QLabel#trackTitle {
    color: %TEXT%;
    font-size: 25px;
    font-weight: 800;
}
QLabel#trackSubtitle {
    color: %MUTED%;
    font-size: 14px;
    font-weight: 600;
}
QLabel#timeLabel {
    color: %MUTED%;
    font-size: 11px;
    font-weight: 600;
}
QLabel#percentLabel {
    color: %MUTED%;
    font-size: 11px;
    font-weight: 700;
}
QLabel#sourceBadge {
    color: %ACCENT%;
    background-color: %ACCSOFT%;
    border: 1px solid %ACCBORDER%;
    border-radius: 11px;
    padding: 5px 12px;
    font-size: 10px;
    font-weight: 800;
}
QLabel#statusPill {
    color: %MUTED%;
    background-color: %SURFACE%;
    border: 1px solid %BORDER%;
    border-radius: 16px;
    padding: 7px 15px;
    font-size: 11px;
    font-weight: 700;
}
QLabel#statusPill[active="true"] {
    color: %TEXT%;
    border: 1px solid %ACCENTBORDER%;
    background-color: %SURFACEALT%;
}
QLabel#sidebarStatus {
    color: %MUTED%;
    background-color: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 14px;
    padding: 8px 12px;
    font-size: 11px;
    font-weight: 700;
}
QLabel#sidebarStatus[active="true"] {
    color: %SUCCESS%;
}
QLabel#versionLabel {
    color: %FAINT%;
    font-size: 11px;
}
QFrame#neumoCard {
    background: %RAISEDGRAD%;
    border: 1px solid %HIGHLIGHT%;
    border-radius: 30px;
}
QFrame#softCard {
    background: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 20px;
}
QFrame#spotifyHintCard {
    background: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 18px;
}
QLabel#notice {
    color: %DANGER%;
    font-size: 12px;
    font-weight: 600;
}
QLabel#notice[info="true"] {
    color: %MUTED%;
}
QLabel#emptyStateTitle {
    color: %TEXT%;
    font-size: 17px;
    font-weight: 700;
}
QLabel#emptyStateText {
    color: %MUTED%;
    font-size: 12px;
}
QLineEdit {
    color: %TEXT%;
    background-color: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 18px;
    padding: 10px 16px;
    selection-background-color: %ACCENT%;
    selection-color: #ffffff;
}
QLineEdit:focus {
    border: 1px solid %ACCENT%;
}
QLineEdit:disabled {
    color: %FAINT%;
}
QComboBox {
    color: %TEXT%;
    background-color: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 15px;
    padding: 8px 14px;
    min-height: 24px;
}
QComboBox:hover {
    border: 1px solid %ACCENTBORDER%;
}
QComboBox::drop-down {
    border: none;
    width: 30px;
}
QComboBox::down-arrow {
    image: url(:/icons/chevron-down.png);
    width: 12px;
    height: 12px;
}
QComboBox QAbstractItemView {
    color: %TEXT%;
    background-color: %RAISED%;
    border: 1px solid %BORDER%;
    border-radius: 12px;
    selection-background-color: %ACCSOFT%;
    selection-color: %TEXT%;
    padding: 4px;
    outline: 0;
}
QSlider {
    background: transparent;
}
QSlider::groove:horizontal {
    height: 8px;
    border-radius: 4px;
    background: %GROOVE%;
    border: 1px solid %BORDER%;
}
QSlider::sub-page:horizontal {
    background: %ACCENTGRAD%;
    border-radius: 4px;
}
QSlider::add-page:horizontal {
    background: %GROOVE%;
    border-radius: 4px;
}
QSlider::handle:horizontal {
    width: 18px;
    height: 18px;
    margin: -6px 0;
    border-radius: 10px;
    background-color: %HANDLE%;
    border: 2px solid %ACCENT%;
}
QSlider::handle:horizontal:hover {
    background-color: #ffffff;
}
QSlider::handle:horizontal:disabled {
    border: 2px solid %FAINT%;
    background-color: %SURFACE%;
}
QSlider::sub-page:horizontal:disabled {
    background: %FAINT%;
}
QScrollArea {
    border: none;
    background: transparent;
}
QScrollArea > QWidget > QWidget {
    background: transparent;
}
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 4px 0 4px 4px;
}
QScrollBar::handle:vertical {
    background: %BORDER%;
    min-height: 36px;
    border-radius: 4px;
}
QScrollBar::handle:vertical:hover {
    background: %MUTED%;
}
QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
    height: 0px;
}
QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical {
    background: transparent;
}
QScrollBar:horizontal {
    height: 0px;
}
QPushButton[trackRow="true"] {
    text-align: left;
    background: transparent;
    border: 1px solid transparent;
    border-radius: 16px;
    padding: 8px 12px;
}
QPushButton[trackRow="true"]:hover {
    background-color: %HOVER%;
    border: 1px solid %BORDER%;
}
QPushButton[trackRow="true"][current="true"] {
    background: %ACCSOFTGRAD%;
    border: 1px solid %ACCENTBORDER%;
}
QPushButton[trackRow="true"]:disabled {
    background: transparent;
}
QLabel#trackRowIndex {
    color: %FAINT%;
    font-size: 12px;
    font-weight: 700;
    background: transparent;
}
QLabel#trackRowTitle {
    color: %TEXT%;
    font-size: 14px;
    font-weight: 700;
    background: transparent;
}
QLabel#trackRowSub {
    color: %MUTED%;
    font-size: 11px;
    font-weight: 600;
    background: transparent;
}
QLabel#trackRowDuration {
    color: %MUTED%;
    font-size: 11px;
    font-weight: 600;
    background: transparent;
}
QLabel#trackRowPlay {
    color: %ACCENT%;
    font-size: 15px;
    font-weight: 800;
    background: transparent;
}
QToolTip {
    color: %TEXT%;
    background-color: %RAISED%;
    border: 1px solid %BORDER%;
    padding: 6px 8px;
}
QMenu {
    color: %TEXT%;
    background-color: %RAISED%;
    border: 1px solid %BORDER%;
    padding: 7px;
}
QMenu::item {
    padding: 8px 26px 8px 12px;
    border-radius: 8px;
}
QMenu::item:selected {
    background-color: %ACCSOFT%;
}
QMessageBox, QInputDialog {
    background-color: %SURFACE%;
}
QMessageBox QLabel {
    color: %TEXT%;
}
QPlainTextEdit {
    color: %TEXT%;
    background-color: %INSET%;
    border: 1px solid %BORDER%;
    border-radius: 14px;
    selection-background-color: %ACCENT%;
    selection-color: #ffffff;
}
)QSS");

    sheet.replace("%TEXT%", css(p.text));
    sheet.replace("%WINDOW%", css(p.window));
    sheet.replace("%SURFACE%", css(p.surface));
    sheet.replace("%SURFACEALT%", css(p.surfaceRaised));
    sheet.replace("%RAISED%", css(p.surfaceRaised));
    sheet.replace("%INSET%", css(p.surfaceInset));
    sheet.replace("%BORDER%", css(p.border));
    sheet.replace("%HIGHLIGHT%", css(p.highlight));
    sheet.replace("%ACCENT%", css(p.accent));
    sheet.replace("%ACCENTGRAD%", accentGradient);
    sheet.replace("%ACCSOFT%", css(p.accentSoft));
    sheet.replace("%ACCSOFTGRAD%", accentSoftGradient);
    sheet.replace("%ACCBORDER%", css(alpha(p.accent, mode == ThemeMode::Light ? 120 : 150)));
    sheet.replace("%ACCENTBORDER%", css(alpha(p.accent, mode == ThemeMode::Light ? 105 : 130)));
    sheet.replace("%MUTED%", css(p.muted));
    sheet.replace("%FAINT%", css(p.faint));
    sheet.replace("%SUCCESS%", css(p.success));
    sheet.replace("%DANGER%", css(p.danger));
    sheet.replace("%GROOVE%", css(p.groove));
    sheet.replace("%HANDLE%", css(p.handle));
    sheet.replace("%RAISEDGRAD%", raisedGradient);
    sheet.replace("%HOVER%", css(alpha(p.accent, mode == ThemeMode::Light ? 20 : 24)));
    return sheet;
}

void repolish(QWidget *widget)
{
    if (!widget) {
        return;
    }
    if (QStyle *style = widget->style()) {
        style->unpolish(widget);
        style->polish(widget);
    }
    widget->update();
}

void apply(QApplication *app, ThemeMode mode)
{
    if (!app) {
        return;
    }
    setMode(mode);
    const ThemePalette p = palette();

    QPalette pal = app->style()->standardPalette();
    pal.setColor(QPalette::Window, p.window);
    pal.setColor(QPalette::WindowText, p.text);
    pal.setColor(QPalette::Base, p.surfaceInset);
    pal.setColor(QPalette::AlternateBase, p.surface);
    pal.setColor(QPalette::Text, p.text);
    pal.setColor(QPalette::Button, p.surfaceRaised);
    pal.setColor(QPalette::ButtonText, p.text);
    pal.setColor(QPalette::Highlight, p.accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    pal.setColor(QPalette::ToolTipBase, p.surfaceRaised);
    pal.setColor(QPalette::ToolTipText, p.text);
    pal.setColor(QPalette::PlaceholderText, p.faint);
    pal.setColor(QPalette::Disabled, QPalette::Text, p.faint);
    pal.setColor(QPalette::Disabled, QPalette::ButtonText, p.faint);
    pal.setColor(QPalette::Disabled, QPalette::WindowText, p.faint);
    app->setPalette(pal);
    app->setStyleSheet(styleSheet(mode));

    const QWidgetList widgets = QApplication::allWidgets();
    for (QWidget *widget : widgets) {
        if (!widget) {
            continue;
        }
        if (auto *effect = qobject_cast<QGraphicsDropShadowEffect *>(
                widget->graphicsEffect())) {
            const QString level = effect->property("neuShadowLevel").toString();
            if (!level.isEmpty()) {
                updateShadow(effect, level);
            }
        }
    }
    for (QWidget *widget : widgets) {
        if (!widget) {
            continue;
        }
        if (QStyle *style = widget->style()) {
            style->unpolish(widget);
            style->polish(widget);
        }
        widget->update();
    }
}

QGraphicsDropShadowEffect *addShadow(QWidget *widget, const QString &level)
{
    if (!widget || widget->graphicsEffect()) {
        return nullptr;
    }
    auto *effect = new QGraphicsDropShadowEffect(widget);
    effect->setProperty("neuShadowLevel", level);
    widget->setGraphicsEffect(effect);
    updateShadow(effect, level);
    return effect;
}

void updateShadow(QGraphicsDropShadowEffect *effect, const QString &level)
{
    if (!effect) {
        return;
    }
    const ThemePalette p = palette();
    const bool light = g_mode == ThemeMode::Light;
    effect->setProperty("neuShadowLevel", level);

    if (level == QLatin1String("accent")) {
        effect->setColor(alpha(p.accent, light ? 125 : 135));
        effect->setBlurRadius(28);
        effect->setOffset(0, 8);
    } else if (level == QLatin1String("raised")) {
        effect->setColor(alpha(p.shadow, light ? 130 : 210));
        effect->setBlurRadius(22);
        effect->setOffset(6, 7);
    } else if (level == QLatin1String("small")) {
        effect->setColor(alpha(p.shadow, light ? 100 : 180));
        effect->setBlurRadius(14);
        effect->setOffset(3, 4);
    } else if (level == QLatin1String("pill")) {
        effect->setColor(alpha(p.shadow, light ? 70 : 150));
        effect->setBlurRadius(14);
        effect->setOffset(2, 3);
    } else {
        effect->setColor(alpha(p.shadow, light ? 105 : 205));
        effect->setBlurRadius(38);
        effect->setOffset(12, 13);
    }
}

} // namespace Theme
