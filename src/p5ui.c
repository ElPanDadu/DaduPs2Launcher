#include "include/p5ui.h"
#include "include/ps5classic_ui.h"
#include "include/fntsys.h"
#include "include/themes.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define P5_PI 3.14159265f

typedef struct {
    int active;
    int fromScreen;
    int toScreen;
    int direction;
    int elapsedFrames;
    int durationFrames;
} p5_transition_state_t;

static p5_transition_state_t gP5Trans = {0, 0, 0, 1, 0, P5_TRANS_DURATION_FRAMES};

int p5SkinIsPersona5(void)
{
    return gPS5UiSkin == PS5_SKIN_PERSONA5;
}

const char *p5SkinName(int skin)
{
    return (skin == PS5_SKIN_PERSONA5) ? "Persona 5" : "Classic (PS5)";
}

void p5TransitionReset(void)
{
    gP5Trans.active = 0;
    gP5Trans.elapsedFrames = 0;
    gP5Trans.durationFrames = P5_TRANS_DURATION_FRAMES;
}

void p5TransitionTrigger(int fromScreen, int toScreen, int direction)
{
    if (!p5SkinIsPersona5()) {
        p5TransitionReset();
        return;
    }

    gP5Trans.active = 1;
    gP5Trans.fromScreen = fromScreen;
    gP5Trans.toScreen = toScreen;
    gP5Trans.direction = (direction < 0) ? -1 : 1;
    gP5Trans.elapsedFrames = 0;
    gP5Trans.durationFrames = P5_TRANS_DURATION_FRAMES;
}

void p5TransitionTick(void)
{
    if (!gP5Trans.active)
        return;

    if (!p5SkinIsPersona5()) {
        p5TransitionReset();
        return;
    }

    gP5Trans.elapsedFrames++;
    if (gP5Trans.elapsedFrames >= gP5Trans.durationFrames) {
        gP5Trans.active = 0;
        gP5Trans.elapsedFrames = gP5Trans.durationFrames;
    }
}

int p5TransitionIsActive(void)
{
    return gP5Trans.active && p5SkinIsPersona5();
}

float p5TransitionProgress(void)
{
    if (!gP5Trans.active || gP5Trans.durationFrames <= 0)
        return 1.0f;

    float t = (float)gP5Trans.elapsedFrames / (float)gP5Trans.durationFrames;
    if (t < 0.0f)
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    return t;
}

int p5TransitionDirection(void)
{
    return gP5Trans.direction < 0 ? -1 : 1;
}

static float p5EaseOutCubic(float u)
{
    float inv;
    if (u <= 0.0f)
        return 0.0f;
    if (u >= 1.0f)
        return 1.0f;
    inv = 1.0f - u;
    return 1.0f - (inv * inv * inv);
}

int p5TransitionContentOffsetX(int rowIndex)
{
    float t, delay, u, rem, mag;

    if (!p5TransitionIsActive())
        return 0;

    if (rowIndex < 0)
        rowIndex = 0;
    if (rowIndex > 10)
        rowIndex = 10;

    t = p5TransitionProgress();
    delay = (float)rowIndex * 0.042f;
    if (delay > 0.34f)
        delay = 0.34f;

    u = (t - delay) / (1.0f - delay);
    rem = 1.0f - p5EaseOutCubic(u);
    mag = 104.0f + (float)rowIndex * 14.0f;
    return (int)((float)gP5Trans.direction * rem * mag);
}

int p5TransitionContentOffsetY(int rowIndex)
{
    float t, delay, u, rem, sign;

    if (!p5TransitionIsActive())
        return 0;

    if (rowIndex < 0)
        rowIndex = 0;
    if (rowIndex > 10)
        rowIndex = 10;

    t = p5TransitionProgress();
    delay = (float)rowIndex * 0.042f;
    if (delay > 0.34f)
        delay = 0.34f;

    u = (t - delay) / (1.0f - delay);
    rem = 1.0f - p5EaseOutCubic(u);
    sign = (rowIndex & 1) ? 1.0f : -0.6f;
    return (int)(rem * 18.0f * sign);
}

int p5TransitionTabPopPx(void)
{
    float t, u;

    if (!p5TransitionIsActive())
        return 0;

    t = p5TransitionProgress();
    if (t >= 0.55f)
        return 0;

    u = t / 0.55f;
    return (int)((1.0f - p5EaseOutCubic(u)) * 7.0f);
}

void p5DrawStar(float cx, float cy, float outerR, float innerR, float angleRad, u64 color)
{
    float px[10];
    float py[10];
    int i;

    if (outerR <= 0.5f)
        return;

    for (i = 0; i < 10; i++) {
        float r = (i & 1) ? innerR : outerR;
        float a = angleRad - (P5_PI * 0.5f) + ((float)i * (P5_PI / 5.0f));
        px[i] = cx + cosf(a) * r;
        py[i] = cy + sinf(a) * r;
    }

    for (i = 0; i < 10; i++) {
        int next = (i + 1) % 10;
        rmDrawTriangleColor(cx, cy, px[i], py[i], px[next], py[next], color);
    }
}

static void p5DrawConcentricStarburst(float cx, float cy, float baseR, float angle)
{
    p5DrawStar(cx, cy, baseR, baseR * 0.44f, angle, P5_COL_BLACK);
    p5DrawStar(cx, cy, baseR * 0.80f, baseR * 0.35f, angle + 0.08f, P5_COL_WHITE);
    p5DrawStar(cx, cy, baseR * 0.62f, baseR * 0.27f, angle + 0.16f, P5_COL_RED);
    p5DrawStar(cx, cy, baseR * 0.42f, baseR * 0.18f, angle + 0.24f, P5_COL_BLACK);
    p5DrawStar(cx, cy, baseR * 0.24f, baseR * 0.10f, angle + 0.32f, P5_COL_WHITE);
}

void p5TransitionDrawSlash(float progress, int direction, unsigned int frame)
{
    const float splitT = 0.36f;
    float spin = (float)(frame % 3600) * 0.18f + progress * 2.4f;
    int forward = (direction >= 0);

    if (progress <= 0.0f || progress >= 1.0f)
        return;

    if (progress < splitT) {
        /* Phase 1: High-velocity diagonal ink + crimson + white cut-paper slash sweep */
        float u = progress / splitT;
        float e = 1.0f - (1.0f - u) * (1.0f - u);

        if (forward) {
            float lead = -110.0f + e * 960.0f;
            float skew = 160.0f;

            /* Trailing jet-black sheet covering swept screen */
            rmDrawQuadColor(-240.0f, 0.0f, lead - 88.0f, 0.0f,
                            -240.0f - skew, 480.0f, lead - 88.0f - skew, 480.0f,
                            P5_COL_BLACK);
            /* Scarlet crimson power blade */
            rmDrawQuadColor(lead - 92.0f, 0.0f, lead - 22.0f, 0.0f,
                            lead - 92.0f - skew, 480.0f, lead - 22.0f - skew, 480.0f,
                            P5_COL_RED);
            /* Crisp white cut-paper edge */
            rmDrawQuadColor(lead - 22.0f, 0.0f, lead, 0.0f,
                            lead - 22.0f - skew, 480.0f, lead - skew, 480.0f,
                            P5_COL_WHITE);
            /* Electric cyan speed glint at blade tip */
            rmDrawQuadColor(lead, 0.0f, lead + 18.0f, 0.0f,
                            lead - skew, 480.0f, lead + 18.0f - skew, 480.0f,
                            P5_COL_CYAN);
        } else {
            float lead = 750.0f - e * 960.0f;
            float skew = 160.0f;

            /* Trailing jet-black sheet from right */
            rmDrawQuadColor(lead + 88.0f, 0.0f, 980.0f, 0.0f,
                            lead + 88.0f + skew, 480.0f, 980.0f + skew, 480.0f,
                            P5_COL_BLACK);
            /* Scarlet crimson blade */
            rmDrawQuadColor(lead + 22.0f, 0.0f, lead + 92.0f, 0.0f,
                            lead + 22.0f + skew, 480.0f, lead + 92.0f + skew, 480.0f,
                            P5_COL_RED);
            /* White cut-paper edge */
            rmDrawQuadColor(lead, 0.0f, lead + 22.0f, 0.0f,
                            lead + skew, 480.0f, lead + 22.0f + skew, 480.0f,
                            P5_COL_WHITE);
            /* Electric cyan glint */
            rmDrawQuadColor(lead - 18.0f, 0.0f, lead, 0.0f,
                            lead - 18.0f + skew, 480.0f, lead + skew, 480.0f,
                            P5_COL_CYAN);
        }

        if (u > 0.30f) {
            float su = (u - 0.30f) / 0.70f;
            float starR = 26.0f + su * 102.0f;
            float cx = forward ? (260.0f + su * 90.0f) : (380.0f - su * 90.0f);
            p5DrawConcentricStarburst(cx, 232.0f, starR, spin);
        }
    } else {
        /* Phase 2: Diagonal jaws tear apart exposing the new menu underneath */
        float u = (progress - splitT) / (1.0f - splitT);
        float e = p5EaseOutCubic(u);
        float dx = e * 490.0f;
        float dy = e * 350.0f;
        float starR = 124.0f * (1.0f - e);

        if (forward) {
            /* Upper-left ink/crimson/white jaw retracting toward top-left */
            rmDrawQuadColor(-120.0f - dx, -120.0f - dy, 740.0f - dx, -120.0f - dy,
                            -120.0f - dx, 360.0f - dy, 740.0f - dx, 120.0f - dy,
                            P5_COL_BLACK);
            rmDrawQuadColor(-120.0f - dx, 344.0f - dy, 740.0f - dx, 104.0f - dy,
                            -120.0f - dx, 364.0f - dy, 740.0f - dx, 124.0f - dy,
                            P5_COL_RED);
            rmDrawQuadColor(-120.0f - dx, 362.0f - dy, 740.0f - dx, 122.0f - dy,
                            -120.0f - dx, 374.0f - dy, 740.0f - dx, 134.0f - dy,
                            P5_COL_WHITE);

            /* Lower-right crimson/ink/white jaw retracting toward bottom-right */
            rmDrawQuadColor(-120.0f + dx, 360.0f + dy, 740.0f + dx, 120.0f + dy,
                            -120.0f + dx, 620.0f + dy, 740.0f + dx, 620.0f + dy,
                            P5_COL_CRIMSON);
            rmDrawQuadColor(-120.0f + dx, 360.0f + dy, 740.0f + dx, 120.0f + dy,
                            -120.0f + dx, 382.0f + dy, 740.0f + dx, 142.0f + dy,
                            P5_COL_BLACK);
            rmDrawQuadColor(-120.0f + dx, 352.0f + dy, 740.0f + dx, 112.0f + dy,
                            -120.0f + dx, 362.0f + dy, 740.0f + dx, 122.0f + dy,
                            P5_COL_WHITE);

            /* Speed-slash cyan accent shard racing out */
            if (u < 0.72f) {
                float sx = 120.0f + e * 560.0f;
                rmDrawTriangleColor(sx, 260.0f - e * 140.0f,
                                    sx + 135.0f, 214.0f - e * 140.0f,
                                    sx + 28.0f, 274.0f - e * 140.0f,
                                    P5_COL_CYAN);
            }
        } else {
            /* Mirrored diagonal jaws for backward navigation (top-right / bottom-left) */
            rmDrawQuadColor(-120.0f + dx, -120.0f - dy, 740.0f + dx, -120.0f - dy,
                            -120.0f + dx, 120.0f - dy, 740.0f + dx, 360.0f - dy,
                            P5_COL_BLACK);
            rmDrawQuadColor(-120.0f + dx, 104.0f - dy, 740.0f + dx, 344.0f - dy,
                            -120.0f + dx, 124.0f - dy, 740.0f + dx, 364.0f - dy,
                            P5_COL_RED);
            rmDrawQuadColor(-120.0f + dx, 122.0f - dy, 740.0f + dx, 362.0f - dy,
                            -120.0f + dx, 134.0f - dy, 740.0f + dx, 374.0f - dy,
                            P5_COL_WHITE);

            rmDrawQuadColor(-120.0f - dx, 120.0f + dy, 740.0f - dx, 360.0f + dy,
                            -120.0f - dx, 620.0f + dy, 740.0f - dx, 620.0f + dy,
                            P5_COL_CRIMSON);
            rmDrawQuadColor(-120.0f - dx, 120.0f + dy, 740.0f - dx, 360.0f + dy,
                            -120.0f - dx, 142.0f + dy, 740.0f - dx, 382.0f + dy,
                            P5_COL_BLACK);
            rmDrawQuadColor(-120.0f - dx, 112.0f + dy, 740.0f - dx, 352.0f + dy,
                            -120.0f - dx, 122.0f + dy, 740.0f - dx, 362.0f + dy,
                            P5_COL_WHITE);

            if (u < 0.72f) {
                float sx = 520.0f - e * 560.0f;
                rmDrawTriangleColor(sx, 260.0f - e * 140.0f,
                                    sx - 135.0f, 214.0f - e * 140.0f,
                                    sx - 28.0f, 274.0f - e * 140.0f,
                                    P5_COL_CYAN);
            }
        }

        if (starR > 4.0f) {
            float cx = forward ? (350.0f + e * 110.0f) : (290.0f - e * 110.0f);
            p5DrawConcentricStarburst(cx, 232.0f - e * 24.0f, starR, spin);
        }
    }
}

void p5TransitionDrawOverlay(unsigned int frame)
{
    if (!p5TransitionIsActive())
        return;

    p5TransitionDrawSlash(p5TransitionProgress(), gP5Trans.direction, frame);
}

void p5DrawBackdrop(int variant, unsigned int frame)
{
    float slowAngle;

    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawBackdrop(variant);
        return;
    }

    slowAngle = (float)(frame % 3600) * 0.0035f;

    /* Base rich Persona 5 crimson canvas */
    rmDrawRectPrecise(0, 0, 640, 480, (variant == P5_BG_APPS) ? P5_COL_DARK_RED : P5_COL_CRIMSON);

    if (variant == P5_BG_GAMES) {
        /* Sweeping diagonal dark slash across center-bottom (Equipping / Pause vibe) */
        rmDrawQuadColor(0.0f, 250.0f, 640.0f, 128.0f, 0.0f, 480.0f, 640.0f, 480.0f, P5_COL_BLACK);
        /* Sharp crimson undercut wedge bottom-left */
        rmDrawTriangleColor(0.0f, 345.0f, 360.0f, 480.0f, 0.0f, 480.0f, P5_COL_DARK_RED);
        /* High-contrast diagonal paper slash stripe */
        rmDrawQuadColor(0.0f, 245.0f, 640.0f, 122.0f, 0.0f, 254.0f, 640.0f, 132.0f, P5_COL_WHITE);
        rmDrawQuadColor(0.0f, 255.0f, 640.0f, 133.0f, 0.0f, 261.0f, 640.0f, 140.0f, P5_COL_RED);
        /* Secondary top-left ink wedge */
        rmDrawTriangleColor(0.0f, 0.0f, 285.0f, 0.0f, 0.0f, 92.0f, P5_COL_BLACK);
        /* Concentric 5-point starbursts on right margin (Player Menus motif) */
        p5DrawConcentricStarburst(548.0f, 152.0f, 96.0f, slowAngle);
        p5DrawStar(452.0f, 76.0f, 22.0f, 9.5f, -slowAngle * 1.4f, P5_COL_BLACK);
        p5DrawStar(452.0f, 76.0f, 14.0f, 6.0f, -slowAngle * 1.4f, P5_COL_WHITE);
    } else if (variant == P5_BG_SETTINGS) {
        /* Settings: Menu / Options crimson-and-star split */
        rmDrawQuadColor(0.0f, 0.0f, 640.0f, 0.0f, 0.0f, 480.0f, 640.0f, 480.0f, P5_COL_CRIMSON);
        rmDrawQuadColor(0.0f, 48.0f, 640.0f, 0.0f, 0.0f, 480.0f, 640.0f, 430.0f, P5_COL_DARK_RED);
        p5DrawConcentricStarburst(578.0f, 114.0f, 112.0f, slowAngle);
        p5DrawConcentricStarburst(52.0f, 396.0f, 88.0f, -slowAngle * 0.8f);
        /* Diagonal graphic ribbons kept low so settings rows stay razor-legible */
        rmDrawQuadColor(0.0f, 434.0f, 640.0f, 378.0f, 0.0f, 444.0f, 640.0f, 388.0f, P5_COL_WHITE);
        rmDrawQuadColor(0.0f, 444.0f, 640.0f, 388.0f, 0.0f, 480.0f, 640.0f, 480.0f, P5_COL_BLACK);
    } else if (variant == P5_BG_APPS) {
        /* Inventory: Browse / Load-Save asymmetric split */
        rmDrawQuadColor(210.0f, 0.0f, 640.0f, 0.0f, 118.0f, 480.0f, 640.0f, 480.0f, P5_COL_BLACK);
        rmDrawQuadColor(202.0f, 0.0f, 214.0f, 0.0f, 110.0f, 480.0f, 122.0f, 480.0f, P5_COL_WHITE);
        rmDrawQuadColor(194.0f, 0.0f, 202.0f, 0.0f, 102.0f, 480.0f, 110.0f, 480.0f, P5_COL_RED);
        p5DrawConcentricStarburst(556.0f, 356.0f, 94.0f, slowAngle);
    } else if (variant == P5_BG_OPTIONS) {
        /* Pause / Equipping: Selection diagonal slash with central star */
        rmDrawQuadColor(0.0f, 0.0f, 420.0f, 0.0f, 0.0f, 480.0f, 270.0f, 480.0f, P5_COL_BLACK);
        rmDrawQuadColor(416.0f, 0.0f, 430.0f, 0.0f, 266.0f, 480.0f, 280.0f, 480.0f, P5_COL_WHITE);
        p5DrawConcentricStarburst(535.0f, 240.0f, 124.0f, slowAngle);
        rmDrawQuadColor(0.0f, 420.0f, 640.0f, 380.0f, 0.0f, 480.0f, 640.0f, 480.0f, P5_COL_BLACK);
    } else {
        /* Boot splash */
        rmDrawQuadColor(0.0f, 0.0f, 380.0f, 0.0f, 0.0f, 480.0f, 230.0f, 480.0f, P5_COL_BLACK);
        rmDrawQuadColor(376.0f, 0.0f, 392.0f, 0.0f, 226.0f, 480.0f, 242.0f, 480.0f, P5_COL_WHITE);
        p5DrawConcentricStarburst(516.0f, 128.0f, 104.0f, slowAngle);
        p5DrawConcentricStarburst(116.0f, 376.0f, 82.0f, -slowAngle);
    }
}

void p5DrawJaggedPanel(int x, int y, int w, int h, int charcoalFill)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawPanel(x, y, w, h, charcoalFill);
        return;
    }

    float fx = (float)x;
    float fy = (float)y;
    float fw = (float)w;
    float fh = (float)h;
    u64 fillCol = charcoalFill ? P5_COL_CHARCOAL : P5_COL_BLACK;

    /* 1. Offset scarlet red comic shadow + sharp corner spikes */
    rmDrawQuadColor(fx + 5.0f, fy + 4.0f,
                    fx + fw + 10.0f, fy + 8.0f,
                    fx + 9.0f, fy + fh + 9.0f,
                    fx + fw + 6.0f, fy + fh + 5.0f,
                    P5_COL_RED);
    rmDrawTriangleColor(fx + fw - 14.0f, fy - 4.0f,
                        fx + fw + 14.0f, fy - 11.0f,
                        fx + fw + 5.0f, fy + 18.0f,
                        P5_COL_RED);
    rmDrawTriangleColor(fx - 12.0f, fy + fh + 8.0f,
                        fx + 20.0f, fy + fh + 4.0f,
                        fx - 4.0f, fy + fh - 16.0f,
                        P5_COL_RED);

    /* 2. Thick slightly-skewed white cut-paper frame */
    rmDrawQuadColor(fx - 6.0f, fy - 5.0f,
                    fx + fw + 5.0f, fy - 3.0f,
                    fx - 3.0f, fy + fh + 4.0f,
                    fx + fw + 6.0f, fy + fh + 5.0f,
                    P5_COL_WHITE);

    /* 3. Inner dark panel */
    rmDrawQuadColor(fx - 1.0f, fy - 1.0f,
                    fx + fw, fy + 1.0f,
                    fx + 1.0f, fy + fh,
                    fx + fw + 1.0f, fy + fh - 1.0f,
                    fillCol);
}

void p5DrawFocusCursor(int x, int y, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawFocusPointer(x, y);
        return;
    }

    float angle = (float)(frame % 3600) * 0.08f;
    p5DrawStar((float)x + 1.5f, (float)y + 1.5f, 10.5f, 4.6f, angle, P5_COL_BLACK);
    p5DrawStar((float)x, (float)y, 9.2f, 4.0f, angle, P5_COL_WHITE);
    p5DrawStar((float)x, (float)y, 5.2f, 2.3f, angle, P5_COL_CYAN);
}

void p5DrawSlantedBar(int x, int y, int w, int h, int focused, int hasArrow, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawRowBar(x, y, w, h, focused);
        return;
    }

    float fx = (float)x;
    float fy = (float)y;
    float fw = (float)w;
    float fh = (float)h;
    float skew = 10.0f;

    if (focused) {
        /* Cyan electric left/top flash peeking from behind the active bar */
        rmDrawQuadColor(fx - 9.0f, fy - 4.0f,
                        fx + fw * 0.42f, fy - 5.0f,
                        fx - skew - 7.0f, fy + fh + 1.0f,
                        fx + fw * 0.36f, fy + fh - 2.0f,
                        P5_COL_CYAN);

        /* Crisp black drop shadow */
        rmDrawQuadColor(fx + 4.0f, fy + 3.0f,
                        fx + fw + 4.0f, fy + 1.0f,
                        fx - skew + 4.0f, fy + fh + 4.0f,
                        fx + fw - skew + 4.0f, fy + fh + 3.0f,
                        P5_COL_BLACK);

        /* Vivid Persona 5 scarlet red slanted ribbon */
        rmDrawQuadColor(fx, fy - 1.0f,
                        fx + fw, fy - 3.0f,
                        fx - skew, fy + fh + 1.0f,
                        fx + fw - skew, fy + fh - 1.0f,
                        P5_COL_RED);

        /* Razor-sharp needle tip on right edge (Inventory: Browse style) */
        if (hasArrow) {
            rmDrawTriangleColor(fx + fw - 1.0f, fy - 3.0f,
                                fx + fw + 16.0f, fy + fh * 0.45f,
                                fx + fw - skew - 1.0f, fy + fh - 1.0f,
                                P5_COL_RED);
        }

        /* Crisp white top hairline accent */
        rmDrawQuadColor(fx, fy - 2.0f,
                        fx + fw, fy - 4.0f,
                        fx - 1.0f, fy,
                        fx + fw - 1.0f, fy - 2.0f,
                        P5_COL_WHITE);

        p5DrawFocusCursor(x - 14, y + h / 2, frame);
    } else {
        /* Subtle dark slanted strip for clean row rhythm */
        rmDrawQuadColor(fx + 2.0f, fy + 1.0f,
                        fx + fw - 2.0f, fy,
                        fx - skew + 4.0f, fy + fh - 1.0f,
                        fx + fw - skew, fy + fh - 2.0f,
                        P5_COL_ROW_IDLE);
        /* Tiny crimson notch on left spine */
        rmDrawQuadColor(fx + 2.0f, fy + 2.0f,
                        fx + 6.0f, fy + 2.0f,
                        fx - skew + 4.0f, fy + fh - 2.0f,
                        fx - skew + 8.0f, fy + fh - 2.0f,
                        P5_COL_DARK_RED);
    }
}

int p5DrawRansomText(int font, int x, int y, const char *text, int focused, int maxWidth)
{
    if (!p5SkinIsPersona5())
        return ps5ClassicDrawHeading(font, x, y, text, maxWidth);

    int penX = x;
    int idx = 0;
    int totalW = 0;
    const char *p;

    if (text == NULL || text[0] == '\0')
        return x;

    /* Pre-measure approximate width for the focus polygon splash */
    for (p = text; *p; p++) {
        char ch[2] = { *p, '\0' };
        int cw;
        if (*p == ' ') {
            totalW += 7;
            continue;
        }
        cw = rmUnScaleX(fntCalcDimensions(font, ch)) + 5;
        if (maxWidth > 0 && totalW + cw > maxWidth)
            break;
        totalW += cw + 1;
    }

    if (focused && totalW > 0) {
        /* Signature two-tone Cyan + Crimson jagged splash behind active ransom text */
        rmDrawQuadColor((float)(x - 8), (float)(y - 6),
                        (float)(x + totalW + 10), (float)(y - 9),
                        (float)(x - 12), (float)(y + 22),
                        (float)(x + totalW + 6), (float)(y + 19),
                        P5_COL_CYAN);
        rmDrawQuadColor((float)(x - 4), (float)(y - 3),
                        (float)(x + totalW + 12), (float)(y - 6),
                        (float)(x - 8), (float)(y + 24),
                        (float)(x + totalW + 10), (float)(y + 22),
                        P5_COL_RED);
    }

    for (p = text; *p; p++) {
        char ch[2];
        int cw, boxW, boxH;
        int dy, tilt;
        int invert;
        u64 boxCol, glyphCol;

        if (*p == ' ') {
            penX += 7;
            continue;
        }

        ch[0] = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
        ch[1] = '\0';
        cw = rmUnScaleX(fntCalcDimensions(font, ch));
        if (cw < 7)
            cw = 7;
        boxW = cw + 5;
        boxH = focused ? 22 : 19;

        if (maxWidth > 0 && (penX - x) + boxW > maxWidth)
            break;

        dy = ((idx % 3) == 0) ? -2 : (((idx % 3) == 1) ? 1 : -1);
        tilt = (idx & 1) ? 2 : -2;
        invert = (idx & 1) ? 1 : 0;

        if (idx == 0 && focused) {
            /* Signature leading scarlet-red letter on white cutout (like SKILL / TuToRiaL) */
            boxCol = P5_COL_WHITE;
            glyphCol = P5_COL_RED;
        } else if (invert) {
            boxCol = focused ? P5_COL_WHITE : GS_SETREG_RGBA(0xD8, 0xD8, 0xD8, 0x70);
            glyphCol = P5_COL_BLACK;
        } else {
            boxCol = P5_COL_BLACK;
            glyphCol = focused ? P5_COL_WHITE : GS_SETREG_RGBA(0xC8, 0xC8, 0xC8, 0x72);
        }

        /* Contrasting outer cut edge on black tiles so they read over dark areas */
        if (boxCol == P5_COL_BLACK) {
            rmDrawQuadColor((float)(penX - 1 + tilt), (float)(y + dy - 1),
                            (float)(penX + boxW + 1), (float)(y + dy - 1 - tilt / 2),
                            (float)(penX - 1), (float)(y + dy + boxH + 1),
                            (float)(penX + boxW + 1 - tilt), (float)(y + dy + boxH + 1),
                            focused ? P5_COL_WHITE : GS_SETREG_RGBA(0x60, 0x60, 0x60, 0x60));
        }

        rmDrawQuadColor((float)(penX + tilt), (float)(y + dy),
                        (float)(penX + boxW), (float)(y + dy - tilt / 2),
                        (float)penX, (float)(y + dy + boxH),
                        (float)(penX + boxW - tilt), (float)(y + dy + boxH),
                        boxCol);

        fntRenderString(font, penX + boxW / 2, y + dy + boxH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, ch, glyphCol);

        penX += boxW + 1;
        idx++;
    }

    return penX;
}

void p5DrawToggleBox(int font, int rightX, int y, const char *value, int focused)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawToggleValue(font, rightX, y, value, focused);
        return;
    }

    int textW;
    int boxW;
    int boxH = 24;
    int x0;
    int y0 = y - boxH / 2;
    float skew = 6.0f;

    if (value == NULL)
        return;

    textW = rmUnScaleX(fntCalcDimensions(font, value));
    boxW = textW + 22;
    if (boxW < 58)
        boxW = 58;
    x0 = rightX - boxW;

    if (focused) {
        /* Shadow + crisp inverted white cutout box with black text */
        rmDrawQuadColor((float)(x0 + 3), (float)(y0 + 3),
                        (float)(rightX + 3), (float)(y0 + 1),
                        (float)(x0 - skew + 3), (float)(y0 + boxH + 3),
                        (float)(rightX - skew + 3), (float)(y0 + boxH + 1),
                        P5_COL_BLACK);
        rmDrawQuadColor((float)x0, (float)y0,
                        (float)rightX, (float)(y0 - 2),
                        (float)(x0 - skew), (float)(y0 + boxH),
                        (float)(rightX - skew), (float)(y0 + boxH - 2),
                        P5_COL_WHITE);
        fntRenderString(font, x0 + boxW / 2 - 2, y - 1, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, value, P5_COL_BLACK);
    } else {
        /* Black slanted pill with thin white border */
        rmDrawQuadColor((float)(x0 - 1), (float)(y0 - 1),
                        (float)(rightX + 1), (float)(y0 - 2),
                        (float)(x0 - skew - 1), (float)(y0 + boxH + 1),
                        (float)(rightX - skew + 1), (float)(y0 + boxH),
                        GS_SETREG_RGBA(0x90, 0x90, 0x90, 0x68));
        rmDrawQuadColor((float)x0, (float)y0,
                        (float)rightX, (float)(y0 - 1),
                        (float)(x0 - skew), (float)(y0 + boxH),
                        (float)(rightX - skew), (float)(y0 + boxH - 1),
                        P5_COL_BLACK);
        fntRenderString(font, x0 + boxW / 2 - 2, y - 1, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, value, P5_COL_MUTED);
    }
}

void p5DrawTopBar(int activeTab, const char *deviceLabel, int badgeNum, int badgeTotal,
                  int boldFont, int semiFont, int smallFont, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawTopBar(activeTab, deviceLabel, badgeNum, badgeTotal, boldFont, semiFont, smallFont);
        return;
    }

    int x = 22;
    const char *tabNames[3] = { "GAMES", "APPS", "SETTINGS" };
    int tabIds[3] = { 0, 2, 1 };
    int tabPop = p5TransitionTabPopPx();
    int i;

    /* Angled top header ribbon */
    rmDrawQuadColor(0.0f, 0.0f, 640.0f, 0.0f, 0.0f, 52.0f, 640.0f, 44.0f, GS_SETREG_RGBA(0x08, 0x08, 0x08, 0x76));
    rmDrawQuadColor(0.0f, 52.0f, 640.0f, 44.0f, 0.0f, 55.0f, 640.0f, 47.0f, P5_COL_WHITE);
    rmDrawQuadColor(0.0f, 55.0f, 640.0f, 47.0f, 0.0f, 58.0f, 640.0f, 50.0f, P5_COL_RED);

    /* L1 shoulder badge */
    rmDrawQuadColor((float)x + 3.0f, 15.0f, (float)x + 27.0f, 13.0f, (float)x, 33.0f, (float)x + 24.0f, 31.0f, P5_COL_WHITE);
    rmDrawQuadColor((float)x + 4.0f, 16.0f, (float)x + 26.0f, 14.0f, (float)x + 1.0f, 32.0f, (float)x + 23.0f, 30.0f, P5_COL_BLACK);
    fntRenderString(smallFont, x + 13, 23, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "L1", P5_COL_WHITE);
    x += 34;

    /* Ransom-note tabs: GAMES / APPS / SETTINGS */
    for (i = 0; i < 3; i++) {
        int focused = (activeTab == tabIds[i]);
        int tabY = focused ? (13 - tabPop / 2) : 15;
        if (focused && tabPop > 0) {
            /* Dynamic Persona 5 electric burst pop behind newly focused tab */
            rmDrawQuadColor((float)(x - 10 - tabPop), (float)(tabY - 6 - tabPop / 2),
                            (float)(x + 96 + tabPop), (float)(tabY - 10 - tabPop / 2),
                            (float)(x - 14 - tabPop), (float)(tabY + 26 + tabPop / 2),
                            (float)(x + 90 + tabPop), (float)(tabY + 22 + tabPop / 2),
                            P5_COL_WHITE);
        }
        x = p5DrawRansomText(focused ? boldFont : semiFont, x, tabY, tabNames[i], focused, 0);
        x += 12;
    }

    /* R1 shoulder badge */
    rmDrawQuadColor((float)x + 3.0f, 15.0f, (float)x + 27.0f, 13.0f, (float)x, 33.0f, (float)x + 24.0f, 31.0f, P5_COL_WHITE);
    rmDrawQuadColor((float)x + 4.0f, 16.0f, (float)x + 26.0f, 14.0f, (float)x + 1.0f, 32.0f, (float)x + 23.0f, 30.0f, P5_COL_BLACK);
    fntRenderString(smallFont, x + 13, 23, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, "R1", P5_COL_WHITE);

    /* Top-right Objectives-style ribbon (device + index badge) */
    {
        char tag[48];
        if (deviceLabel != NULL && deviceLabel[0] != '\0' && badgeTotal > 0)
            snprintf(tag, sizeof(tag), "%s  %02d/%02d", deviceLabel, badgeNum, badgeTotal);
        else if (deviceLabel != NULL && deviceLabel[0] != '\0')
            snprintf(tag, sizeof(tag), "%s", deviceLabel);
        else if (activeTab == 1)
            snprintf(tag, sizeof(tag), "SYSTEM  03");
        else if (activeTab == 2)
            snprintf(tag, sizeof(tag), "APPS  02");
        else
            snprintf(tag, sizeof(tag), "PS2L  01");

        int tagW = rmUnScaleX(fntCalcDimensions(smallFont, tag)) + 26;
        if (tagW < 92)
            tagW = 92;
        int rx = 626;
        int lx = rx - tagW;

        rmDrawQuadColor((float)(lx - 4), 11.0f, (float)(rx + 2), 9.0f,
                        (float)(lx - 12), 34.0f, (float)(rx - 4), 32.0f,
                        P5_COL_RED);
        rmDrawQuadColor((float)lx, 12.0f, (float)rx, 10.0f,
                        (float)(lx - 7), 32.0f, (float)(rx - 6), 30.0f,
                        P5_COL_WHITE);
        rmDrawQuadColor((float)(lx + 2), 14.0f, (float)(rx - 2), 12.0f,
                        (float)(lx - 5), 30.0f, (float)(rx - 8), 28.0f,
                        P5_COL_BLACK);
        p5DrawStar((float)(lx + 8), 22.0f, 5.5f, 2.5f, (float)(frame % 3600) * 0.05f, P5_COL_GOLD);
        fntRenderString(smallFont, rx - 10, 21, ALIGN_RIGHT | ALIGN_VCENTER, 0, 0, tag, P5_COL_WHITE);
    }
}

void p5DrawFooterStrip(int footerTop)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawFooterStrip(footerTop);
        return;
    }

    rmDrawQuadColor(0.0f, (float)(footerTop + 2), 640.0f, (float)(footerTop - 4),
                    0.0f, 480.0f, 640.0f, 480.0f,
                    GS_SETREG_RGBA(0x06, 0x06, 0x06, 0x7A));
    rmDrawQuadColor(0.0f, (float)footerTop, 640.0f, (float)(footerTop - 6),
                    0.0f, (float)(footerTop + 3), 640.0f, (float)(footerTop - 3),
                    P5_COL_WHITE);
    rmDrawQuadColor(0.0f, (float)(footerTop + 3), 640.0f, (float)(footerTop - 3),
                    0.0f, (float)(footerTop + 5), 640.0f, (float)(footerTop - 1),
                    P5_COL_RED);
}

int p5DrawHintBadge(int iconId, const char *label, int font, int x, int y, int enabled)
{
    if (!p5SkinIsPersona5())
        return ps5ClassicDrawHintBadge(iconId, label, font, x, y, enabled);

    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int iconH = 14;
    int iconW = 0;
    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    int pillW;
    int pillH = 22;
    int y0 = y - pillH / 2;
    u64 borderCol = enabled ? P5_COL_WHITE : GS_SETREG_RGBA(0x55, 0x55, 0x55, 0x58);
    u64 textCol = enabled ? P5_COL_WHITE : P5_COL_DISABLED;
    u64 iconCol = enabled ? gDefaultCol : GS_SETREG_RGBA(0x50, 0x50, 0x50, 0x50);

    if (iconTex && iconTex->Mem && iconTex->Height > 0)
        iconW = (iconTex->Width * iconH) / iconTex->Height;

    pillW = (iconW > 0 ? rmWideScale(iconW) + 6 : 0) + textW + 18;

    /* Slanted white-bordered black PlayStation prompt pill */
    rmDrawQuadColor((float)(x + 3), (float)(y0 - 1),
                    (float)(x + pillW + 2), (float)(y0 - 2),
                    (float)(x - 2), (float)(y0 + pillH + 1),
                    (float)(x + pillW - 3), (float)(y0 + pillH),
                    borderCol);
    rmDrawQuadColor((float)(x + 4), (float)y0,
                    (float)(x + pillW), (float)(y0 - 1),
                    (float)x, (float)(y0 + pillH),
                    (float)(x + pillW - 4), (float)(y0 + pillH - 1),
                    P5_COL_BLACK);

    {
        int curX = x + 9;
        if (iconW > 0) {
            rmDrawPixmap(iconTex, curX, y, ALIGN_VCENTER | ALIGN_LEFT, iconW, iconH, 1, iconCol);
            curX += rmWideScale(iconW) + 6;
        }
        fntRenderString(font, curX, y, ALIGN_VCENTER | ALIGN_LEFT, 0, 0, label, textCol);
    }

    return x + pillW + 8;
}

int p5DrawRightHintBadge(int iconId, const char *label, int font, int rightX, int y, int enabled)
{
    if (!p5SkinIsPersona5())
        return ps5ClassicDrawRightHintBadge(iconId, label, font, rightX, y, enabled);

    GSTEXTURE *iconTex = thmGetTexture(iconId);
    int iconH = 14;
    int iconW = 0;
    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    int pillW;
    int startX;

    if (iconTex && iconTex->Mem && iconTex->Height > 0)
        iconW = (iconTex->Width * iconH) / iconTex->Height;

    pillW = (iconW > 0 ? rmWideScale(iconW) + 6 : 0) + textW + 18;
    startX = rightX - pillW;
    p5DrawHintBadge(iconId, label, font, startX, y, enabled);
    return startX - 8;
}

void p5DrawChoiceButton(int font, int cx, int cy, const char *label, int focused)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawChoiceButton(font, cx, cy, label, focused);
        return;
    }

    int textW = rmUnScaleX(fntCalcDimensions(font, label));
    int w = textW + 28;
    int h = 26;
    float x0 = (float)(cx - w / 2);
    float y0 = (float)(cy - h / 2);

    if (w < 68)
        w = 68;
    x0 = (float)(cx - w / 2);

    if (focused) {
        /* Signature Guard? YES/NO focus: cyan slash + scarlet tilted ribbon + bold white text */
        rmDrawQuadColor(x0 - 4.0f, y0 - 4.0f,
                        x0 + (float)w + 4.0f, y0 - 7.0f,
                        x0 - 10.0f, y0 + (float)h + 3.0f,
                        x0 + (float)w - 2.0f, y0 + (float)h + 1.0f,
                        P5_COL_CYAN);
        rmDrawQuadColor(x0 + 2.0f, y0 - 1.0f,
                        x0 + (float)w + 5.0f, y0 - 4.0f,
                        x0 - 6.0f, y0 + (float)h + 2.0f,
                        x0 + (float)w - 1.0f, y0 + (float)h - 1.0f,
                        P5_COL_WHITE);
        rmDrawQuadColor(x0 + 4.0f, y0 + 1.0f,
                        x0 + (float)w + 3.0f, y0 - 2.0f,
                        x0 - 4.0f, y0 + (float)h,
                        x0 + (float)w - 3.0f, y0 + (float)h - 3.0f,
                        P5_COL_RED);
        fntRenderString(font, cx, cy - 1, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, label, P5_COL_WHITE);
    } else {
        rmDrawQuadColor(x0 + 3.0f, y0,
                        x0 + (float)w + 2.0f, y0 - 2.0f,
                        x0 - 3.0f, y0 + (float)h,
                        x0 + (float)w - 4.0f, y0 + (float)h - 2.0f,
                        GS_SETREG_RGBA(0x68, 0x68, 0x68, 0x68));
        rmDrawQuadColor(x0 + 4.0f, y0 + 1.0f,
                        x0 + (float)w + 1.0f, y0 - 1.0f,
                        x0 - 2.0f, y0 + (float)h - 1.0f,
                        x0 + (float)w - 5.0f, y0 + (float)h - 3.0f,
                        P5_COL_BLACK);
        fntRenderString(font, cx, cy - 1, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, label, P5_COL_MUTED);
    }
}

void p5DrawToast(const char *msg, int font, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawToast(msg, font);
        return;
    }

    int toastW = 224;
    int toastH = 38;
    int toastX = (640 - toastW) / 2;
    int toastY = 376;

    p5DrawJaggedPanel(toastX, toastY, toastW, toastH, 0);
    p5DrawStar((float)(toastX + 20), (float)(toastY + toastH / 2), 8.0f, 3.6f, (float)(frame % 3600) * 0.1f, P5_COL_GOLD);
    fntRenderString(font, toastX + toastW / 2 + 8, toastY + toastH / 2, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, msg, P5_COL_WHITE);
}

void p5DrawCoverCard(GSTEXTURE *tex, int x, int y, int w, int h, int focused,
                     u8 cR, u8 cG, u8 cB, const char *initials, int boldFont, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawCoverCard(tex, x, y, w, h, focused, cR, cG, cB, initials, boldFont);
        return;
    }

    float fx = (float)x;
    float fy = (float)y;
    float fw = (float)w;
    float fh = (float)h;
    float skew = focused ? 8.0f : 5.0f;
    float tilt = focused ? -4.0f : -2.0f;

    /* 1. Comic cutout border layers */
    if (focused) {
        /* Cyan electric slash + scarlet crimson drop shadow */
        rmDrawQuadColor(fx - 7.0f + skew, fy - 7.0f,
                        fx + fw + 6.0f + skew, fy - 7.0f + tilt,
                        fx - 9.0f, fy + fh + 2.0f,
                        fx + fw + 2.0f, fy + fh + 2.0f + tilt,
                        P5_COL_CYAN);
        rmDrawQuadColor(fx + 6.0f + skew, fy + 5.0f,
                        fx + fw + 10.0f + skew, fy + 5.0f + tilt,
                        fx + 6.0f, fy + fh + 9.0f,
                        fx + fw + 10.0f, fy + fh + 9.0f + tilt,
                        P5_COL_RED);
        /* Thick cut-paper white border */
        rmDrawQuadColor(fx - 4.0f + skew, fy - 4.0f,
                        fx + fw + 4.0f + skew, fy - 4.0f + tilt,
                        fx - 4.0f, fy + fh + 4.0f,
                        fx + fw + 4.0f, fy + fh + 4.0f + tilt,
                        P5_COL_WHITE);
        /* Thin jet black inner bevel */
        rmDrawQuadColor(fx - 1.5f + skew, fy - 1.5f,
                        fx + fw + 1.5f + skew, fy - 1.5f + tilt,
                        fx - 1.5f, fy + fh + 1.5f,
                        fx + fw + 1.5f, fy + fh + 1.5f + tilt,
                        P5_COL_BLACK);
    } else {
        /* Unfocused card: crisp black drop shadow + thin white border */
        rmDrawQuadColor(fx + 4.0f + skew, fy + 4.0f,
                        fx + fw + 4.0f + skew, fy + 4.0f + tilt,
                        fx + 4.0f, fy + fh + 4.0f,
                        fx + fw + 4.0f, fy + fh + 4.0f + tilt,
                        GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x58));
        rmDrawQuadColor(fx - 2.0f + skew, fy - 2.0f,
                        fx + fw + 2.0f + skew, fy - 2.0f + tilt,
                        fx - 2.0f, fy + fh + 2.0f,
                        fx + fw + 2.0f, fy + fh + 2.0f + tilt,
                        GS_SETREG_RGBA(0xD0, 0xD0, 0xD0, 0x5C));
    }

    /* 2. Cover art texture or stylized crimson/initials card body */
    if (tex != NULL && tex->Mem != NULL && tex->Width > 0 && tex->Height > 0) {
        float u0 = 0.0f, v0 = 0.0f;
        float u1 = (float)tex->Width, v1 = (float)tex->Height;
        u64 tint = focused ? gDefaultCol : GS_SETREG_RGBA(0x5A, 0x5A, 0x5A, 0x76);

        if (tex->Width > tex->Height) {
            float crop = (float)tex->Height;
            u0 = ((float)tex->Width - crop) * 0.5f;
            u1 = u0 + crop;
        } else if (tex->Height > tex->Width) {
            float crop = (float)tex->Width;
            v0 = ((float)tex->Height - crop) * 0.5f;
            v1 = v0 + crop;
        }

        rmDrawSkewedTexture(tex,
                            fx + skew, fy,
                            fx + fw + skew, fy + tilt,
                            fx, fy + fh,
                            fx + fw, fy + fh + tilt,
                            u0, v0, u1, v1, tint);
    } else {
        u64 bodyCol = focused
            ? GS_SETREG_RGBA((u8)(cR / 2 + 0x50), (u8)(cG / 4), (u8)(cB / 4 + 0x10), 0x80)
            : GS_SETREG_RGBA(0x1A, 0x12, 0x14, 0x76);

        rmDrawQuadColor(fx + skew, fy,
                        fx + fw + skew, fy + tilt,
                        fx, fy + fh,
                        fx + fw, fy + fh + tilt,
                        bodyCol);
        /* Inner diagonal crimson stripe across placeholder card */
        rmDrawQuadColor(fx + skew, fy + fh * 0.62f,
                        fx + fw + skew, fy + fh * 0.36f,
                        fx, fy + fh * 0.74f,
                        fx + fw, fy + fh * 0.48f,
                        focused ? P5_COL_RED : P5_COL_DARK_RED);
        if (initials != NULL && initials[0] != '\0') {
            fntRenderString(boldFont, (int)(fx + fw * 0.5f + skew * 0.5f), (int)(fy + fh * 0.5f + tilt * 0.5f),
                            ALIGN_CENTER | ALIGN_VCENTER, 0, 0, initials,
                            focused ? P5_COL_WHITE : P5_COL_MUTED);
        }
    }

    if (focused) {
        /* Spinning Persona 5 star seal at top-right corner */
        float sx = fx + fw + skew - 2.0f;
        float sy = fy + tilt + 2.0f;
        float ang = (float)(frame % 3600) * 0.06f;
        p5DrawStar(sx, sy, 13.0f, 5.8f, ang, P5_COL_BLACK);
        p5DrawStar(sx, sy, 10.0f, 4.4f, ang, P5_COL_WHITE);
        p5DrawStar(sx, sy, 6.2f, 2.7f, ang, P5_COL_RED);
    }
}

void p5DrawTitlePlate(int x, int y, int maxW, const char *title, const char *subtitle,
                      int titleFont, int subFont)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawTitlePlate(x, y, maxW, title, subtitle, titleFont, subFont);
        return;
    }

    char fittedTitle[96];
    char fittedSub[64];
    int titleW, plateW;

    if (title == NULL)
        return;

    strncpy(fittedTitle, title, sizeof(fittedTitle) - 1);
    fittedTitle[sizeof(fittedTitle) - 1] = '\0';
    fntFitString(titleFont, fittedTitle, maxW - 36);

    titleW = rmUnScaleX(fntCalcDimensions(titleFont, fittedTitle));
    plateW = titleW + 44;
    if (plateW > maxW)
        plateW = maxW;
    if (plateW < 180)
        plateW = 180;

    /* SHUJIN ACADEMY-style layered skewed title banner */
    rmDrawQuadColor((float)(x - 10), (float)(y - 6),
                    (float)(x + plateW + 8), (float)(y - 12),
                    (float)(x - 18), (float)(y + 42),
                    (float)(x + plateW - 4), (float)(y + 35),
                    P5_COL_RED);
    rmDrawQuadColor((float)(x - 6), (float)(y - 3),
                    (float)(x + plateW + 4), (float)(y - 9),
                    (float)(x - 14), (float)(y + 39),
                    (float)(x + plateW - 6), (float)(y + 32),
                    P5_COL_WHITE);
    rmDrawQuadColor((float)(x - 2), (float)(y + 1),
                    (float)(x + plateW), (float)(y - 5),
                    (float)(x - 10), (float)(y + 35),
                    (float)(x + plateW - 10), (float)(y + 28),
                    P5_COL_BLACK);
    /* Left cyan accent sliver */
    rmDrawQuadColor((float)(x - 2), (float)(y + 1),
                    (float)(x + 5), (float)y,
                    (float)(x - 10), (float)(y + 35),
                    (float)(x - 3), (float)(y + 34),
                    P5_COL_CYAN);

    fntRenderString(titleFont, x + 12, y + 16, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, fittedTitle, P5_COL_WHITE);

    if (subtitle != NULL && subtitle[0] != '\0') {
        int subW, subBoxW;
        strncpy(fittedSub, subtitle, sizeof(fittedSub) - 1);
        fittedSub[sizeof(fittedSub) - 1] = '\0';
        fntFitString(subFont, fittedSub, maxW - 40);
        subW = rmUnScaleX(fntCalcDimensions(subFont, fittedSub));
        subBoxW = subW + 26;
        if (subBoxW < 110)
            subBoxW = 110;

        /* Developer tag ribbon tucked beneath title plate */
        rmDrawQuadColor((float)(x + 6), (float)(y + 38),
                        (float)(x + 6 + subBoxW), (float)(y + 34),
                        (float)x, (float)(y + 62),
                        (float)(x + subBoxW - 6), (float)(y + 58),
                        P5_COL_WHITE);
        rmDrawQuadColor((float)(x + 8), (float)(y + 40),
                        (float)(x + 4 + subBoxW), (float)(y + 36),
                        (float)(x + 2), (float)(y + 60),
                        (float)(x + subBoxW - 8), (float)(y + 56),
                        P5_COL_RED);
        fntRenderString(subFont, x + 14, y + 48, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, fittedSub, P5_COL_WHITE);
    }
}

void p5DrawQuickCard(int x, int y, int w, int h, const char *heading, const char *summary,
                     const char *btnText, int focused, int semiFont, int regFont, unsigned int frame)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawQuickCard(x, y, w, h, heading, summary, btnText, focused, semiFont, regFont);
        return;
    }

    float fx = (float)x;
    float fy = (float)y;
    float fw = (float)w;
    float fh = (float)h;
    float skew = 7.0f;

    /* Equipping: Overview style jagged card */
    if (focused) {
        rmDrawQuadColor(fx - 6.0f + skew, fy - 6.0f,
                        fx + fw + 6.0f + skew, fy - 8.0f,
                        fx - 6.0f, fy + fh + 4.0f,
                        fx + fw + 6.0f, fy + fh + 2.0f,
                        P5_COL_CYAN);
    }

    /* Crimson shadow */
    rmDrawQuadColor(fx + 5.0f + skew, fy + 4.0f,
                    fx + fw + 7.0f + skew, fy + 2.0f,
                    fx + 5.0f, fy + fh + 6.0f,
                    fx + fw + 7.0f, fy + fh + 4.0f,
                    focused ? P5_COL_RED : P5_COL_BLACK);

    /* White cut-paper outline */
    rmDrawQuadColor(fx - 3.0f + skew, fy - 3.0f,
                    fx + fw + 3.0f + skew, fy - 5.0f,
                    fx - 3.0f, fy + fh + 3.0f,
                    fx + fw + 3.0f, fy + fh + 1.0f,
                    focused ? P5_COL_WHITE : GS_SETREG_RGBA(0xB8, 0xB8, 0xB8, 0x6C));

    /* Black card body */
    rmDrawQuadColor(fx + skew, fy,
                    fx + fw + skew, fy - 2.0f,
                    fx, fy + fh,
                    fx + fw, fy + fh - 2.0f,
                    P5_COL_BLACK);

    /* White skewed header bar across top of card (MELEE ★ WEAPON motif) */
    rmDrawQuadColor(fx + skew, fy,
                    fx + fw + skew, fy - 2.0f,
                    fx + skew - 2.0f, fy + 28.0f,
                    fx + fw + skew - 2.0f, fy + 26.0f,
                    focused ? P5_COL_RED : P5_COL_WHITE);

    if (focused)
        p5DrawStar(fx + fw + skew - 16.0f, fy + 12.0f, 8.5f, 3.8f, (float)(frame % 3600) * 0.08f, P5_COL_GOLD);

    fntRenderString(semiFont, x + 18, y + 13, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, heading,
                    focused ? P5_COL_WHITE : P5_COL_BLACK);
    fntRenderString(regFont, x + 16, y + 40, ALIGN_LEFT, 0, 0, summary,
                    focused ? P5_COL_WHITE : P5_COL_MUTED);

    /* Action pill inside card */
    {
        int btnW = rmUnScaleX(fntCalcDimensions(semiFont, btnText)) + 26;
        int btnH = 24;
        int bx = x + 16;
        int by = y + 66;
        if (btnW < 84)
            btnW = 84;
        rmDrawQuadColor((float)(bx + 4), (float)by,
                        (float)(bx + btnW + 4), (float)(by - 2),
                        (float)bx, (float)(by + btnH),
                        (float)(bx + btnW), (float)(by + btnH - 2),
                        focused ? P5_COL_WHITE : P5_COL_CHARCOAL);
        fntRenderString(semiFont, bx + btnW / 2 + 2, by + btnH / 2 - 1, ALIGN_CENTER | ALIGN_VCENTER, 0, 0, btnText,
                        focused ? P5_COL_BLACK : P5_COL_WHITE);
    }
}

void p5DrawProgressBar(int x, int y, int w, int h, int percent)
{
    if (!p5SkinIsPersona5()) {
        ps5ClassicDrawProgressBar(x, y, w, h, percent);
        return;
    }

    int fillW;

    if (percent < 0)
        percent = 0;
    if (percent > 100)
        percent = 100;
    fillW = (w * percent) / 100;

    /* White slanted frame + dark track */
    rmDrawQuadColor((float)(x + 4), (float)(y - 2),
                    (float)(x + w + 6), (float)(y - 2),
                    (float)(x - 2), (float)(y + h + 2),
                    (float)(x + w), (float)(y + h + 2),
                    P5_COL_WHITE);
    rmDrawQuadColor((float)(x + 5), (float)y,
                    (float)(x + w + 4), (float)y,
                    (float)x, (float)(y + h),
                    (float)(x + w - 1), (float)(y + h),
                    P5_COL_BLACK);

    if (fillW > 0) {
        rmDrawQuadColor((float)(x + 5), (float)y,
                        (float)(x + fillW + 4), (float)y,
                        (float)x, (float)(y + h),
                        (float)(x + fillW - 1), (float)(y + h),
                        P5_COL_RED);
        if (fillW > 6) {
            rmDrawQuadColor((float)(x + fillW - 1), (float)y,
                            (float)(x + fillW + 4), (float)y,
                            (float)(x + fillW - 6), (float)(y + h),
                            (float)(x + fillW - 1), (float)(y + h),
                            P5_COL_CYAN);
        }
    }
}
