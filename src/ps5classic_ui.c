#include "include/ps5classic_ui.h"
#include "include/fntsys.h"
#include "include/themes.h"
#include <stdio.h>
#include <string.h>

void ps5ClassicDrawBackdrop(int variant)
{
    (void)variant;
    rmDrawRectPrecise(0, 0, 640, 480, PS5C_COL_BG);
}

void ps5ClassicDrawPanel(int x, int y, int w, int h, int charcoalFill)
{
    rmDrawRoundedRect(x - 1, y - 1, w + 2, h + 2, 8, PS5C_COL_BORDER);
    rmDrawRoundedRect(x, y, w, h, 8, charcoalFill ? PS5C_COL_PANEL_ALT : PS5C_COL_PANEL);
}

void ps5ClassicDrawFocusPointer(int x, int y)
{
    /* Minimalist crisp white focus indicator dot/chevron */
    rmDrawQuadColor((float)(x - 4), (float)(y - 5),
                    (float)(x + 4), (float)y,
                    (float)(x - 4), (float)(y + 5),
                    (float)(x + 4), (float)y,
                    PS5C_COL_WHITE);
}

void ps5ClassicDrawRowBar(int x, int y, int w, int h, int focused)
{
    if (focused) {
        rmDrawRoundedRect(x, y, w, h, 6, GS_SETREG_RGBA(0x28, 0x28, 0x2E, 0x70));
        rmDrawRectPrecise(x, y + 4, 3, h - 8, PS5C_COL_WHITE);
    }
}

int ps5ClassicDrawHeading(int font, int x, int y, const char *text, int maxWidth)
{
    char fitted[96];

    if (text == NULL || text[0] == '\0')
        return x;

    strncpy(fitted, text, sizeof(fitted) - 1);
    fitted[sizeof(fitted) - 1] = '\0';
    if (maxWidth > 0)
        fntFitString(font, fitted, maxWidth);

    fntRenderString(font, x, y + 10, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, fitted, PS5C_COL_WHITE);
    return x + rmUnScaleX(fntCalcDimensions(font, fitted));
}

void ps5ClassicDrawToggleValue(int font, int rightX, int y, const char *value, int focused)
{
    if (value == NULL)
        return;

    fntRenderString(font, rightX, y, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, value,
                    focused ? PS5C_COL_WHITE : PS5C_COL_MUTED);
}

void ps5ClassicDrawTopBar(int activeTab, const char *deviceLabel, int badgeNum, int badgeTotal,
                          int boldFont, int semiFont, int smallFont)
{
    const char *tabNames[3] = { "Games", "Apps", "Settings" };
    int tabIds[3] = { 0, 2, 1 };
    int x = 32;
    int i;
    (void)boldFont;

    /* Pure black PS5 top bar with subtle bottom divider hairline */
    rmDrawRectPrecise(0, 0, 640, 56, PS5C_COL_BG);
    rmDrawRectPrecise(0, 56, 640, 1, PS5C_COL_HAIRLINE);

    fntRenderString(smallFont, x, 27, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "L1", PS5C_COL_DIM_TEXT);
    x += 28;

    for (i = 0; i < 3; i++) {
        int focused = (activeTab == tabIds[i]);
        int font = focused ? semiFont : 0;
        u64 col = focused ? PS5C_COL_WHITE : PS5C_COL_DIM_TEXT;
        int tw = rmUnScaleX(fntCalcDimensions(font, tabNames[i]));

        fntRenderString(font, x, 26, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, tabNames[i], col);
        if (focused) {
            rmDrawRectPrecise(x, 42, tw, 2, PS5C_COL_WHITE);
        }
        x += tw + 24;
    }

    fntRenderString(smallFont, x - 4, 27, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, "R1", PS5C_COL_DIM_TEXT);

    if (deviceLabel != NULL && deviceLabel[0] != '\0') {
        char tag[48];
        if (badgeTotal > 0)
            snprintf(tag, sizeof(tag), "%s  %d/%d", deviceLabel, badgeNum, badgeTotal);
        else
            snprintf(tag, sizeof(tag), "%s", deviceLabel);
        fntRenderString(smallFont, 608, 27, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, tag, PS5C_COL_MUTED);
    }
}

void ps5ClassicDrawFooterStrip(int footerTop)
{
    rmDrawRectPrecise(0, footerTop, 640, 480 - footerTop, PS5C_COL_BG);
    rmDrawRectPrecise(0, footerTop, 640, 1, PS5C_COL_HAIRLINE);
}

int ps5ClassicDrawHintBadge(int iconId, const char *label, int font, int x, int y, int enabled)
{
    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int iconH = 14;
    int iconW = 0;
    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    u64 textCol = enabled ? PS5C_COL_WHITE : PS5C_COL_DISABLED;
    u64 iconCol = enabled ? gDefaultCol : GS_SETREG_RGBA(0x50, 0x50, 0x50, 0x50);
    int curX = x;

    if (iconTex && iconTex->Mem && iconTex->Height > 0)
        iconW = (iconTex->Width * iconH) / iconTex->Height;

    if (iconW > 0) {
        rmDrawPixmap(iconTex, curX, y, ALIGN_VCENTER | ALIGN_LEFT, iconW, iconH, 1, iconCol);
        curX += rmWideScale(iconW) + 6;
    }
    fntRenderString(font, curX, y, ALIGN_VCENTER | ALIGN_LEFT, 0, 0, label, textCol);

    return curX + textW + 20;
}

int ps5ClassicDrawRightHintBadge(int iconId, const char *label, int font, int rightX, int y, int enabled)
{
    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int iconH = 14;
    int iconW = 0;
    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    int totalW;
    int startX;

    if (iconTex && iconTex->Mem && iconTex->Height > 0)
        iconW = (iconTex->Width * iconH) / iconTex->Height;

    totalW = (iconW > 0 ? rmWideScale(iconW) + 6 : 0) + textW;
    startX = rightX - totalW;
    ps5ClassicDrawHintBadge(iconId, label, font, startX, y, enabled);
    return startX - 18;
}

void ps5ClassicDrawChoiceButton(int font, int cx, int cy, const char *label, int focused)
{
    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    int w = textW + 28;
    int h = 28;

    if (w < 72)
        w = 72;

    rmDrawRoundedRect(cx - w / 2, cy - h / 2, w, h, 6, focused ? PS5C_COL_WHITE : PS5C_COL_PILL_IDLE);
    fntRenderString(font, cx, cy, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, label,
                    focused ? PS5C_COL_BLACK : PS5C_COL_WHITE);
}

void ps5ClassicDrawToast(const char *msg, int font)
{
    int toastW = 210;
    int toastH = 36;
    int toastX = (640 - toastW) / 2;
    int toastY = 378;

    rmDrawRoundedRect(toastX - 1, toastY - 1, toastW + 2, toastH + 2, 8, PS5C_COL_BORDER);
    rmDrawRoundedRect(toastX, toastY, toastW, toastH, 8, PS5C_COL_PANEL_ALT);
    fntRenderString(font, toastX + toastW / 2, toastY + toastH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, msg, PS5C_COL_WHITE);
}

void ps5ClassicDrawCoverCard(GSTEXTURE *tex, int x, int y, int w, int h, int focused,
                             u8 cR, u8 cG, u8 cB, const char *initials, int boldFont)
{
    int radius = 12;

    if (focused) {
        /* Signature PS5 crisp white rounded focus ring */
        rmDrawRoundedRectWide(x - 3, y - 3, w + 6, h + 6, radius + 2, PS5C_COL_WHITE);
        rmDrawRoundedRectWide(x - 1, y - 1, w + 2, h + 2, radius + 1, PS5C_COL_BG);
    }

    if (tex != NULL && tex->Mem != NULL && tex->Width > 0 && tex->Height > 0) {
        rmDrawRoundedRectWide(x, y, w, h, radius, PS5C_COL_BG);
        rmDrawRoundedSquareThumbnailWide(tex, x, y, w, h, radius);
    } else {
        int cardAlpha = focused ? 0x74 : 0x36;
        rmDrawRoundedRectWide(x, y, w, h, radius, GS_SETREG_RGBA(cR, cG, cB, cardAlpha));
        if (initials != NULL && initials[0] != '\0') {
            fntRenderString(boldFont, x + w / 2, y + h / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, initials,
                            focused ? PS5C_COL_WHITE : PS5C_COL_MUTED);
        }
    }
}

void ps5ClassicDrawTitlePlate(int x, int y, int maxW, const char *title, const char *subtitle,
                              int titleFont, int subFont)
{
    char fittedTitle[96];
    char fittedSub[64];

    if (title == NULL)
        return;

    strncpy(fittedTitle, title, sizeof(fittedTitle) - 1);
    fittedTitle[sizeof(fittedTitle) - 1] = '\0';
    fntFitString(titleFont, fittedTitle, maxW);
    fntRenderString(titleFont, x, y + 12, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, fittedTitle, PS5C_COL_WHITE);

    if (subtitle != NULL && subtitle[0] != '\0') {
        strncpy(fittedSub, subtitle, sizeof(fittedSub) - 1);
        fittedSub[sizeof(fittedSub) - 1] = '\0';
        fntFitString(subFont, fittedSub, maxW);
        fntRenderString(subFont, x, y + 40, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, fittedSub, PS5C_COL_MUTED);
    }
}

void ps5ClassicDrawQuickCard(int x, int y, int w, int h, const char *heading, const char *summary,
                             const char *btnText, int focused, int semiFont, int regFont)
{
    u64 cardCol = focused ? PS5C_COL_CARD_FOCUS : PS5C_COL_CARD_IDLE;
    u64 headCol = focused ? PS5C_COL_BLACK : PS5C_COL_WHITE;
    u64 subCol = focused ? PS5C_COL_BLACK : PS5C_COL_MUTED;
    u64 btnCol = focused ? PS5C_COL_BLACK : PS5C_COL_PILL_IDLE;
    int btnW = rmUnScaleX(fntCalcDimensions(semiFont, btnText)) + 26;
    int btnH = 26;
    int bx = x + 16;
    int by = y + 66;

    if (btnW < 84)
        btnW = 84;

    rmDrawRoundedRect(x, y, w, h, 7, cardCol);
    fntRenderString(semiFont, x + 16, y + 18, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, heading, headCol);
    fntRenderString(regFont, x + 16, y + 38, ALIGN_LEFT, 0, 0, summary, subCol);
    rmDrawRoundedRect(bx, by, btnW, btnH, 5, btnCol);
    fntRenderString(semiFont, bx + btnW / 2, by + btnH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, btnText, PS5C_COL_WHITE);
}

void ps5ClassicDrawProgressBar(int x, int y, int w, int h, int percent)
{
    int fillW;

    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    fillW = (w * percent) / 100;

    rmDrawRoundedRect(x, y, w, h, 4, PS5C_COL_PILL_IDLE);
    if (fillW > 0) {
        if (fillW < 8)
            fillW = 8;
        if (fillW > w)
            fillW = w;
        rmDrawRoundedRect(x, y, fillW, h, 4, PS5C_COL_WHITE);
    }
}
