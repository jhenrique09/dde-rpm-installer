// SPDX-FileCopyrightText: 2022-2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "utils.h"
#include "ddlog.h"

#include <QApplication>
#include <QMimeDatabase>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QThread>

DWIDGET_USE_NAMESPACE

Utils::Utils(QObject *parent)
    : QObject(parent)
{
    qCDebug(appLog) << "Utils constructed";
}

QString Utils::loadFontFamilyByType(FontType fontType)
{
    qCDebug(appLog) << "Loading font family for type:" << fontType;
    Q_UNUSED(fontType);
    QFont font;
    return font.family();
}

QFont Utils::loadFontBySizeAndWeight(const QString &fontFamily, int fontSize, int fontWeight)
{
    qCDebug(appLog) << "Loading font by size and weight:" << fontFamily << fontSize << fontWeight;
    Q_UNUSED(fontSize)

    QFont font(fontFamily);
    font.setWeight((QFont::Weight)fontWeight);

    return font;
}

void Utils::bindFontBySizeAndWeight(QWidget *widget, const QString &fontFamily, int fontSize, int fontWeight)
{
    if (nullptr == widget) {
        qCWarning(appLog) << "Cannot bind font to null widget";
        return;
    }
    qCDebug(appLog) << "Binding font to widget:" << widget->objectName() << fontFamily << fontSize << fontWeight;
    QFont font = loadFontBySizeAndWeight(fontFamily, fontSize, fontWeight);
    widget->setFont(font);

    DFontSizeManager::SizeType sizeType = DFontSizeManager::T6;
    switch (fontSize) {
        case 10: {
            sizeType = DFontSizeManager::T10;
        } break;
        case 11: {
            sizeType = DFontSizeManager::T9;
        } break;
        case 12: {
            sizeType = DFontSizeManager::T8;
        } break;
        case 13: {
            sizeType = DFontSizeManager::T7;
        } break;
        case 14: {
            sizeType = DFontSizeManager::T6;
        } break;
        case 17: {
            sizeType = DFontSizeManager::T5;
        } break;
        case 20: {
            sizeType = DFontSizeManager::T4;
        } break;
        case 24: {
            sizeType = DFontSizeManager::T3;
        } break;
        case 30: {
            sizeType = DFontSizeManager::T2;
        } break;
        case 40: {
            sizeType = DFontSizeManager::T1;
        } break;
    }
    qCDebug(appLog) << "Binding font size type" << sizeType << "and weight" << fontWeight;

    DFontSizeManager *fontManager = DFontSizeManager::instance();
    fontManager->bind(widget, sizeType, fontWeight);
}

QString Utils::holdTextInRect(const QFont &font, const QString &srcText, const QSize &size)
{
    qCDebug(appLog) << "Hold text in rect, font:" << font.family() << ", srcText:" << srcText << ", size:" << size;

    if (srcText.isEmpty() || size.width() <= 0 || size.height() <= 0) {
        qCDebug(appLog) << "Invalid input parameters, returning empty or original text";
        return srcText;
    }

    QFontMetrics fm(font);
    const int lineHeight = fm.height();
    const int maxLines = size.height() / lineHeight;

    if (maxLines <= 0) {
        qCDebug(appLog) << "Height too small for any line, returning empty";
        return QString();
    }

    // Use QTextLayout for proper word wrapping
    QTextLayout textLayout(srcText, font);
    textLayout.beginLayout();

    QString resultText;
    int currentLine = 0;
    const int textWidth = size.width();

    while (currentLine < maxLines) {
        QTextLine line = textLayout.createLine();
        if (!line.isValid()) {
            break;
        }

        line.setLineWidth(textWidth);
        const int lineStart = line.textStart();
        const int lineLength = line.textLength();

        // Check if we're at the last allowed line and there's more text
        if (currentLine == maxLines - 1 && lineStart + lineLength < srcText.length()) {
            // Elide the remaining text
            QString remainingText = srcText.mid(lineStart);
            QString elidedText = fm.elidedText(remainingText, Qt::ElideRight, textWidth);
            if (!resultText.isEmpty()) {
                resultText += "\n";
            }
            resultText += elidedText;
            break;
        }

        // Add current line to result
        if (!resultText.isEmpty()) {
            resultText += "\n";
        }
        resultText += srcText.mid(lineStart, lineLength);

        currentLine++;
    }

    textLayout.endLayout();

    qCDebug(appLog) << "Hold text in rect, text:" << resultText;
    return resultText;
}

QString Utils::holdTextInRect(const QFont &font, const QString &srcText, const int &width)
{
    qCDebug(appLog) << "Hold text in rect, font:" << font.family() << ", srcText:" << srcText << ", width:" << width;

    if (srcText.isEmpty() || width <= 0) {
        qCDebug(appLog) << "Invalid input parameters, returning original text";
        return srcText;
    }

    const int effectiveWidth = width - 12;
    if (effectiveWidth <= 0) {
        qCDebug(appLog) << "Width too small after margin, returning original text";
        return srcText;
    }

    // Use QTextLayout for proper word wrapping
    QTextLayout textLayout(srcText, font);
    textLayout.beginLayout();

    QString resultText;

    while (true) {
        QTextLine line = textLayout.createLine();
        if (!line.isValid()) {
            break;
        }

        line.setLineWidth(effectiveWidth);
        const int lineStart = line.textStart();
        const int lineLength = line.textLength();

        // Add current line to result
        if (!resultText.isEmpty()) {
            resultText += "\n";
        }
        resultText += srcText.mid(lineStart, lineLength);
    }

    textLayout.endLayout();

    qCDebug(appLog) << "Hold text in rect, text:" << resultText;
    return resultText;
}

/**
 * @return word wrap \a text acording to \a textWidth, this function not threadsafe
 */
QString Utils::formatWrapText(const QString &text, int textWidth)
{
    qCDebug(appLog) << "Format wrap text, text:" << text << ", textWidth:" << textWidth;
    // GUI thread only
    if (QThread::currentThread() != qApp->thread()) {
        qCDebug(appLog) << "Not in GUI thread, return text";
        return text;
    }

    if (text.isEmpty() || !textWidth) {
        qCDebug(appLog) << "Text is empty or textWidth is 0, return text";
        return text;
    }

    QString tipsText;

    static QTextDocument kFormatDoc;
    kFormatDoc.setTextWidth(textWidth);
    kFormatDoc.setPlainText(text);
    // call size trigger internal layout
    kFormatDoc.size();

    QTextBlock block = kFormatDoc.firstBlock();
    while (block.isValid()) {
        if (QTextLayout *textLay = block.layout()) {
            for (int i = 0; i < textLay->lineCount(); ++i) {
                QTextLine line = textLay->lineAt(i);
                line.textStart();

                if (!tipsText.isEmpty()) {
                    tipsText.append('\n');
                }
                tipsText.append(text.mid(line.textStart(), line.textLength()));
            }
        }

        block = block.next();
    }

    qCDebug(appLog) << "Format wrap text, tipsText:" << tipsText;
    return tipsText;
}


bool Utils::isRpmFile(const QString &path)
{
    return path.endsWith(".rpm", Qt::CaseInsensitive) ||
           QMimeDatabase().mimeTypeForFile(path).inherits("application/x-rpm");
}

QIcon Utils::packageIcon()
{
    // application-x-rpm falls back to the generic package icon of the theme
    return QIcon::fromTheme("application-x-rpm", QIcon::fromTheme("package-x-generic", QIcon::fromTheme("dde-rpm-installer")));
}

DebApplicationHelper *DebApplicationHelper::instance()
{
    // qCDebug(appLog) << "Get deb application helper instance";
    static DebApplicationHelper *phelper = new DebApplicationHelper;

    return phelper;
}

#define CAST_INT static_cast<int>

static QColor light_qpalette[QPalette::NColorRoles]{
    QColor("#414d68"),                           // WindowText
    QColor("#e5e5e5"),                           // Button
    QColor("#e6e6e6"),                           // Light
    QColor("#e5e5e5"),                           // Midlight
    QColor("#001A2E"),                           // Dark  -- changed origin is #e3e3e3
    QColor("#e4e4e4"),                           // Mid
    QColor("#414d68"),                           // Text
    Qt::black,                                   // BrightText
    QColor("#414d68"),                           // ButtonText
    Qt::white,                                   // Base
    QColor("#f8f8f8"),                           // Window
    QColor(0, 0, 0, CAST_INT(0.05 * 255)),       // Shadow
    QColor("#0081ff"),                           // Highlight
    QColor(0, 45, 255, CAST_INT(0.5 * 255)),     // HighlightedText   //old Qt::white
    QColor("#0082fa"),                           // Link
    QColor("#ad4579"),                           // LinkVisited
    QColor(0, 0, 0, CAST_INT(0.03 * 255)),       // AlternateBase
    Qt::white,                                   // NoRole
    QColor(255, 255, 255, CAST_INT(0.8 * 255)),  // ToolTipBase
    QColor("#526A7F")                            // ToolTipText -- changed origin is Qt::black
};

static QColor dark_qpalette[QPalette::NColorRoles]{
    QColor("#c0c6d4"),                            // WindowText
    QColor("#444444"),                            // Button
    QColor("#484848"),                            // Light
    QColor("#474747"),                            // Midlight
    QColor("#C0C6D4"),                            // Dark      -- changed origin is #414141
    QColor("#434343"),                            // Mid
    QColor("#c0c6d4"),                            // Text
    Qt::white,                                    // BrightText
    QColor("#c0c6d4"),                            // ButtonText
    QColor(255, 255, 255, CAST_INT(0.05 * 255)),  // Base --- changed origin is #282828
    QColor("#252525"),                            // Window
    QColor(0, 0, 0, CAST_INT(0.05 * 255)),        // Shadow
    QColor("#095EFF"),                            // Highlight         //old : #0081ff
    QColor("#0059D2"),                            // HighlightedText   //old: b8d3ff
    QColor("#0082fa"),                            // Link
    QColor("#ad4579"),                            // LinkVisited
    QColor(0, 0, 0, CAST_INT(0.05 * 255)),        // AlternateBase
    Qt::black,                                    // NoRole
    QColor(45, 45, 45, CAST_INT(0.8 * 255)),      // ToolTipBase
    QColor("#6D7C88")                             // ToolTipText -- changed origin is #c0c6d4
};

static QColor light_dpalette[DPalette::NColorTypes]{
    QColor(),                               // NoType
    QColor(0, 0, 0, CAST_INT(255 * 0.03)),  // ItemBackground
    QColor("#414d68"),                      // TextTitle
    QColor("#609DC8"),                      // TextTips --- changed origin is #526A7F
    QColor("#FF5A5A"),                      // TextWarning -- changed origin is #FF5736
    QColor("#7C7C7C"),                      // TextLively  -- changed origin is #0082FA
    QColor("#417505"),                      // LightLively -- changed origin is #25b7ff
    QColor("#47790C"),                      // DarkLively -- changed origin is #0098ff
    QColor(0, 0, 0, CAST_INT(0.03 * 255))   // FrameBorder
};

static QColor dark_dpalette[DPalette::NColorTypes]{
    QColor(),                                     // NoType
    QColor(255, 255, 255, CAST_INT(255 * 0.05)),  // ItemBackground
    QColor("#c0c6d4"),                            // TextTitle
    QColor("#6D7C88"),                            // TextTips
    QColor("#9A2F2F"),                            // TextWarning -- changed origin is #FF5736
    QColor("#7C7C7C"),                            // TextLively -- changed origin is #0082FA
    QColor("#417505"),                            // LightLively -- changed origin is #0056c1
    QColor("#47790C"),                            // DarkLively  -- changed origin is #004c9c
    QColor(0, 0, 0, CAST_INT(0.08 * 255))         // FrameBorder
};

DPalette DebApplicationHelper::standardPalette(DGuiApplicationHelper::ColorType type) const
{
    qCDebug(appLog) << "Get deb application helper instance";
    DPalette pa;
    const QColor *qcolor_list, *dcolor_list;

    if (type == DarkType) {
        qCDebug(appLog) << "Dark type";
        qcolor_list = dark_qpalette;
        dcolor_list = dark_dpalette;
    } else {
        qCDebug(appLog) << "Light type";
        qcolor_list = light_qpalette;
        dcolor_list = light_dpalette;
    }

    for (int i = 0; i < DPalette::NColorRoles; ++i) {
        QPalette::ColorRole role = static_cast<QPalette::ColorRole>(i);

        QColor color = qcolor_list[i];
        pa.setColor(DPalette::Active, role, color);
        generatePaletteColor(pa, role, type);
    }

    for (int i = 0; i < DPalette::NColorTypes; ++i) {
        DPalette::ColorType role = static_cast<DPalette::ColorType>(i);

        QColor color = dcolor_list[i];
        pa.setColor(DPalette::Active, role, color);
        generatePaletteColor(pa, role, type);
    }

    return *const_cast<const DPalette *>(&pa);
}

DPalette DebApplicationHelper::palette(const QWidget *widget, const QPalette &base) const
{
    // qCDebug(appLog) << "Get palette, widget:" << widget << ", base:" << base;
    Q_UNUSED(base)

    DPalette palette;

    do {
        // 存在自定义palette时应该根据其自定义的palette获取对应色调的DPalette
        const QPalette &wp = widget->palette();

        palette = standardPalette(toColorType(wp));

        // 关注控件palette改变的事件
        const_cast<QWidget *>(widget)->installEventFilter(const_cast<DebApplicationHelper *>(this));
    } while (false);

    return palette;
}

void DebApplicationHelper::setPalette(QWidget *widget, const DPalette &palette)
{
    // qCDebug(appLog) << "Set palette, widget:" << widget << ", palette:" << palette;
    // 记录此控件被设置过palette
    if (nullptr == widget)
        return;
    widget->setProperty("_d_set_palette", true);
    widget->setPalette(palette);
}

void DebApplicationHelper::resetPalette(QWidget *widget)
{
    // qCDebug(appLog) << "Reset palette, widget:" << widget;
    if (nullptr == widget)
        return;
    widget->setProperty("_d_set_palette", QVariant());
    widget->setAttribute(Qt::WA_SetPalette, false);
}
