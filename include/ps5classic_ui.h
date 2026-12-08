#ifndef __PS5CLASSIC_UI_H
#define __PS5CLASSIC_UI_H

#include "include/opl.h"
#include "include/renderman.h"

/* Classic (PS5) palette (PS2 GS RGBA: 0x80 = full opacity) */
#define PS5C_COL_BG          GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x80)
#define PS5C_COL_CARD_IDLE   GS_SETREG_RGBA(0x1C, 0x1C, 0x1C, 0x80)
#define PS5C_COL_CARD_FOCUS  GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80)
#define PS5C_COL_PANEL       GS_SETREG_RGBA(0x14, 0x14, 0x16, 0x7E)
#define PS5C_COL_PANEL_ALT   GS_SETREG_RGBA(0x1E, 0x1E, 0x22, 0x7E)
#define PS5C_COL_BORDER      GS_SETREG_RGBA(0x46, 0x46, 0x4C, 0x60)
#define PS5C_COL_HAIRLINE    GS_SETREG_RGBA(0x38, 0x38, 0x38, 0x48)
#define PS5C_COL_WHITE       GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80)
#define PS5C_COL_BLACK       GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x80)
#define PS5C_COL_MUTED       GS_SETREG_RGBA(0x8A, 0x8A, 0x90, 0x72)
#define PS5C_COL_DIM_TEXT    GS_SETREG_RGBA(0x58, 0x58, 0x58, 0x56)
#define PS5C_COL_DISABLED    GS_SETREG_RGBA(0x56, 0x56, 0x5C, 0x50)
#define PS5C_COL_PILL_IDLE   GS_SETREG_RGBA(0x2E, 0x2E, 0x32, 0x80)

void ps5ClassicDrawBackdrop(int variant);
void ps5ClassicDrawPanel(int x, int y, int w, int h, int charcoalFill);
void ps5ClassicDrawFocusPointer(int x, int y);
void ps5ClassicDrawRowBar(int x, int y, int w, int h, int focused);
int ps5ClassicDrawHeading(int font, int x, int y, const char *text, int maxWidth);
void ps5ClassicDrawToggleValue(int font, int rightX, int y, const char *value, int focused);
void ps5ClassicDrawTopBar(int activeTab, const char *deviceLabel, int badgeNum, int badgeTotal,
                          int boldFont, int semiFont, int smallFont);
void ps5ClassicDrawFooterStrip(int footerTop);
int ps5ClassicDrawHintBadge(int iconId, const char *label, int font, int x, int y, int enabled);
int ps5ClassicDrawRightHintBadge(int iconId, const char *label, int font, int rightX, int y, int enabled);
void ps5ClassicDrawChoiceButton(int font, int cx, int cy, const char *label, int focused);
void ps5ClassicDrawToast(const char *msg, int font);
void ps5ClassicDrawCoverCard(GSTEXTURE *tex, int x, int y, int w, int h, int focused,
                             u8 cR, u8 cG, u8 cB, const char *initials, int boldFont);
void ps5ClassicDrawTitlePlate(int x, int y, int maxW, const char *title, const char *subtitle,
                              int titleFont, int subFont);
void ps5ClassicDrawQuickCard(int x, int y, int w, int h, const char *heading, const char *summary,
                             const char *btnText, int focused, int semiFont, int regFont);
void ps5ClassicDrawProgressBar(int x, int y, int w, int h, int percent);

#endif
