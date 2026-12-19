#include "ui/ThemeManager.h"

#include <QApplication>
#include <QFont>
#include <QPalette>
#include <cmath>

ThemePalette ThemeManager::paletteFor(AppTheme theme) {
    ThemePalette p;
    if (theme == AppTheme::Dark) {
        p.windowBg = QColor("#0F1115");
        p.sidebarBg = QColor("#13161C");
        p.cardBg = QColor("#171B22");
        p.surfaceAltBg = QColor("#1E232D");
        p.border = QColor("#282E3A");
        p.textPrimary = QColor("#ECEFF4");
        p.textSecondary = QColor("#98A2B3");
        p.accent = QColor("#4C7BF4");
        p.accentHover = QColor("#5F89F7");
        p.danger = QColor("#E05252");
        p.success = QColor("#3FB984");
        p.warning = QColor("#E5A93C");
    } else {
        p.windowBg = QColor("#F5F6F8");
        p.sidebarBg = QColor("#FFFFFF");
        p.cardBg = QColor("#FFFFFF");
        p.surfaceAltBg = QColor("#EEF1F5");
        p.border = QColor("#D9DFEA");
        p.textPrimary = QColor("#161920");
        p.textSecondary = QColor("#5C6573");
        p.accent = QColor("#3A66DB");
        p.accentHover = QColor("#2F58C9");
        p.danger = QColor("#D14343");
        p.success = QColor("#1E9B66");
        p.warning = QColor("#C8861A");
    }
    return p;
}

QString ThemeManager::buildStyleSheet(AppTheme theme, double scale) {
    const ThemePalette p = paletteFor(theme);
    auto px = [scale](int base) -> QString {
        return QString::number(std::max(1, static_cast<int>(std::lround(base * scale)))) + "px";
    };

    return QString(R"(
        QWidget {
            color: %1;
            font-size: %11;
        }
        QMainWindow, QDialog {
            background-color: %2;
        }
        QWidget#Sidebar {
            background-color: %3;
            border-right: 1px solid %4;
        }
        QWidget#Card, QFrame#Card {
            background-color: %5;
            border: 1px solid %4;
            border-radius: 10px;
        }
        QWidget#SurfaceAlt, QFrame#SurfaceAlt {
            background-color: %6;
            border: 1px solid %4;
            border-radius: 8px;
        }
        QLabel#PageTitle {
            font-size: %12;
            font-weight: 600;
            color: %1;
        }
        QLabel#SectionTitle {
            font-size: %13;
            font-weight: 600;
            color: %1;
        }
        QLabel#MutedText {
            color: %7;
            font-size: %14;
        }
        QPushButton {
            background-color: %6;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 7px 14px;
            font-weight: 500;
            color: %1;
        }
        QPushButton:hover {
            border-color: %8;
        }
        QPushButton:disabled {
            opacity: 0.5;
            color: %7;
        }
        QPushButton#PrimaryButton {
            background-color: %8;
            border: 1px solid %8;
            color: #FFFFFF;
            font-weight: 600;
        }
        QPushButton#PrimaryButton:hover {
            background-color: %9;
            border-color: %9;
        }
        QPushButton#DangerButton {
            background-color: %10;
            border: 1px solid %10;
            color: #FFFFFF;
            font-weight: 600;
        }
        QPushButton#NavButton {
            background-color: transparent;
            border: none;
            border-radius: 8px;
            padding: 10px 14px;
            text-align: left;
            color: %7;
            font-weight: 500;
        }
        QPushButton#NavButton:hover {
            background-color: %6;
            color: %1;
        }
        QPushButton#NavButton[active="true"] {
            background-color: %6;
            color: %1;
            font-weight: 600;
            border-left: 3px solid %8;
        }
        QLineEdit, QComboBox, QSpinBox, QPlainTextEdit, QListWidget {
            background-color: %6;
            border: 1px solid %4;
            border-radius: 7px;
            padding: 6px 10px;
            color: %1;
            selection-background-color: %8;
            selection-color: #FFFFFF;
        }
        QComboBox::drop-down {
            border: none;
            width: 24px;
        }
        QComboBox QAbstractItemView {
            background-color: %5;
            border: 1px solid %4;
            color: %1;
            selection-background-color: %8;
            selection-color: #FFFFFF;
        }
        QProgressBar {
            background-color: %6;
            border: 1px solid %4;
            border-radius: 5px;
            text-align: center;
            height: 16px;
            color: %1;
        }
        QProgressBar::chunk {
            background-color: %8;
            border-radius: 4px;
        }
        QSlider::groove:horizontal {
            height: 5px;
            background: %4;
            border-radius: 2px;
        }
        QSlider::handle:horizontal {
            background: %8;
            width: 14px;
            height: 14px;
            margin: -5px 0;
            border-radius: 7px;
        }
        QCheckBox {
            spacing: 8px;
        }
        QTabWidget::pane {
            border: 1px solid %4;
            border-radius: 8px;
            background-color: %5;
        }
        QTabBar::tab {
            background-color: transparent;
            color: %7;
            padding: 8px 16px;
            border-bottom: 2px solid transparent;
            font-weight: 500;
        }
        QTabBar::tab:selected {
            color: %1;
            border-bottom: 2px solid %8;
            font-weight: 600;
        }
        QScrollArea {
            border: none;
            background-color: transparent;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 2px;
        }
        QScrollBar::handle:vertical {
            background: %4;
            border-radius: 4px;
            min-height: 24px;
        }
        QMenu {
            background-color: %5;
            border: 1px solid %4;
            padding: 5px;
        }
        QMenu::item {
            padding: 6px 20px;
            border-radius: 5px;
        }
        QMenu::item:selected {
            background-color: %8;
            color: #FFFFFF;
        }
    )")
        .arg(p.textPrimary.name())        // %1
        .arg(p.windowBg.name())           // %2
        .arg(p.sidebarBg.name())          // %3
        .arg(p.border.name())             // %4
        .arg(p.cardBg.name())             // %5
        .arg(p.surfaceAltBg.name())       // %6
        .arg(p.textSecondary.name())      // %7
        .arg(p.accent.name())             // %8
        .arg(p.accentHover.name())        // %9
        .arg(p.danger.name())             // %10
        .arg(px(13))                      // %11
        .arg(px(21))                      // %12
        .arg(px(15))                      // %13
        .arg(px(12));                     // %14
}

void ThemeManager::applyToApplication(QApplication* app, AppTheme theme, double scale) {
    if (!app) return;
    const ThemePalette p = paletteFor(theme);

    QPalette pal;
    pal.setColor(QPalette::Window, p.windowBg);
    pal.setColor(QPalette::WindowText, p.textPrimary);
    pal.setColor(QPalette::Base, p.surfaceAltBg);
    pal.setColor(QPalette::AlternateBase, p.cardBg);
    pal.setColor(QPalette::Text, p.textPrimary);
    pal.setColor(QPalette::Button, p.surfaceAltBg);
    pal.setColor(QPalette::ButtonText, p.textPrimary);
    pal.setColor(QPalette::Highlight, p.accent);
    pal.setColor(QPalette::HighlightedText, Qt::white);
    app->setPalette(pal);

    QFont f = app->font();
    f.setPointSizeF(10.0 * scale);
    app->setFont(f);

    app->setStyleSheet(buildStyleSheet(theme, scale));
}
