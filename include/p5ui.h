#ifndef __P5UI_H
#define __P5UI_H

#include "include/opl.h"
#include "include/renderman.h"

/* Persona 5 palette (PS2 GS RGBA: 0x80 = full opacity) */
#define P5_COL_RED       GS_SETREG_RGBA(0xE6, 0x00, 0x12, 0x80)
#define P5_COL_CRIMSON   GS_SETREG_RGBA(0xB4, 0x00, 0x10, 0x80)
#define P5_COL_DARK_RED  GS_SETREG_RGBA(0x64, 0x00, 0x09, 0x80)
#define P5_COL_DEEP_BG   GS_SETREG_RGBA(0x16, 0x02, 0x04, 0x80)
#define P5_COL_BLACK     GS_SETREG_RGBA(0x0A, 0x0A, 0x0A, 0x80)
#define P5_COL_CHARCOAL  GS_SETREG_RGBA(0x1C, 0x1C, 0x1C, 0x80)
#define P5_COL_WHITE     GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80)
#define P5_COL_CYAN      GS_SETREG_RGBA(0x18, 0xD8, 0xFF, 0x80)
#define P5_COL_MUTED     GS_SETREG_RGBA(0xA4, 0xA4, 0xA4, 0x76)
#define P5_COL_DISABLED  GS_SETREG_RGBA(0x70, 0x70, 0x70, 0x58)
#define P5_COL_DIM       GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x58)
#define P5_COL_GREEN     GS_SETREG_RGBA(0x28, 0xE8, 0x88, 0x80)
#define P5_COL_GOLD      GS_SETREG_RGBA(0xFF, 0xD4, 0x26, 0x80)
#define P5_COL_PINK      GS_SETREG_RGBA(0xFF, 0x38, 0x84, 0x80)
#define P5_COL_ROW_IDLE  GS_SETREG_RGBA(0x0E, 0x0E, 0x0E, 0x76)
#define P5_COL_ROW_ALT   GS_SETREG_RGBA(0x16, 0x04, 0x06, 0x58)

enum {
    P5_BG_GAMES = 0,
    P5_BG_SETTINGS,
    P5_BG_APPS,
    P5_BG_OPTIONS,
    P5_BG_BOOT,
};

enum {
    P5_SCR_GAMES = 0,
    P5_SCR_APPS,
    P5_SCR_SETTINGS,
    P5_SCR_UDPFS,
    P5_SCR_BT,
    P5_SCR_REMAP,
    P5_SCR_CTRL_LOG,
    P5_SCR_FMCB,
    P5_SCR_GAME_OPTS,
    P5_SCR_SKIN_SWAP,
};

#define P5_TRANS_DURATION_FRAMES 18

/* Active skin helper */
int p5SkinIsPersona5(void);
const char *p5SkinName(int skin);

/* Persona 5 animated screen/tab transitions */
void p5TransitionTrigger(int fromScreen, int toScreen, int direction);
void p5TransitionReset(void);
void p5TransitionTick(void);
int p5TransitionIsActive(void);
float p5TransitionProgress(void);
int p5TransitionDirection(void);
int p5TransitionContentOffsetX(int rowIndex);
int p5TransitionContentOffsetY(int rowIndex);
int p5TransitionTabPopPx(void);
void p5TransitionDrawSlash(float progress, int direction, unsigned int frame);
void p5TransitionDrawOverlay(unsigned int frame);

/* Core geometric primitives (auto-dispatch to Classic PS5 skin when Persona 5 skin is off) */
void p5DrawStar(float cx, float cy, float outerR, float innerR, float angleRad, u64 color);
void p5DrawBackdrop(int variant, unsigned int frame);
void p5DrawJaggedPanel(int x, int y, int w, int h, int charcoalFill);
void p5DrawSlantedBar(int x, int y, int w, int h, int focused, int hasArrow, unsigned int frame);
void p5DrawFocusCursor(int x, int y, unsigned int frame);

/* Typography & badges */
int p5DrawRansomText(int font, int x, int y, const char *text, int focused, int maxWidth);
void p5DrawToggleBox(int font, int rightX, int y, const char *value, int focused);
void p5DrawTopBar(int activeTab, const char *deviceLabel, int badgeNum, int badgeTotal,
                  int boldFont, int semiFont, int smallFont, unsigned int frame);
void p5DrawFooterStrip(int footerTop);
int p5DrawHintBadge(int iconId, const char *label, int font, int x, int y, int enabled);
int p5DrawRightHintBadge(int iconId, const char *label, int font, int rightX, int y, int enabled);
void p5DrawChoiceButton(int font, int cx, int cy, const char *label, int focused);
void p5DrawToast(const char *msg, int font, unsigned int frame);

/* Cards & headers */
void p5DrawCoverCard(GSTEXTURE *tex, int x, int y, int w, int h, int focused,
                     u8 cR, u8 cG, u8 cB, const char *initials, int boldFont, unsigned int frame);
void p5DrawTitlePlate(int x, int y, int maxW, const char *title, const char *subtitle,
                      int titleFont, int subFont);
void p5DrawQuickCard(int x, int y, int w, int h, const char *heading, const char *summary,
                     const char *btnText, int focused, int semiFont, int regFont, unsigned int frame);
void p5DrawProgressBar(int x, int y, int w, int h, int percent);

#endif
