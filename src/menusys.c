/*
  Copyright 2009, Ifcaro & volca
  Licenced under Academic Free License version 3.0
  Review OpenUsbLd README & LICENSE files for further details.
*/

#include "include/opl.h"
#include "include/menusys.h"
#include "include/iosupport.h"
#include "include/renderman.h"
#include "include/p5ui.h"
#include "include/fntsys.h"
#include "include/lang.h"
#include "include/themes.h"
#include "include/textures.h"
#include "include/pad.h"
#include "include/padremap.h"
#include "include/xinput_reset.h"
#include "include/ps5apps_scan.h"
#include "include/fmcb_cnf.h"
#include <libmc.h>
#include "include/gui.h"
#include "include/guigame.h"
#include "include/dia.h"
#include "include/system.h"
#include "include/ioman.h"
#include "include/sound.h"
#include "include/ethsupport.h"
#include "include/udpfssupport.h"
#include "include/udpfs_config.h"
#include "include/config.h"
#include "include/util.h"
#include "include/bdmsupport.h"
#include "include/hddsupport.h"
#include <assert.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#ifdef PADEMU
#include <libds34bt.h>
#include <libds34usb.h>
#endif

enum MENU_IDs {
    MENU_SETTINGS = 0,
    MENU_GFX_SETTINGS,
    MENU_AUDIO_SETTINGS,
    MENU_CONTROLLER_SETTINGS,
    MENU_OSD_LANGUAGE_SETTINGS,
    MENU_PARENTAL_LOCK,
    MENU_NET_CONFIG,
    MENU_NET_UPDATE,
    MENU_START_NBD,
    MENU_ABOUT,
    MENU_SAVE_CHANGES,
    MENU_EXIT,
    MENU_POWER_OFF
};

enum GAME_MENU_IDs {
    GAME_COMPAT_SETTINGS = 0,
    GAME_CHEAT_SETTINGS,
    GAME_GSM_SETTINGS,
    GAME_VMC_SETTINGS,
#ifdef PADEMU
    GAME_PADEMU_SETTINGS,
    GAME_PADMACRO_SETTINGS,
#endif
    GAME_OSD_LANGUAGE_SETTINGS,
    GAME_SAVE_CHANGES,
    GAME_TEST_CHANGES,
    GAME_REMOVE_CHANGES,
    GAME_RENAME_GAME,
    GAME_DELETE_GAME,
    GAME_PS5_MODE_BASE = 100,
    GAME_PS5_GSM_RESOLUTION = 120,
    GAME_PS5_PADEMU_DRIVER = 121,
    GAME_PS5_PADEMU_PORT = 122,
    GAME_PS5_PADEMU_REMAP = 123,
    GAME_PS5_GSM_FIELDFIX = 124,
};

#define PS5_UDPFS_SETTINGS_COUNT 3
#define PS5_CAROUSEL_REPEAT_DELAY 120
#define PS5_CAROUSEL_REPEAT_DELAY_FAST 100
#define PS5_APPS_SCAN_MAX_DEPTH 8

static int ps5CarouselHoldDirection = 0;
static clock_t ps5CarouselHoldStarted = 0;

// global menu variables
static menu_list_t *menu;
static menu_list_t *selected_item;

static int actionStatus;
static int itemConfigId;
static int itemConfigSourceId;
static config_set_t *itemConfig;
static item_list_t *itemConfigSupport;
static char itemConfigStartup[GAME_STARTUP_MAX];

static u8 parentalLockCheckEnabled = 1;

// "main menu submenu"
static submenu_list_t *mainMenu;
// active item in the main menu
static submenu_list_t *mainMenuCurrent;

// "game settings submenu"
static submenu_list_t *gameMenu;
// active item in game settings
static submenu_list_t *gameMenuCurrent;

static int ps5GameCompatMode;
static int ps5GameGSMSelection;  // PS5_GSM_SEL_GLOBAL (-2), PS5_GSM_SEL_OFF (-1), or predef_vmode 0..28
static int ps5GameGSMFieldFix;   // 0=Global, 1=Off, 2=On
static int ps5GamePadEmuDriver;  // 0=Global, 1=On, 2=Off
static int ps5GamePadEmuPort;    // 0=Global, 1=Auto, 2=Force P1, 3=P2, 4=P1 & P2
static int ps5GamePadRemap;      // 0=Global, 1=Default, 2=Swap X/O, 3=Swap L1-L2/R1-R2, 4=Swap X/Sq, 5=Custom
extern int gPS5CarouselNavInterrupt;

#define PS5_MENU_VMODE_COUNT 14

static const int ps5MenuVModeOrder[PS5_MENU_VMODE_COUNT] = {
    0,  // Auto (Native)
    3,  // EDTV 480p @60Hz
    10, // HDTV 720p @60Hz
    11, // HDTV 1080i @60Hz
    4,  // EDTV 576p @50Hz
    2,  // NTSC 480i @60Hz
    1,  // PAL 576i @50Hz
    8,  // EDTV 480p HIRES
    9,  // EDTV 576p HIRES
    7,  // NTSC 480i HIRES
    6,  // PAL 576i HIRES
    5,  // VGA 640x480p @60Hz
    13, // NTSC 240p (CRT)
    12, // PAL 256p (CRT)
};

static const char *ps5MenuVModeNames[PS5_MENU_VMODE_COUNT] = {
    "Auto (Native)",
    "PAL 576i @50Hz",
    "NTSC 480i @60Hz",
    "EDTV 480p @60Hz",
    "EDTV 576p @50Hz",
    "VGA 640x480p @60Hz",
    "PAL 576i HIRES",
    "NTSC 480i HIRES",
    "EDTV 480p HIRES",
    "EDTV 576p HIRES",
    "HDTV 720p @60Hz",
    "HDTV 1080i @60Hz",
    "PAL 256p (CRT)",
    "NTSC 240p (CRT)",
};

static const int ps5GSMCyclePerGame[] = {
    PS5_GSM_SEL_GLOBAL,
    PS5_GSM_SEL_OFF,
    8,  // HDTV 480p @60Hz
    9,  // HDTV 576p @50Hz
    10, // HDTV 720p @60Hz
    11, // HDTV 1080i @60Hz
    12, // HDTV 1080i NI
    0,  // NTSC (480i)
    1,  // NTSC NI
    2,  // PAL (576i)
    4,  // PAL @60Hz
    13, // VGA 640x480p
    6,  // PS1 NTSC 480p
    7,  // PS1 PAL 576p
};
#define PS5_GSM_CYCLE_PERGAME_COUNT ((int)(sizeof(ps5GSMCyclePerGame) / sizeof(ps5GSMCyclePerGame[0])))

static const char *ps5GSMFieldFixNames[] = {"Global", "Off", "On"};
#define PS5_GAME_GSM_FIELDFIX_COUNT 3

const char *ps5MenuVModeLabel(int vmode)
{
    if (vmode < 0 || vmode >= PS5_MENU_VMODE_COUNT)
        return ps5MenuVModeNames[0];
    return ps5MenuVModeNames[vmode];
}

int ps5MenuVModeStep(int vmode, int direction)
{
    int i;
    int step = (direction < 0) ? (PS5_MENU_VMODE_COUNT - 1) : 1;

    for (i = 0; i < PS5_MENU_VMODE_COUNT; i++) {
        if (ps5MenuVModeOrder[i] == vmode)
            return ps5MenuVModeOrder[(i + step) % PS5_MENU_VMODE_COUNT];
    }
    return ps5MenuVModeOrder[0];
}

const char *ps5GameGSMLabel(int selection, char *buf, int bufSize)
{
    const char *label = NULL;

    switch (selection) {
        case PS5_GSM_SEL_GLOBAL: label = "Global"; break;
        case PS5_GSM_SEL_OFF:    label = "Off (Native)"; break;
        case 0:  label = "NTSC (480i)"; break;
        case 1:  label = "NTSC NI"; break;
        case 2:  label = "PAL (576i)"; break;
        case 3:  label = "PAL NI"; break;
        case 4:  label = "PAL @60Hz"; break;
        case 5:  label = "PAL @60Hz NI"; break;
        case 6:  label = "PS1 NTSC 480p"; break;
        case 7:  label = "PS1 PAL 576p"; break;
        case 8:  label = "HDTV 480p @60Hz"; break;
        case 9:  label = "HDTV 576p @50Hz"; break;
        case 10: label = "HDTV 720p @60Hz"; break;
        case 11: label = "HDTV 1080i @60Hz"; break;
        case 12: label = "HDTV 1080i NI"; break;
        case 13: label = "VGA 640x480p"; break;
        default: break;
    }

    if (label != NULL) {
        if (buf != NULL && bufSize > 0)
            snprintf(buf, bufSize, "%s", label);
        return (buf != NULL && bufSize > 0) ? buf : label;
    }

    if (selection >= 14 && selection < 29) {
        if (buf != NULL && bufSize > 0) {
            snprintf(buf, bufSize, "GSM Mode #%d", selection);
            return buf;
        }
        return "Custom GSM";
    }

    if (buf != NULL && bufSize > 0) {
        snprintf(buf, bufSize, "Off (Native)");
        return buf;
    }
    return "Off (Native)";
}

int ps5GameGSMStep(int selection, int direction, int allowGlobal)
{
    const int *cycle = allowGlobal ? ps5GSMCyclePerGame : (ps5GSMCyclePerGame + 1);
    int count = allowGlobal ? PS5_GSM_CYCLE_PERGAME_COUNT : (PS5_GSM_CYCLE_PERGAME_COUNT - 1);
    int i;
    int step = (direction < 0) ? (count - 1) : 1;

    for (i = 0; i < count; i++) {
        if (cycle[i] == selection)
            return cycle[(i + step) % count];
    }

    return (direction < 0) ? cycle[count - 1] : cycle[0];
}

static const char *ps5PadDriverNames[] = {"Global", "On", "Off"};
#define PS5_GAME_PADDRIVER_COUNT 3

static const char *ps5PortModeNames[] = {"Auto (PS2 P1)", "Force USB/BT P1", "USB/BT P2", "USB/BT P1 & P2"};
static const char *ps5RemapPresetNames[] = {"Default", "Swap X / O", "Swap L1-L2 / R1-R2", "Swap X / Sq", "Custom"};

extern void rmDrawRoundedRect(int x, int y, int w, int h, int r, u64 color);
extern void rmDrawRoundedRectWide(int x, int y, int w, int h, int r, u64 color);

static submenu_list_t *appMenu;
static submenu_list_t *appMenuCurrent;

static s32 menuSemaId;
static s32 menuListSemaId = -1;
static ee_sema_t menuSema;

static void ps5GameOptionsLoad(config_set_t *configSet)
{
    int source = SETTINGS_GLOBAL;
    int enableGSM = 0;
    int gsmMode = 0;
    int fieldFix = 0;

    ps5GameCompatMode = 0;
    ps5GameGSMSelection = PS5_GSM_SEL_GLOBAL;
    ps5GameGSMFieldFix = 0;
    ps5GamePadEmuDriver = 0;
    ps5GamePadEmuPort = 0;
    ps5GamePadRemap = 0;

    if (configSet != NULL)
        configGetInt(configSet, CONFIG_ITEM_COMPAT, &ps5GameCompatMode);

    if (configSet != NULL)
        configGetInt(configSet, CONFIG_ITEM_GSMSOURCE, &source);
    if (configSet != NULL && source == SETTINGS_PERGAME) {
        configGetInt(configSet, CONFIG_ITEM_ENABLEGSM, &enableGSM);
        configGetInt(configSet, CONFIG_ITEM_GSMVMODE, &gsmMode);
        if (enableGSM) {
            if (gsmMode < 0 || gsmMode >= 29)
                gsmMode = 0;
            ps5GameGSMSelection = gsmMode;
            if (configGetInt(configSet, CONFIG_ITEM_GSMFIELDFIX, &fieldFix))
                ps5GameGSMFieldFix = fieldFix ? 2 : 1;
        } else {
            ps5GameGSMSelection = PS5_GSM_SEL_OFF;
        }
    } else if (configSet != NULL) {
        if (configGetInt(configSet, CONFIG_ITEM_GSMFIELDFIX, &fieldFix))
            ps5GameGSMFieldFix = fieldFix ? 2 : 1;
    }

#ifdef PADEMU
    if (configSet != NULL) {
        int padSrc = SETTINGS_GLOBAL;
        int padEn = 0;
        int tmp = -1;
        if (configGetInt(configSet, CONFIG_ITEM_PADEMUSOURCE, &padSrc) && padSrc == SETTINGS_PERGAME) {
            configGetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, &padEn);
            ps5GamePadEmuDriver = padEn ? 1 : 2;
        }
        if (configGetInt(configSet, CONFIG_ITEM_PADEMU_PORTMODE, &tmp) && tmp >= 0 && tmp < PADEMU_PORTMODE_COUNT)
            ps5GamePadEmuPort = tmp + 1;
        if (configGetInt(configSet, CONFIG_ITEM_PADREMAP_PRESET, &tmp) && tmp >= 0 && tmp < PAD_REMAP_PRESET_COUNT)
            ps5GamePadRemap = tmp + 1;
    }
#endif
}

static void ps5DrawLaunchLoadingTransition(void)
{
    int screenW, screenH;
    int frame;

    rmGetScreenExtents(&screenW, &screenH);

    for (frame = 0; frame < 28; frame++) {
        int alpha;
        float angle = (float)frame * 0.22f;

        if (frame < 10)
            alpha = (0x80 * frame) / 9;
        else if (frame < 18)
            alpha = 0x80;
        else
            alpha = 0x80 - ((0x80 * (frame - 18)) / 9);

        guiStartFrame();
        rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0, 0, 0, 0x80));
        if (alpha > 0) {
            if (p5SkinIsPersona5()) {
                p5DrawStar((float)(screenW - 28), (float)(screenH - 26), 12.0f, 5.2f, angle, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, alpha));
                p5DrawStar((float)(screenW - 28), (float)(screenH - 26), 7.0f, 3.0f, angle, GS_SETREG_RGBA(0xE6, 0x00, 0x12, alpha));
            } else {
                rmDrawRoundedRect(screenW - 34, screenH - 32, 12, 12, 6, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, alpha));
            }
        }
        guiEndFrame();
    }

    for (frame = 0; frame < 6; frame++) {
        guiStartFrame();
        rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0, 0, 0, 0x80));
        guiEndFrame();
    }
}

static void ps5DrawAppLaunchTransition(void)
{
    int screenW, screenH;
    int frame;

    rmGetScreenExtents(&screenW, &screenH);

    for (frame = 0; frame < 36; frame++) {
        float t = (float)frame / 35.0f;
        float wipeX = t * 720.0f;
        float angle = (float)frame * 0.24f;

        guiStartFrame();
        if (p5SkinIsPersona5()) {
            p5DrawBackdrop(P5_BG_APPS, (unsigned int)frame * 2);
            rmDrawQuadColor(0.0f, 0.0f, wipeX + 26.0f, 0.0f, 0.0f, 480.0f, wipeX - 104.0f, 480.0f, P5_COL_RED);
            rmDrawQuadColor(0.0f, 0.0f, wipeX + 12.0f, 0.0f, 0.0f, 480.0f, wipeX - 118.0f, 480.0f, P5_COL_WHITE);
            rmDrawQuadColor(0.0f, 0.0f, wipeX, 0.0f, 0.0f, 480.0f, wipeX - 130.0f, 480.0f, P5_COL_BLACK);
            p5DrawStar((float)(screenW - 28), (float)(screenH - 26), 11.0f, 4.8f, angle, P5_COL_WHITE);
            p5DrawStar((float)(screenW - 28), (float)(screenH - 26), 6.2f, 2.7f, angle, P5_COL_RED);
        } else {
            int fadeAlpha = (int)(t * 128.0f);
            if (fadeAlpha > 0x80)
                fadeAlpha = 0x80;
            rmDrawRect(0, 0, screenW, screenH, GS_SETREG_RGBA(0, 0, 0, 0x80));
            rmDrawRoundedRect(screenW - 34, screenH - 32, 12, 12, 6, GS_SETREG_RGBA(0xFF, 0xFF, 0xFF, 0x80 - (fadeAlpha / 2)));
        }
        guiEndFrame();
    }
}

static void ps5GameOptionsSave(config_set_t *configSet)
{
    if (configSet == NULL)
        return;

    if (ps5GameCompatMode != 0)
        configSetInt(configSet, CONFIG_ITEM_COMPAT, ps5GameCompatMode);
    else
        configRemoveKey(configSet, CONFIG_ITEM_COMPAT);

    if (ps5GameGSMSelection == PS5_GSM_SEL_GLOBAL) {
        configRemoveKey(configSet, CONFIG_ITEM_GSMSOURCE);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLEGSM);
        configRemoveKey(configSet, CONFIG_ITEM_GSMVMODE);
        configRemoveKey(configSet, CONFIG_ITEM_GSMXOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMYOFFSET);
        if (ps5GameGSMFieldFix == 0)
            configRemoveKey(configSet, CONFIG_ITEM_GSMFIELDFIX);
        else
            configSetInt(configSet, CONFIG_ITEM_GSMFIELDFIX, ps5GameGSMFieldFix == 2 ? 1 : 0);
    } else if (ps5GameGSMSelection == PS5_GSM_SEL_OFF) {
        configSetInt(configSet, CONFIG_ITEM_GSMSOURCE, SETTINGS_PERGAME);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLEGSM);
        configRemoveKey(configSet, CONFIG_ITEM_GSMVMODE);
        configRemoveKey(configSet, CONFIG_ITEM_GSMXOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMYOFFSET);
        configRemoveKey(configSet, CONFIG_ITEM_GSMFIELDFIX);
    } else {
        int gsmMode = (ps5GameGSMSelection >= 0 && ps5GameGSMSelection < 29) ? ps5GameGSMSelection : 0;
        configSetInt(configSet, CONFIG_ITEM_GSMSOURCE, SETTINGS_PERGAME);
        configSetInt(configSet, CONFIG_ITEM_ENABLEGSM, 1);
        configSetInt(configSet, CONFIG_ITEM_GSMVMODE, gsmMode);
        if (ps5GameGSMFieldFix == 0)
            configRemoveKey(configSet, CONFIG_ITEM_GSMFIELDFIX);
        else
            configSetInt(configSet, CONFIG_ITEM_GSMFIELDFIX, ps5GameGSMFieldFix == 2 ? 1 : 0);
    }

#ifdef PADEMU
    if (ps5GamePadEmuDriver == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_PADEMUSOURCE);
        configRemoveKey(configSet, CONFIG_ITEM_ENABLEPADEMU);
        configRemoveKey(configSet, CONFIG_ITEM_PADEMUSETTINGS);
    } else if (ps5GamePadEmuDriver == 1) {
        int globalCtrl = guiGameGetPadEmuGlobalController();
        int modeByte = (globalCtrl == 2) ? 1 : 0;
        configSetInt(configSet, CONFIG_ITEM_PADEMUSOURCE, SETTINGS_PERGAME);
        configSetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, 1);
        configSetInt(configSet, CONFIG_ITEM_PADEMUSETTINGS, modeByte | (1 << 8) | (1 << 16));
    } else {
        configSetInt(configSet, CONFIG_ITEM_PADEMUSOURCE, SETTINGS_PERGAME);
        configSetInt(configSet, CONFIG_ITEM_ENABLEPADEMU, 0);
        configRemoveKey(configSet, CONFIG_ITEM_PADEMUSETTINGS);
    }

    if (ps5GamePadEmuPort == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_PADEMU_PORTMODE);
    } else {
        configSetInt(configSet, CONFIG_ITEM_PADEMU_PORTMODE, ps5GamePadEmuPort - 1);
    }

    if (ps5GamePadRemap == 0) {
        configRemoveKey(configSet, CONFIG_ITEM_PADREMAP_PRESET);
        configRemoveKey(configSet, CONFIG_ITEM_PADREMAP_LO);
        configRemoveKey(configSet, CONFIG_ITEM_PADREMAP_HI);
    } else {
        int preset = ps5GamePadRemap - 1;
        uint32_t lo = PAD_REMAP_IDENTITY_LO;
        uint32_t hi = PAD_REMAP_IDENTITY_HI;
        if (preset == PAD_REMAP_PRESET_CUSTOM) {
            unsigned int glo = PAD_REMAP_IDENTITY_LO, ghi = PAD_REMAP_IDENTITY_HI;
            guiGameGetPadRemapGlobal(&glo, &ghi);
            lo = glo;
            hi = ghi;
        } else {
            padRemapGetPresetMasks(preset, &lo, &hi);
        }
        configSetInt(configSet, CONFIG_ITEM_PADREMAP_PRESET, preset);
        configSetInt(configSet, CONFIG_ITEM_PADREMAP_LO, (int)lo);
        configSetInt(configSet, CONFIG_ITEM_PADREMAP_HI, (int)hi);
    }
#endif

    configSetInt(configSet, CONFIG_ITEM_CONFIGSOURCE, CONFIG_SOURCE_USER);
}

static void menuRenameGame(submenu_list_t **submenu)
{
    if (!selected_item->item->current) {
        return;
    }

    if (!gEnableWrite)
        return;

    item_list_t *support = selected_item->item->userdata;

    if (support) {
        if (support->itemRename) {
            if (menuCheckParentalLock() == 0) {
                sfxPlay(SFX_MESSAGE);
                int nameLength = support->itemGetNameLength(support, selected_item->item->current->item.id);
                char newName[nameLength];
                strncpy(newName, selected_item->item->current->item.text, nameLength);
                if (guiShowKeyboard(newName, nameLength)) {
                    guiSwitchScreen(GUI_SCREEN_MAIN);
                    submenuDestroy(submenu);

                    // Only rename the file if the name changed; trying to rename a file with a file name that hasn't changed can cause the file
                    // to be deleted on certain file systems.
                    if (strcmp(newName, selected_item->item->current->item.text) != 0) {
                        support->itemRename(support, selected_item->item->current->item.id, newName);
                        ioPutRequest(IO_MENU_UPDATE_DEFFERED, &support->mode);
                    }
                }
            }
        }
    } else
        guiMsgBox("NULL Support object. Please report", 0, NULL);
}

static void menuDeleteGame(submenu_list_t **submenu)
{
    if (!selected_item->item->current)
        return;

    if (!gEnableWrite)
        return;

    item_list_t *support = selected_item->item->userdata;

    if (support) {
        if (support->itemDelete) {
            if (menuCheckParentalLock() == 0) {
                if (guiMsgBox(_l(_STR_DELETE_WARNING), 1, NULL)) {
                    guiSwitchScreen(GUI_SCREEN_MAIN);
                    submenuDestroy(submenu);
                    support->itemDelete(support, selected_item->item->current->item.id);
                    ioPutRequest(IO_MENU_UPDATE_DEFFERED, &support->mode);
                }
            }
        }
    } else
        guiMsgBox("NULL Support object. Please report", 0, NULL);
}

static void _menuLoadConfig()
{
    WaitSema(menuSemaId);
    if (!itemConfig) {
        item_list_t *list = itemConfigSupport != NULL ? itemConfigSupport : selected_item->item->userdata;
        itemConfig = list->itemGetConfig(list, itemConfigSourceId);
    }
    actionStatus = 0;
    SignalSema(menuSemaId);
}

static void _menuSaveConfig()
{
    int result;

    WaitSema(menuSemaId);
    result = configWrite(itemConfig);
    itemConfigId = -1; // to invalidate cache and force reload
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    actionStatus = 0;
    SignalSema(menuSemaId);

    if (!result)
        setErrorMessage(_STR_ERROR_SAVING_SETTINGS);
}

static void _menuRequestConfig()
{
    WaitSema(menuSemaId);
    if (selected_item->item->current != NULL && itemConfigId != selected_item->item->current->item.id) {
        int resolvedId;
        item_list_t *resolvedSupport;
        const char *startup;

        if (itemConfig) {
            configFree(itemConfig);
            itemConfig = NULL;
        }
        resolvedSupport = selected_item->item->userdata;
        if (!oplResolveGameItem(selected_item->item->current->item.id, resolvedSupport, &resolvedSupport, &resolvedId) || resolvedSupport == NULL) {
            actionStatus = 0;
            SignalSema(menuSemaId);
            return;
        }
        if (itemConfigId == -1 || guiInactiveFrames >= resolvedSupport->delay) {
            itemConfigId = selected_item->item->current->item.id;
            itemConfigSourceId = resolvedId;
            itemConfigSupport = resolvedSupport;
            startup = resolvedSupport->itemGetStartup != NULL ? resolvedSupport->itemGetStartup(resolvedSupport, resolvedId) : NULL;
            if (startup != NULL) {
                strncpy(itemConfigStartup, startup, sizeof(itemConfigStartup) - 1);
                itemConfigStartup[sizeof(itemConfigStartup) - 1] = '\0';
            } else {
                itemConfigStartup[0] = '\0';
            }
            ioPutRequest(IO_CUSTOM_SIMPLEACTION, &_menuLoadConfig);
        }
    } else if (itemConfig)
        actionStatus = 0;

    SignalSema(menuSemaId);
}

config_set_t *menuLoadConfig()
{
    actionStatus = 1;
    itemConfigId = -1;
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    guiHandleDeferedIO(&actionStatus, _l(_STR_LOADING_SETTINGS), IO_CUSTOM_SIMPLEACTION, &_menuRequestConfig);
    return itemConfig;
}

// we don't want a pop up when transitioning to or refreshing Game Menu gui.
config_set_t *gameMenuLoadConfig(struct UIItem *ui)
{
    actionStatus = 1;
    itemConfigId = -1;
    itemConfigSourceId = -1;
    itemConfigSupport = NULL;
    itemConfigStartup[0] = '\0';
    guiGameHandleDeferedIO(&actionStatus, ui, IO_CUSTOM_SIMPLEACTION, &_menuRequestConfig);
    if (gPS5Mode)
        ps5GameOptionsLoad(itemConfig);
    return itemConfig;
}

void menuSaveConfig()
{
    actionStatus = 1;
    guiHandleDeferedIO(&actionStatus, _l(_STR_SAVING_SETTINGS), IO_CUSTOM_SIMPLEACTION, &_menuSaveConfig);
}

static void menuInitMainMenu(void)
{
    if (mainMenu)
        submenuDestroy(&mainMenu);

    // initialize the menu
    submenuAppendItem(&mainMenu, -1, NULL, MENU_SETTINGS, _STR_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_GFX_SETTINGS, _STR_GFX_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_AUDIO_SETTINGS, _STR_AUDIO_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_CONTROLLER_SETTINGS, _STR_CONTROLLER_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_OSD_LANGUAGE_SETTINGS, _STR_OSD_SETTINGS);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_PARENTAL_LOCK, _STR_PARENLOCKCONFIG);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_NET_CONFIG, _STR_NETCONFIG);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_NET_UPDATE, _STR_NET_UPDATE);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_START_NBD, _STR_STARTNBD);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_ABOUT, _STR_ABOUT);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_SAVE_CHANGES, _STR_SAVE_CHANGES);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_EXIT, _STR_EXIT);
    submenuAppendItem(&mainMenu, -1, NULL, MENU_POWER_OFF, _STR_POWEROFF);

    mainMenuCurrent = mainMenu;
}

void menuReinitMainMenu(void)
{
    menuInitMainMenu();
}

void menuInitGameMenu(void)
{
    if (gameMenu)
        submenuDestroy(&gameMenu);

    if (gPS5Mode) {
        submenuAppendItem(&gameMenu, -1, "Game Resolution", GAME_PS5_GSM_RESOLUTION, -1);
        submenuAppendItem(&gameMenu, -1, "GSM Field Fix", GAME_PS5_GSM_FIELDFIX, -1);
#ifdef PADEMU
        submenuAppendItem(&gameMenu, -1, "USB/BT Driver", GAME_PS5_PADEMU_DRIVER, -1);
        submenuAppendItem(&gameMenu, -1, "Player Slot", GAME_PS5_PADEMU_PORT, -1);
        submenuAppendItem(&gameMenu, -1, "Button Remap", GAME_PS5_PADEMU_REMAP, -1);
#endif
        submenuAppendItem(&gameMenu, -1, "Mode 1", GAME_PS5_MODE_BASE, -1);
        submenuAppendItem(&gameMenu, -1, "Mode 2", GAME_PS5_MODE_BASE + 1, -1);
        submenuAppendItem(&gameMenu, -1, "Mode 3", GAME_PS5_MODE_BASE + 2, -1);
        submenuAppendItem(&gameMenu, -1, "Mode 4", GAME_PS5_MODE_BASE + 3, -1);
        submenuAppendItem(&gameMenu, -1, "Mode 5", GAME_PS5_MODE_BASE + 4, -1);
        submenuAppendItem(&gameMenu, -1, "Mode 6", GAME_PS5_MODE_BASE + 5, -1);
        gameMenuCurrent = gameMenu;
        return;
    }

    // initialize the menu
    submenuAppendItem(&gameMenu, -1, NULL, GAME_COMPAT_SETTINGS, _STR_COMPAT_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_CHEAT_SETTINGS, _STR_CHEAT_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_GSM_SETTINGS, _STR_GSCONFIG);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_VMC_SETTINGS, _STR_VMC_SCREEN);
#ifdef PADEMU
    submenuAppendItem(&gameMenu, -1, NULL, GAME_PADEMU_SETTINGS, _STR_PADEMUCONFIG);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_PADMACRO_SETTINGS, _STR_PADMACROCONFIG);
#endif
    submenuAppendItem(&gameMenu, -1, NULL, GAME_OSD_LANGUAGE_SETTINGS, _STR_OSD_SETTINGS);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_SAVE_CHANGES, _STR_SAVE_CHANGES);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_TEST_CHANGES, _STR_TEST);
    submenuAppendItem(&gameMenu, -1, NULL, GAME_REMOVE_CHANGES, _STR_REMOVE_ALL_SETTINGS);
    if (gEnableWrite) {
        submenuAppendItem(&gameMenu, -1, NULL, GAME_RENAME_GAME, _STR_RENAME);
        submenuAppendItem(&gameMenu, -1, NULL, GAME_DELETE_GAME, _STR_DELETE);
    }

    gameMenuCurrent = gameMenu;
}

void menuInitAppMenu(void)
{
    if (appMenu)
        submenuDestroy(&appMenu);

    // initialize the menu
    submenuAppendItem(&appMenu, -1, NULL, 0, _STR_RENAME);
    submenuAppendItem(&appMenu, -1, NULL, 1, _STR_DELETE);

    appMenuCurrent = appMenu;
}

// -------------------------------------------------------------------------------------------
// ---------------------------------------- Menu manipulation --------------------------------
// -------------------------------------------------------------------------------------------
void menuInit()
{
    menu = NULL;
    selected_item = NULL;
    itemConfigId = -1;
    itemConfig = NULL;
    mainMenu = NULL;
    mainMenuCurrent = NULL;
    gameMenu = NULL;
    gameMenuCurrent = NULL;
    appMenu = NULL;
    appMenuCurrent = NULL;
    menuInitMainMenu();

    menuSema.init_count = 1;
    menuSema.max_count = 1;
    menuSema.option = 0;
    menuSemaId = CreateSema(&menuSema);
    if (menuListSemaId < 0) {
        menuListSemaId = sbCreateSemaphore();
    }
}

void menuEnd()
{
    // destroy menu
    menu_list_t *cur = menu;

    while (cur) {
        menu_list_t *td = cur;
        cur = cur->next;

        if (td->item)
            submenuDestroy(&(td->item->submenu));

        menuRemoveHints(td->item);

        free(td);
    }

    submenuDestroy(&mainMenu);
    submenuDestroy(&gameMenu);
    submenuDestroy(&appMenu);

    if (itemConfig) {
        configFree(itemConfig);
        itemConfig = NULL;
    }

    DeleteSema(menuSemaId);
    DeleteSema(menuListSemaId);
    menuListSemaId = -1;
}

static menu_list_t *AllocMenuItem(menu_item_t *item)
{
    menu_list_t *it;

    it = malloc(sizeof(menu_list_t));

    it->prev = NULL;
    it->next = NULL;
    it->item = item;

    return it;
}

void menuAppendItem(menu_item_t *item)
{
    assert(item);

    WaitSema(menuListSemaId);

    if (menu == NULL) {
        menu = AllocMenuItem(item);
        selected_item = menu;
    } else {
        menu_list_t *cur = menu;

        // traverse till the end
        while (cur->next)
            cur = cur->next;

        // create new item
        menu_list_t *newitem = AllocMenuItem(item);

        // link
        cur->next = newitem;
        newitem->prev = cur;
    }

    SignalSema(menuListSemaId);
}

static void refreshMenuPosition(void)
{
    // Find the first menu in the list that is visible and set it as the active menu.
    if (menu == NULL)
        return;

    menu_list_t *cur = menu;
    while (cur->item->visible == 0 && cur->next)
        cur = cur->next;

    if (cur->item->visible == 0) {
        // No visible menu was found, just set the current menu to the first one in the list.
        selected_item = menu;
    } else
        selected_item = cur;
}

void submenuRebuildCache(submenu_list_t *submenu)
{
    while (submenu) {
        if (submenu->item.cache_id)
            free(submenu->item.cache_id);
        if (submenu->item.cache_uid)
            free(submenu->item.cache_uid);

        int size = gTheme->gameCacheCount * sizeof(int);
        submenu->item.cache_id = malloc(size);
        memset(submenu->item.cache_id, -1, size);
        submenu->item.cache_uid = malloc(size);
        memset(submenu->item.cache_uid, -1, size);

        submenu = submenu->next;
    }
}

static submenu_list_t *submenuAllocItem(int icon_id, char *text, int id, int text_id)
{
    submenu_list_t *it = (submenu_list_t *)malloc(sizeof(submenu_list_t));
    char *textCopy = NULL;

    if (text != NULL) {
        textCopy = (char *)malloc(strlen(text) + 1);
        if (textCopy != NULL)
            strcpy(textCopy, text);
    }

    it->prev = NULL;
    it->next = NULL;
    it->item.icon_id = icon_id;
    it->item.text = textCopy;
    it->item.text_id = text_id;
    it->item.id = id;
    it->item.cache_id = NULL;
    it->item.cache_uid = NULL;
    submenuRebuildCache(it);

    return it;
}

submenu_list_t *submenuAppendItem(submenu_list_t **submenu, int icon_id, char *text, int id, int text_id)
{
    if (*submenu == NULL) {
        *submenu = submenuAllocItem(icon_id, text, id, text_id);
        return *submenu;
    }

    submenu_list_t *cur = *submenu;

    // traverse till the end
    while (cur->next)
        cur = cur->next;

    // create new item
    submenu_list_t *newitem = submenuAllocItem(icon_id, text, id, text_id);

    // link
    cur->next = newitem;
    newitem->prev = cur;

    return newitem;
}

static void submenuDestroyItem(submenu_list_t *submenu)
{
    free(submenu->item.cache_id);
    free(submenu->item.cache_uid);
    free(submenu->item.text);

    free(submenu);
}

void submenuRemoveItem(submenu_list_t **submenu, int id)
{
    submenu_list_t *cur = *submenu;
    submenu_list_t *prev = NULL;

    while (cur) {
        if (cur->item.id == id) {
            submenu_list_t *next = cur->next;

            if (prev)
                prev->next = cur->next;

            if (*submenu == cur)
                *submenu = next;

            submenuDestroyItem(cur);

            cur = next;
        } else {
            prev = cur;
            cur = cur->next;
        }
    }
}

void submenuDestroy(submenu_list_t **submenu)
{
    // destroy sub menu
    submenu_list_t *cur = *submenu;

    while (cur) {
        submenu_list_t *td = cur;
        cur = cur->next;

        submenuDestroyItem(td);
    }

    *submenu = NULL;
}

void menuAddHint(menu_item_t *menu, int text_id, int icon_id)
{
    // allocate a new hint item
    menu_hint_item_t *hint = malloc(sizeof(menu_hint_item_t));

    hint->text_id = text_id;
    hint->icon_id = icon_id;
    hint->next = NULL;

    if (menu->hints) {
        menu_hint_item_t *top = menu->hints;

        // rewind to end
        for (; top->next; top = top->next)
            ;

        top->next = hint;
    } else {
        menu->hints = hint;
    }
}

void menuRemoveHints(menu_item_t *menu)
{
    while (menu->hints) {
        menu_hint_item_t *hint = menu->hints;
        menu->hints = hint->next;
        free(hint);
    }
}

char *menuItemGetText(menu_item_t *it)
{
    if (it->text_id >= 0)
        return _l(it->text_id);
    else
        return it->text;
}

char *submenuItemGetText(submenu_item_t *it)
{
    if (it->text_id >= 0)
        return _l(it->text_id);
    else
        return it->text;
}

static void swap(submenu_list_t *a, submenu_list_t *b)
{
    submenu_list_t *pa, *nb;
    pa = a->prev;
    nb = b->next;

    a->next = nb;
    b->prev = pa;
    b->next = a;
    a->prev = b;

    if (pa)
        pa->next = b;

    if (nb)
        nb->prev = a;
}

// Sorts the given submenu by comparing the on-screen titles
void submenuSort(submenu_list_t **submenu)
{
    // a simple bubblesort
    // *submenu = mergeSort(*submenu);
    submenu_list_t *head;
    int sorted = 0;

    if ((submenu == NULL) || (*submenu == NULL) || ((*submenu)->next == NULL))
        return;

    head = *submenu;

    while (!sorted) {
        sorted = 1;

        submenu_list_t *tip = head;

        while (tip->next) {
            submenu_list_t *nxt = tip->next;

            char *txt1 = submenuItemGetText(&tip->item);
            char *txt2 = submenuItemGetText(&nxt->item);

            int cmp = strcasecmp(txt1, txt2);

            if (cmp > 0) {
                swap(tip, nxt);

                if (tip == head)
                    head = nxt;

                sorted = 0;
            } else {
                tip = tip->next;
            }
        }
    }

    *submenu = head;
}

static int ps5MenuTitleMatchesAlpha(const char *title)
{
    extern int gPS5AlphaIdx;
    char firstChar;

    if (gPS5AlphaIdx <= 0)
        return 1;
    if (title == NULL || title[0] == '\0')
        return 0;

    firstChar = title[0];
    if (firstChar >= 'a' && firstChar <= 'z')
        firstChar -= 32;

    return firstChar >= 'A' && firstChar <= 'Z' && (firstChar - 'A' + 1) == gPS5AlphaIdx;
}

static int ps5MenuGameIsVisible(submenu_list_t *entry)
{
    item_list_t *support;
    int sourceId;
    opl_io_module_t *owner;
    int encodedItem;

    if (selected_item == NULL || selected_item->item == NULL || entry == NULL)
        return 0;

    support = (item_list_t *)selected_item->item->userdata;
    if (!oplResolveGameItem(entry->item.id, support, &support, &sourceId))
        return 0;

    if (support == NULL || !support->enabled || sourceId < 0)
        return 0;

    owner = (opl_io_module_t *)support->owner;
    if (owner == NULL)
        return 0;

    encodedItem = oplIsGameItemIdEncoded(entry->item.id);
    if (!encodedItem && owner->menuItem.visible == 0)
        return 0;

    if (support->itemGetCount != NULL && sourceId >= support->itemGetCount(support))
        return 0;

    return ps5MenuTitleMatchesAlpha(submenuItemGetText(&entry->item));
}

static submenu_list_t *ps5MenuFindVisibleGameByIndex(int targetIndex)
{
    submenu_list_t *cur;
    int index = 0;

    if (selected_item == NULL || selected_item->item == NULL || targetIndex < 0)
        return NULL;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            if (index == targetIndex)
                return cur;
            index++;
        }
        cur = cur->next;
    }

    return NULL;
}

static submenu_list_t *ps5MenuGetActionGame(void)
{
    submenu_list_t *cur;

    if (selected_item == NULL || selected_item->item == NULL)
        return NULL;

    if (ps5MenuGameIsVisible(selected_item->item->current))
        return selected_item->item->current;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            selected_item->item->current = cur;
            selected_item->item->pagestart = cur;
            return cur;
        }
        cur = cur->next;
    }

    return NULL;
}

static void ps5MenuMoveGame(int direction)
{
    submenu_list_t *cur;
    submenu_list_t *target;
    int visibleCount = 0;
    int currentIndex = -1;
    int targetIndex;
    int index = 0;

    if (selected_item == NULL || selected_item->item == NULL || selected_item->item->submenu == NULL)
        return;

    cur = selected_item->item->submenu;
    while (cur != NULL) {
        if (ps5MenuGameIsVisible(cur)) {
            if (cur == selected_item->item->current)
                currentIndex = index;
            visibleCount++;
            index++;
        }
        cur = cur->next;
    }

    if (visibleCount <= 0)
        return;

    if (currentIndex < 0) {
        targetIndex = direction > 0 ? 0 : visibleCount - 1;
    } else {
        targetIndex = currentIndex + (direction > 0 ? 1 : -1);
        if (targetIndex >= visibleCount)
            targetIndex = 0;
        else if (targetIndex < 0)
            targetIndex = visibleCount - 1;
    }

    target = ps5MenuFindVisibleGameByIndex(targetIndex);
    if (target == NULL || target == selected_item->item->current)
        return;

    selected_item->item->current = target;
    selected_item->item->pagestart = target;
    gPS5CarouselNavInterrupt = 4;
    sfxPlay(SFX_CURSOR);
}

static void menuNextH()
{
    struct menu_list *next = selected_item->next;
    while (next != NULL && next->item->visible == 0)
        next = next->next;

    // If we found a valid menu transition to it.
    if (next != NULL) {
        selected_item = next;
        itemConfigId = -1;
        sfxPlay(SFX_CURSOR);
    }
}

static void menuPrevH()
{
    struct menu_list *prev = selected_item->prev;
    while (prev != NULL && prev->item->visible == 0)
        prev = prev->prev;

    if (prev != NULL) {
        selected_item = prev;
        itemConfigId = -1;
        sfxPlay(SFX_CURSOR);
    }
}

static void menuFirstPage()
{
    submenu_list_t *cur = selected_item->item->current;
    if (cur) {
        if (cur->prev) {
            sfxPlay(SFX_CURSOR);
        }

        selected_item->item->current = selected_item->item->submenu;
        selected_item->item->pagestart = selected_item->item->current;
    }
}

static void menuLastPage()
{
    submenu_list_t *cur = selected_item->item->current;
    if (cur) {
        if (cur->next) {
            sfxPlay(SFX_CURSOR);
        }
        while (cur->next)
            cur = cur->next; // go to end

        selected_item->item->current = cur;

        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems;
        while (--itms && cur->prev) // and move back to have a full page
            cur = cur->prev;

        selected_item->item->pagestart = cur;
    }
}

static void menuNextV()
{
    submenu_list_t *cur = selected_item->item->current;

    if (cur && cur->next) {
        selected_item->item->current = cur->next;
        sfxPlay(SFX_CURSOR);

        // if the current item is beyond the page start, move the page start one page down
        cur = selected_item->item->pagestart;
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        while (--itms && cur)
            if (selected_item->item->current == cur)
                return;
            else
                cur = cur->next;

        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to start
        menuFirstPage();
    }
}

static void menuPrevV()
{
    submenu_list_t *cur = selected_item->item->current;

    if (cur && cur->prev) {
        selected_item->item->current = cur->prev;
        sfxPlay(SFX_CURSOR);

        // if the current item is on the page start, move the page start one page up
        if (selected_item->item->pagestart == cur) {
            int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1; // +1 because the selection will move as well
            while (--itms && selected_item->item->pagestart->prev)
                selected_item->item->pagestart = selected_item->item->pagestart->prev;
        }
    } else { // wrap to end
        menuLastPage();
    }
}

static void menuNextPage()
{
    submenu_list_t *cur = selected_item->item->pagestart;

    if (cur && cur->next) {
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        sfxPlay(SFX_CURSOR);

        while (--itms && cur->next)
            cur = cur->next;

        selected_item->item->current = cur;
        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to start
        menuFirstPage();
    }
}

static void menuPrevPage()
{
    submenu_list_t *cur = selected_item->item->pagestart;

    if (cur && cur->prev) {
        int itms = ((items_list_t *)gTheme->itemsList->extended)->displayedItems + 1;
        sfxPlay(SFX_CURSOR);

        while (--itms && cur->prev)
            cur = cur->prev;

        selected_item->item->current = cur;
        selected_item->item->pagestart = selected_item->item->current;
    } else { // wrap to end
        menuLastPage();
    }
}

void menuSetSelectedItem(menu_item_t *item)
{
    menu_list_t *itm = menu;

    while (itm) {
        if (itm->item == item) {
            selected_item = itm;
            return;
        }

        itm = itm->next;
    }
}

void menuRenderMenu()
{
    guiDrawBGPlasma();

    if (!mainMenu)
        return;

    // draw the animated menu
    if (!mainMenuCurrent)
        mainMenuCurrent = mainMenu;

    submenu_list_t *it = mainMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == mainMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position
    for (it = mainMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
        if (cp == (MENU_ABOUT - 1))
            y += spacing / 2;
    }

    // hints
    guiDrawSubMenuHints();
}

int menuSetParentalLockCheckState(int enabled)
{
    int wasEnabled;

    wasEnabled = parentalLockCheckEnabled;
    parentalLockCheckEnabled = enabled ? 1 : 0;

    return wasEnabled;
}

int menuCheckParentalLock(void)
{
    const char *parentalLockPassword;
    char password[CONFIG_KEY_VALUE_LEN];
    int result;

    result = 0; // Default to unlocked.
    if (parentalLockCheckEnabled) {
        config_set_t *configOPL = configGetByType(CONFIG_OPL);

        // Prompt for password, only if one was set.
        if (configGetStr(configOPL, CONFIG_OPL_PARENTAL_LOCK_PWD, &parentalLockPassword) && (parentalLockPassword[0] != '\0')) {
            password[0] = '\0';
            if (diaShowKeyb(password, CONFIG_KEY_VALUE_LEN, 1, _l(_STR_PARENLOCK_ENTER_PASSWORD_TITLE))) {
                if (strncmp(parentalLockPassword, password, CONFIG_KEY_VALUE_LEN) == 0) {
                    result = 0;
                    parentalLockCheckEnabled = 0; // Stop asking for the password.
                } else if (strncmp(OPL_PARENTAL_LOCK_MASTER_PASS, password, CONFIG_KEY_VALUE_LEN) == 0) {
                    guiMsgBox(_l(_STR_PARENLOCK_DISABLE_WARNING), 0, NULL);

                    configRemoveKey(configOPL, CONFIG_OPL_PARENTAL_LOCK_PWD);
                    saveConfig(CONFIG_OPL, 1);

                    result = 0;
                    parentalLockCheckEnabled = 0; // Stop asking for the password.
                } else {
                    guiMsgBox(_l(_STR_PARENLOCK_PASSWORD_INCORRECT), 0, NULL);
                    result = EACCES;
                }
            } else // User aborted.
                result = EACCES;
        }
    }

    return result;
}

int gPS5SavedVMode = -1;
int gPS5SavedGameGSM = PS5_GSM_SEL_OFF;
int gPS5TempGameGSM = PS5_GSM_SEL_OFF;
int gPS5SavedUiSkin = -1;
int gPS5TempUiSkin = PS5_SKIN_PERSONA5;
int gPS5SavedUISound = -1;
int gPS5TempUISound = 1;
int gPS5SavedShowCoverImages = -1;
int gPS5TempShowCoverImages = 1;
int gPS5SavedShowGamesLogo = -1;
int gPS5TempShowGamesLogo = 1;
int gPS5SavedSortMode = -1;
int gPS5TempSortMode = 1;
int gPS5SavedSelectButton = -1;
int gPS5TempSelectButton = KEY_CIRCLE;
int gPS5SavedControllerType = -1;
int gPS5TempControllerType = 0;
int gPS5SavedPortMode = -1;
int gPS5TempPortMode = 0;
int gPS5SavedRemapPreset = -1;
int gPS5TempRemapPreset = 0;
unsigned int gPS5SavedRemapLo = PAD_REMAP_IDENTITY_LO;
unsigned int gPS5SavedRemapHi = PAD_REMAP_IDENTITY_HI;
unsigned int gPS5TempRemapLo = PAD_REMAP_IDENTITY_LO;
unsigned int gPS5TempRemapHi = PAD_REMAP_IDENTITY_HI;
int gPS5RemapOverlayVisible = 0;
int gPS5RemapOverlaySel = 0;
int gPS5BtManagerVisible = 0;
int gPS5BtManagerSel = 0;
char gPS5BtManagerDongle[96] = "Dongle: Not detected";
char gPS5BtManagerPaired[96] = "Paired: None";
char gPS5BtManagerStatus[128] = "Put BT pad in pairing mode and press Scan.";
int gPS5BtScanScanning = 0;
int gPS5BtScanCount = 0;
char gPS5BtScanLabels[6][64];
static u8 gPS5BtScanAddrs[6][6];
static unsigned int gPS5BtLastPollFrame = 0;

int gPS5FmcbOverlayVisible = 0;
int gPS5FmcbOverlaySel = 0;
int gPS5FmcbSlot = -1;
int gPS5FmcbEnabled = 0;
int gPS5FmcbHasBackup = 0;
int gPS5FmcbBootIsUsb = 0;
int gPS5FmcbUsbCnfWarn = 0;
char gPS5FmcbCnfPath[64] = "";
static char gPS5FmcbBakPath[72] = "";
char gPS5FmcbBootElf[256] = "";
char gPS5FmcbCurrentE1[256] = "";
char gPS5FmcbStatus[160] = "Configure FreeMcBoot auto-boot.";
static char gPS5FmcbReadBuf[32768];
static char gPS5FmcbWriteBuf[32768];

static int ps5FmcbFileExists(const char *path)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    close(fd);
    return 1;
}

static int ps5FmcbReadAll(const char *path, char *buf, int bufSize)
{
    int fd, total = 0, r;

    if (path == NULL || buf == NULL || bufSize <= 1)
        return -1;

    fd = open(path, O_RDONLY);
    if (fd < 0)
        return -1;

    while (total < bufSize - 1) {
        r = read(fd, buf + total, bufSize - 1 - total);
        if (r <= 0)
            break;
        total += r;
    }

    if (total == bufSize - 1) {
        char extra;
        if (read(fd, &extra, 1) > 0) {
            close(fd);
            buf[0] = '\0';
            return -2;
        }
    }

    close(fd);
    buf[total] = '\0';
    return total;
}

static int ps5FmcbWriteAll(const char *path, const char *data, int len)
{
    int fd, written = 0, w;

    if (path == NULL || data == NULL || len <= 0)
        return 0;

    fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return 0;

    while (written < len) {
        w = write(fd, data + written, len - written);
        if (w <= 0) {
            close(fd);
            return 0;
        }
        written += w;
    }

    close(fd);
    return 1;
}

static void ps5FmcbProbe(void)
{
    int len;

    gPS5FmcbSlot = -1;
    gPS5FmcbEnabled = 0;
    gPS5FmcbHasBackup = 0;
    gPS5FmcbBootIsUsb = 0;
    gPS5FmcbCnfPath[0] = '\0';
    gPS5FmcbBakPath[0] = '\0';
    gPS5FmcbCurrentE1[0] = '\0';

    fmcbNormalizeBootPath(gBootPath, gPS5FmcbBootElf, sizeof(gPS5FmcbBootElf), &gPS5FmcbBootIsUsb);
    gPS5FmcbUsbCnfWarn = ps5FmcbFileExists("mass0:/SYS-CONF/FREEMCB.CNF") || ps5FmcbFileExists("mass0:/FREEMCB.CNF");

    if (ps5FmcbFileExists("mc0:/SYS-CONF/FREEMCB.CNF")) {
        gPS5FmcbSlot = 0;
        snprintf(gPS5FmcbCnfPath, sizeof(gPS5FmcbCnfPath), "mc0:/SYS-CONF/FREEMCB.CNF");
        snprintf(gPS5FmcbBakPath, sizeof(gPS5FmcbBakPath), "mc0:/SYS-CONF/FREEMCB.CNF.BAK");
    } else if (ps5FmcbFileExists("mc1:/SYS-CONF/FREEMCB.CNF")) {
        gPS5FmcbSlot = 1;
        snprintf(gPS5FmcbCnfPath, sizeof(gPS5FmcbCnfPath), "mc1:/SYS-CONF/FREEMCB.CNF");
        snprintf(gPS5FmcbBakPath, sizeof(gPS5FmcbBakPath), "mc1:/SYS-CONF/FREEMCB.CNF.BAK");
    }

    if (gPS5FmcbSlot < 0) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "FREEMCB.CNF not found on mc0 or mc1.");
        return;
    }

    gPS5FmcbHasBackup = ps5FmcbFileExists(gPS5FmcbBakPath);
    len = ps5FmcbReadAll(gPS5FmcbCnfPath, gPS5FmcbReadBuf, sizeof(gPS5FmcbReadBuf));
    if (len < 0) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Failed to read %s", gPS5FmcbCnfPath);
        return;
    }

    fmcbExtractKeyValue(gPS5FmcbReadBuf, "LK_Auto_E1", gPS5FmcbCurrentE1, sizeof(gPS5FmcbCurrentE1));
    if (gPS5FmcbBootElf[0] != '\0' && fmcbStrCaseEq(gPS5FmcbCurrentE1, gPS5FmcbBootElf))
        gPS5FmcbEnabled = 1;

    if (gPS5FmcbBootElf[0] == '\0') {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Unsupported boot ELF: %s", gBootPath[0] ? gBootPath : "(unknown)");
    } else if (gPS5FmcbUsbCnfWarn) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Note: FREEMCB.CNF also exists on USB (may override MC).");
    } else if (gPS5FmcbEnabled) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Active! Boots %s (fallback: OSDSYS).", gPS5FmcbBootElf);
    } else {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Ready. Fallback without USB: OSDSYS.");
    }
}

static void ps5FmcbApply(int action)
{
    int srcLen, outLen;

    if (gPS5FmcbSlot < 0) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Error: FREEMCB.CNF not found on mc0 or mc1.");
        return;
    }

    if (action == 2) {
        if (!gPS5FmcbHasBackup) {
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "No backup file (FREEMCB.CNF.BAK) found.");
            return;
        }
        srcLen = ps5FmcbReadAll(gPS5FmcbBakPath, gPS5FmcbReadBuf, sizeof(gPS5FmcbReadBuf));
        if (srcLen <= 0 || !ps5FmcbWriteAll(gPS5FmcbCnfPath, gPS5FmcbReadBuf, srcLen)) {
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Failed to restore backup to Memory Card.");
            return;
        }
        ps5FmcbProbe();
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Restored original FREEMCB.CNF from backup.");
        return;
    }

    if (action == 1 && gPS5FmcbBootElf[0] == '\0') {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Cannot enable: launch PS2L from USB or MC first.");
        return;
    }

    srcLen = ps5FmcbReadAll(gPS5FmcbCnfPath, gPS5FmcbReadBuf, sizeof(gPS5FmcbReadBuf));
    if (srcLen <= 0) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Failed to read %s", gPS5FmcbCnfPath);
        return;
    }

    /* Create one-time backup of original FREEMCB.CNF before first edit */
    if (!ps5FmcbFileExists(gPS5FmcbBakPath)) {
        if (!ps5FmcbWriteAll(gPS5FmcbBakPath, gPS5FmcbReadBuf, srcLen)) {
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Failed creating backup (check MC free space).");
            return;
        }
    }

    outLen = fmcbBuildUpdatedCnf(gPS5FmcbReadBuf, action == 1, gPS5FmcbBootElf, gPS5FmcbWriteBuf, sizeof(gPS5FmcbWriteBuf));
    if (outLen <= 0) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Failed updating FREEMCB.CNF (file too large).");
        return;
    }

    if (!ps5FmcbWriteAll(gPS5FmcbCnfPath, gPS5FmcbWriteBuf, outLen)) {
        snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Write error on %s", gPS5FmcbCnfPath);
        return;
    }

    ps5FmcbProbe();
    if (action == 1) {
        if (gPS5FmcbEnabled)
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Saved! Auto-boots %s (fallback: OSDSYS).", gPS5FmcbBootElf);
        else
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Verification failed after writing FREEMCB.CNF.");
    } else {
        if (fmcbStrCaseEq(gPS5FmcbCurrentE1, "OSDSYS"))
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Disabled! FreeMcBoot now boots to OSDSYS.");
        else
            snprintf(gPS5FmcbStatus, sizeof(gPS5FmcbStatus), "Verification failed after disabling Auto-Boot.");
    }
}
int gPS5ControllerLogVisible = 0;
int gPS5ControllerLogStep = 0;
int gPS5ControllerLogCaptured = 0;
int gPS5ControllerLogNavTestEnabled = 0;
unsigned int gPS5ControllerLogBridgePadData = 0;
int gPS5XboxNavEnabled = 0;
unsigned int gPS5XboxNavPadData = 0;
char gPS5ControllerLogDevice[96] = "DEVICE: not detected";
char gPS5ControllerLogLatest[192] = "Latest: no report";
char gPS5ControllerLogPressed[128] = "Pressed: no input found";
char gPS5ControllerLogBridge[128] = "Bridge: no valid input packet";
char gPS5ControllerLogRaw[160] = "Raw: no input";
char gPS5ControllerLogDs2[160] = "DS2: no data";
char gPS5ControllerLogStatus[96] = "Cross: capture  Square: save  Triangle: nav test  Circle: close";
char gPS5ControllerLogLines[20][192];
int gPS5UdpfsSettingsSel = 0;
int gPS5TempUdpfsEnabled = 0;
char gPS5TempUdpfsIp[16] = "192.168.1.10";
char gPS5TempUdpfsPrefix[32] = "";
volatile int gPS5UdpfsUiLoading = 0;

volatile int gPS5AppsLoading = 0;
int gPS5AppsScanned = 0;
int gPS5AppsSelected = 0;
int gPS5AppsItemCount = 0;
int gPS5AppsGroupCount = 0;
ps5_app_item_t gPS5Apps[PS5_APPS_MAX_ITEMS];
ps5_app_group_t gPS5AppGroups[PS5_APPS_MAX_GROUPS];
static volatile int gPS5AppsScanQueued = 0;

static void ps5CheckUdpfsConnectionTask(void);
static void ps5ApplyUdpfsSettingsTask(void);
int gPS5UdpfsCheckDialogState = 0; // 0 = hidden, 1 = testing, 2 = success, 3 = error
char gPS5UdpfsCheckDialogMessage[256] = "";
static int gPS5UdpfsCheckResult = 0;

extern int bdmIsDeviceLoading(void);

static const char *ps5ControllerLogSteps[] = {
    "IDLE",
    "DPAD_UP",
    "DPAD_DOWN",
    "DPAD_LEFT",
    "DPAD_RIGHT",
    "A_OR_CROSS",
    "B_OR_CIRCLE",
    "X_OR_SQUARE",
    "Y_OR_TRIANGLE",
    "LB_L1",
    "RB_R1",
    "LT_L2",
    "RT_R2",
    "VIEW_SELECT",
    "MENU_START",
    "L3",
    "R3",
    "LEFT_STICK_MOVE",
    "RIGHT_STICK_MOVE",
    NULL};

#define XBOXUSB_BIND_RPC_ID 0x18E38791
#define XBOXUSB_GET_RAW     1
#define XBOXUSB_GET_DATA    2

static SifRpcClientData_t gXboxUsbRpc;
static u8 gXboxUsbRpcReady = 0;
static u8 gXboxUsbRpcBuf[72] __attribute__((aligned(64)));
static u8 gXboxUsbDataRpcBuf[18] __attribute__((aligned(64)));

static int ps5BindXboxUsbRpc(void)
{
#ifdef PADEMU
    int retries;

    if (gXboxUsbRpcReady)
        return 1;

    memset(&gXboxUsbRpc, 0, sizeof(gXboxUsbRpc));
    for (retries = 0; retries < 8; retries++) {
        if (SifBindRpc(&gXboxUsbRpc, XBOXUSB_BIND_RPC_ID, 0) >= 0 && gXboxUsbRpc.server != NULL) {
            gXboxUsbRpcReady = 1;
            return 1;
        }
        nopdelay();
    }
#endif

    return 0;
}

static int ps5GetXboxUsbRawReport(u8 *raw)
{
#ifdef PADEMU
    if (!ps5BindXboxUsbRpc())
        return 0;

    memset(gXboxUsbRpcBuf, 0, sizeof(gXboxUsbRpcBuf));
    if (SifCallRpc(&gXboxUsbRpc, XBOXUSB_GET_RAW, 0, gXboxUsbRpcBuf, 1, gXboxUsbRpcBuf, sizeof(gXboxUsbRpcBuf), NULL, NULL) != 0)
        return 0;

    memcpy(raw, gXboxUsbRpcBuf, sizeof(gXboxUsbRpcBuf));
    return 1;
#else
    return 0;
#endif
}

static int ps5GetXboxUsbDs2Report(u8 *ds2)
{
#ifdef PADEMU
    if (!ps5BindXboxUsbRpc())
        return 0;

    memset(gXboxUsbDataRpcBuf, 0, sizeof(gXboxUsbDataRpcBuf));
    if (SifCallRpc(&gXboxUsbRpc, XBOXUSB_GET_DATA, 0, gXboxUsbDataRpcBuf, 1, gXboxUsbDataRpcBuf, sizeof(gXboxUsbDataRpcBuf), NULL, NULL) != 0)
        return 0;

    memcpy(ds2, gXboxUsbDataRpcBuf, sizeof(gXboxUsbDataRpcBuf));
    return 1;
#else
    return 0;
#endif
}

#define PS5_APPS_MC_BATCH_SIZE  64
#define PS5_APPS_SCAN_QUEUE_MAX 128

typedef struct
{
    char path[PS5_APPS_PATH_MAX];
    int depth;
} ps5_apps_queue_item_t;

static sceMcTblGetDir gPS5McDirTable[PS5_APPS_MC_BATCH_SIZE] __attribute__((aligned(64)));
static ps5_apps_queue_item_t gPS5AppsScanQueue[PS5_APPS_SCAN_QUEUE_MAX];

static int ps5AppsFindOrAddGroup(const char *title)
{
    int i;

    for (i = 0; i < gPS5AppsGroupCount; i++) {
        if (strcmp(gPS5AppGroups[i].title, title) == 0)
            return i;
    }

    if (gPS5AppsGroupCount >= PS5_APPS_MAX_GROUPS)
        return -1;

    i = gPS5AppsGroupCount++;
    memset(&gPS5AppGroups[i], 0, sizeof(gPS5AppGroups[i]));
    strncpy(gPS5AppGroups[i].title, title, sizeof(gPS5AppGroups[i].title) - 1);
    return i;
}

static void ps5AppsAddItem(int group, const char *path)
{
    ps5_app_item_t *app;
    int i;

    if (group < 0 || gPS5AppsItemCount >= PS5_APPS_MAX_ITEMS || path == NULL || path[0] == '\0')
        return;

    for (i = 0; i < gPS5AppsItemCount; i++) {
        if (strcmp(gPS5Apps[i].path, path) == 0)
            return;
    }

    app = &gPS5Apps[gPS5AppsItemCount++];
    memset(app, 0, sizeof(*app));
    strncpy(app->path, path, sizeof(app->path) - 1);
    ps5AppsFormatDisplayName(app->name, sizeof(app->name), path);
    app->group = group;
    gPS5AppGroups[group].count++;
}

static void ps5AppsScanMemoryCard(const char *title, int port)
{
    int mcType = 0, mcFree = 0, format = 0, ret = 0;
    int head = 0, tail = 0;
    int group = -1;

    mcGetInfo(port, 0, &mcType, &mcFree, &format);
    mcSync(0, NULL, &ret);
    if (ret == sceMcResChangedCard) {
        mcGetInfo(port, 0, &mcType, &mcFree, &format);
        mcSync(0, NULL, &ret);
    }

    if ((ret != sceMcResSucceed && ret != sceMcResChangedCard) ||
        mcType != sceMcTypePS2 || format != MC_FORMATTED)
        return;

    gPS5AppsScanQueue[0].path[0] = '\0';
    gPS5AppsScanQueue[0].depth = 0;
    tail = 1;

    while (head < tail && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
        char curRel[PS5_APPS_PATH_MAX];
        char pattern[PS5_APPS_PATH_MAX];
        int curDepth = gPS5AppsScanQueue[head].depth;
        unsigned int mode = 0;

        strncpy(curRel, gPS5AppsScanQueue[head].path, sizeof(curRel) - 1);
        curRel[sizeof(curRel) - 1] = '\0';
        head++;

        if (curDepth > PS5_APPS_SCAN_MAX_DEPTH)
            continue;

        if (!ps5AppsMcBuildPattern(pattern, sizeof(pattern), curRel))
            continue;

        while (gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
            int i;

            mcGetDir(port, 0, pattern, mode, PS5_APPS_MC_BATCH_SIZE, gPS5McDirTable);
            mcSync(0, NULL, &ret);
            if (ret <= 0)
                break;

            for (i = 0; i < ret && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS; i++) {
                char entryName[33];
                char childRel[PS5_APPS_PATH_MAX];

                ps5AppsMcCopyEntryName(entryName, gPS5McDirTable[i].EntryName);
                if (entryName[0] == '\0' || strcmp(entryName, ".") == 0 || strcmp(entryName, "..") == 0)
                    continue;

                if (!ps5AppsMcBuildChildRelPath(childRel, sizeof(childRel), curRel, entryName))
                    continue;

                if (ps5AppsMcIsSubdir(gPS5McDirTable[i].AttrFile)) {
                    if (curDepth + 1 <= PS5_APPS_SCAN_MAX_DEPTH && tail < PS5_APPS_SCAN_QUEUE_MAX) {
                        strncpy(gPS5AppsScanQueue[tail].path, childRel, sizeof(gPS5AppsScanQueue[tail].path) - 1);
                        gPS5AppsScanQueue[tail].path[sizeof(gPS5AppsScanQueue[tail].path) - 1] = '\0';
                        gPS5AppsScanQueue[tail].depth = curDepth + 1;
                        tail++;
                    }
                } else if (ps5AppsNameEndsWithElf(entryName)) {
                    char fullPath[PS5_APPS_PATH_MAX];

                    if (ps5AppsMcBuildFullPath(fullPath, sizeof(fullPath), port, childRel)) {
                        if (group < 0)
                            group = ps5AppsFindOrAddGroup(title);
                        if (group >= 0)
                            ps5AppsAddItem(group, fullPath);
                    }
                }
            }

            if (ret < PS5_APPS_MC_BATCH_SIZE)
                break;
            mode = 1;
        }
    }
}

static void ps5AppsScanRoot(const char *title, const char *root)
{
    int head = 0, tail = 0;
    int group = -1;

    if (root == NULL || root[0] == '\0')
        return;

    strncpy(gPS5AppsScanQueue[0].path, root, sizeof(gPS5AppsScanQueue[0].path) - 1);
    gPS5AppsScanQueue[0].path[sizeof(gPS5AppsScanQueue[0].path) - 1] = '\0';
    gPS5AppsScanQueue[0].depth = 0;
    tail = 1;

    while (head < tail && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
        char curDir[PS5_APPS_PATH_MAX];
        int curDepth = gPS5AppsScanQueue[head].depth;
        DIR *dir;
        struct dirent *entry;

        strncpy(curDir, gPS5AppsScanQueue[head].path, sizeof(curDir) - 1);
        curDir[sizeof(curDir) - 1] = '\0';
        head++;

        if (curDepth > PS5_APPS_SCAN_MAX_DEPTH)
            continue;

        dir = opendir(curDir);
        if (dir == NULL)
            continue;

        while ((entry = readdir(dir)) != NULL && gPS5AppsItemCount < PS5_APPS_MAX_ITEMS) {
            char path[PS5_APPS_PATH_MAX];
            int isDir;

            if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
                continue;

            ps5AppsJoinPath(path, sizeof(path), curDir, entry->d_name);

            isDir = (entry->d_type == DT_DIR);
            if (!isDir && entry->d_type == 0) {
                struct stat st;
                if (stat(path, &st) == 0 && S_ISDIR(st.st_mode))
                    isDir = 1;
            }

            if (isDir) {
                if (curDepth + 1 <= PS5_APPS_SCAN_MAX_DEPTH && tail < PS5_APPS_SCAN_QUEUE_MAX) {
                    strncpy(gPS5AppsScanQueue[tail].path, path, sizeof(gPS5AppsScanQueue[tail].path) - 1);
                    gPS5AppsScanQueue[tail].path[sizeof(gPS5AppsScanQueue[tail].path) - 1] = '\0';
                    gPS5AppsScanQueue[tail].depth = curDepth + 1;
                    tail++;
                }
            } else if (ps5AppsNameEndsWithElf(entry->d_name)) {
                if (group < 0)
                    group = ps5AppsFindOrAddGroup(title);
                if (group >= 0)
                    ps5AppsAddItem(group, path);
            }
        }

        closedir(dir);
    }
}

static const char *ps5AppsBdmDeviceLabel(item_list_t *support)
{
    bdm_device_data_t *bdmData;

    if (support == NULL || support->priv == NULL)
        return "USB";

    bdmData = (bdm_device_data_t *)support->priv;
    switch (bdmData->bdmDeviceType) {
        case BDM_TYPE_SDC:
            return "MX4SIO";
        case BDM_TYPE_ATA:
            return "Internal HDD";
        case BDM_TYPE_ILINK:
            return "iLink";
        case BDM_TYPE_USB:
        default:
            return "USB";
    }
}

static void ps5AppsScanTask(void)
{
    int i;

    gPS5AppsLoading = 1;
    gPS5AppsScanned = 1;
    gPS5AppsItemCount = 0;
    gPS5AppsGroupCount = 0;
    gPS5AppsSelected = 0;
    memset(gPS5Apps, 0, sizeof(gPS5Apps));
    memset(gPS5AppGroups, 0, sizeof(gPS5AppGroups));

    ps5AppsScanMemoryCard("Memory Card 1", 0);
    ps5AppsScanMemoryCard("Memory Card 2", 1);

    for (i = 0; i < MAX_BDM_DEVICES; i++) {
        item_list_t *support = bdmGetDeviceObject(i);
        char root[16];

        snprintf(root, sizeof(root), "mass%d:/", i);
        if (support != NULL && support->enabled)
            ps5AppsScanRoot(ps5AppsBdmDeviceLabel(support), root);
        else
            ps5AppsScanRoot("USB", root);
    }

    ps5AppsScanRoot("Internal HDD", "pfs0:");

    if (gPS5AppsSelected >= gPS5AppsItemCount)
        gPS5AppsSelected = gPS5AppsItemCount > 0 ? gPS5AppsItemCount - 1 : 0;

    gPS5AppsLoading = 0;
    gPS5AppsScanQueued = 0;
}

void ps5QueueAppsScan(int force)
{
    if (gPS5AppsLoading || gPS5AppsScanQueued)
        return;

    if (!force && gPS5AppsScanned)
        return;

    gPS5AppsScanQueued = 1;
    gPS5AppsLoading = 1;
    if (ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5AppsScanTask) < 0) {
        gPS5AppsLoading = 0;
        gPS5AppsScanQueued = 0;
    }
}

void ps5LaunchSelectedApp(void)
{
    if (gPS5AppsLoading || gPS5AppsItemCount <= 0 || gPS5AppsSelected < 0 || gPS5AppsSelected >= gPS5AppsItemCount)
        return;

    ps5DrawAppLaunchTransition();
    sysExecElf(gPS5Apps[gPS5AppsSelected].path);
}

static void ps5FormatControllerBytes(char *dst, int dstSize, const u8 *data, int len)
{
    int i;
    int pos = 0;

    dst[0] = '\0';
    if (len > 64)
        len = 64;

    for (i = 0; i < len && pos < dstSize - 4; i++)
        pos += snprintf(dst + pos, dstSize - pos, "%02X%s", data[i], i == len - 1 ? "" : " ");
}

static int ps5ReadControllerRaw(u8 *raw)
{
    if (ps5GetXboxUsbRawReport(raw)) {
        unsigned int vid = raw[0] | (raw[1] << 8);
        unsigned int pid = raw[2] | (raw[3] << 8);
        unsigned int status = raw[4];
        unsigned int reportLen = raw[5];
        unsigned int ep = raw[6];
        unsigned int packet = raw[7];
        char bytes[170];

        ps5FormatControllerBytes(bytes, sizeof(bytes), raw + 8, reportLen ? reportLen : 64);

        if (vid || pid)
            snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE VID=%04X PID=%04X STATUS=%02X EP_IN=%02X PACKET=%u REPORT_LEN=%u", vid, pid, status, ep, packet, reportLen);
        else
            snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE: not detected");

        snprintf(gPS5ControllerLogLatest, sizeof(gPS5ControllerLogLatest), "Latest: %s", bytes[0] ? bytes : "no report");
        return vid || pid || reportLen;
    }
    memset(raw, 0, 72);
    snprintf(gPS5ControllerLogDevice, sizeof(gPS5ControllerLogDevice), "DEVICE: Xbox USB logger not ready");
    snprintf(gPS5ControllerLogLatest, sizeof(gPS5ControllerLogLatest), "Latest: no report");
    return 0;
}

static void ps5AppendPressed(char *dst, int dstSize, int *first, const char *name)
{
    int len = strlen(dst);

    if (len >= dstSize - 2)
        return;

    snprintf(dst + len, dstSize - len, "%s%s", *first ? "" : " + ", name);
    *first = 0;
}

static void ps5UpdateControllerBridgeStatus(const u8 *data)
{
    unsigned int padData = 0;
    u16 lt, rt;
    int lx, ly;

    if (data[0] == 0x00 && data[1] == 0x14) {
        if (data[2] & 0x01)
            padData |= PAD_UP;
        if (data[2] & 0x02)
            padData |= PAD_DOWN;
        if (data[2] & 0x04)
            padData |= PAD_LEFT;
        if (data[2] & 0x08)
            padData |= PAD_RIGHT;
        if (data[2] & 0x10)
            padData |= PAD_START;
        if (data[2] & 0x20)
            padData |= PAD_SELECT;
        if (data[2] & 0x40)
            padData |= PAD_L3;
        if (data[2] & 0x80)
            padData |= PAD_R3;

        if (data[3] & 0x01)
            padData |= PAD_L1;
        if (data[3] & 0x02)
            padData |= PAD_R1;
        if (data[3] & 0x10)
            padData |= PAD_CROSS;
        if (data[3] & 0x20)
            padData |= PAD_CIRCLE;
        if (data[3] & 0x40)
            padData |= PAD_SQUARE;
        if (data[3] & 0x80)
            padData |= PAD_TRIANGLE;

        if (data[4] > 0)
            padData |= PAD_L2;
        if (data[5] > 0)
            padData |= PAD_R2;

        lx = (short)((data[7] << 8) | data[6]);
        ly = (short)((data[9] << 8) | data[8]);
        if (lx < -8192)
            padData |= PAD_LEFT;
        else if (lx > 8192)
            padData |= PAD_RIGHT;
        if (ly > 8192)
            padData |= PAD_UP;
        else if (ly < -8192)
            padData |= PAD_DOWN;

        gPS5ControllerLogBridgePadData = padData;
        if (!gPS5ControllerLogVisible)
            gPS5XboxNavPadData = padData;
        if (padData)
            snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: XInput paddata=0x%04X%s", padData & 0xFFFF, gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
        else
            snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: valid XInput packet, neutral%s", gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
        return;
    }

    if (data[0] != 0x20) {
        gPS5ControllerLogBridgePadData = 0;
        if (!gPS5ControllerLogVisible)
            gPS5XboxNavPadData = 0;
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: ignored non-input packet");
        return;
    }

    if (data[5] & 0x01)
        padData |= PAD_UP;
    if (data[5] & 0x02)
        padData |= PAD_DOWN;
    if (data[5] & 0x04)
        padData |= PAD_LEFT;
    if (data[5] & 0x08)
        padData |= PAD_RIGHT;
    if (data[5] & 0x10)
        padData |= PAD_L1;
    if (data[5] & 0x20)
        padData |= PAD_R1;
    if (data[5] & 0x40)
        padData |= PAD_L3;
    if (data[5] & 0x80)
        padData |= PAD_R3;

    if (data[4] & 0x04)
        padData |= PAD_START;
    if (data[4] & 0x08)
        padData |= PAD_SELECT;
    if (data[4] & 0x10)
        padData |= PAD_CROSS;
    if (data[4] & 0x20)
        padData |= PAD_CIRCLE;
    if (data[4] & 0x40)
        padData |= PAD_SQUARE;
    if (data[4] & 0x80)
        padData |= PAD_TRIANGLE;

    lt = data[6] | (data[7] << 8);
    rt = data[8] | (data[9] << 8);
    if (lt > 0)
        padData |= PAD_L2;
    if (rt > 0)
        padData |= PAD_R2;

    lx = (short)((data[11] << 8) | data[10]);
    ly = (short)((data[13] << 8) | data[12]);
    if (lx < -8192)
        padData |= PAD_LEFT;
    else if (lx > 8192)
        padData |= PAD_RIGHT;
    if (ly < -8192)
        padData |= PAD_UP;
    else if (ly > 8192)
        padData |= PAD_DOWN;

    gPS5ControllerLogBridgePadData = padData;
    if (!gPS5ControllerLogVisible)
        gPS5XboxNavPadData = padData;
    if (padData)
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: launcher paddata=0x%04X%s", padData & 0xFFFF, gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
    else
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: valid input packet, neutral%s", gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
}

static unsigned int ps5Ds2ReportToPadData(const u8 *ds2);

static void ps5UpdateControllerLiveStatus(void)
{
    u8 raw[72];
    u8 ds2[18];
    u8 *data;
    int first = 1;
    int hasSignal = 0;
    u16 lt, rt;
    int lx, ly, rx, ry;

    if (!ps5ReadControllerRaw(raw)) {
        gPS5ControllerLogBridgePadData = 0;
        if (!gPS5ControllerLogVisible)
            gPS5XboxNavPadData = 0;
        snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
        snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge: no raw report");
        snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: no input");
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: no data");
        return;
    }

    data = raw + 8;
    {
        unsigned int vid = raw[0] | (raw[1] << 8);
        unsigned int pid = raw[2] | (raw[3] << 8);
        int isXinput = ((raw[4] & 0x80) != 0) && data[0] == 0x00 && data[1] == 0x14;
        int isGip = !isXinput && data[0] == 0x20 && (raw[5] == 0 || raw[5] >= 18) &&
                    (((raw[4] & 0x10) != 0) || vid == 0x045E || (vid == 0x3537 && pid == 0x1012));

        if (isXinput || isGip)
            ps5UpdateControllerBridgeStatus(data);

        if (isXinput) {
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: ");
            if (data[2] & 0x01)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Up");
            if (data[2] & 0x02)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Down");
            if (data[2] & 0x04)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Left");
            if (data[2] & 0x08)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Right");
            if (data[2] & 0x10)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Start/Menu");
            if (data[2] & 0x20)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Select/View");
            if (data[2] & 0x40)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L3");
            if (data[2] & 0x80)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R3");
            if (data[3] & 0x01)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L1/LB");
            if (data[3] & 0x02)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R1/RB");
            if (data[3] & 0x04)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Xbox/Guide");
            if (data[3] & 0x10)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Cross/A");
            if (data[3] & 0x20)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Circle/B");
            if (data[3] & 0x40)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Square/X");
            if (data[3] & 0x80)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Triangle/Y");
            if (data[4] > 0)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L2/LT");
            if (data[5] > 0)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R2/RT");

            lx = (short)((data[7] << 8) | data[6]);
            ly = (short)((data[9] << 8) | data[8]);
            rx = (short)((data[11] << 8) | data[10]);
            ry = (short)((data[13] << 8) | data[12]);
            snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw(XInput): b2=%02X b3=%02X LT=%u RT=%u LX=%d LY=%d RX=%d RY=%d",
                     data[2], data[3], data[4], data[5], lx, ly, rx, ry);
            if (ps5GetXboxUsbDs2Report(ds2)) {
                u16 buttons = ds2[0] | (ds2[1] << 8);
                snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: btn=%04X LX=%u LY=%u RX=%u RY=%u L2=%u R2=%u",
                         buttons, ds2[4], ds2[5], ds2[2], ds2[3], ds2[16], ds2[17]);
            } else {
                snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: data not ready");
            }
            if (lx < -8192 || lx > 8192 || ly < -8192 || ly > 8192)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Left Stick");
            if (rx < -8192 || rx > 8192 || ry < -8192 || ry > 8192)
                ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Right Stick");
            if (first)
                snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
            return;
        }
        if (!isGip) {
            if ((raw[4] & 0x40) && ps5GetXboxUsbDs2Report(ds2)) {
                u16 buttons = ds2[0] | (ds2[1] << 8);
                unsigned int padData = ps5Ds2ReportToPadData(ds2);
                u16 pressed = (u16)(~buttons);
                snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: ");
                if (pressed & PAD_UP) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Up");
                if (pressed & PAD_DOWN) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Down");
                if (pressed & PAD_LEFT) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Left");
                if (pressed & PAD_RIGHT) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Right");
                if (pressed & PAD_CROSS) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Cross");
                if (pressed & PAD_CIRCLE) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Circle");
                if (pressed & PAD_SQUARE) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Square");
                if (pressed & PAD_TRIANGLE) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Triangle");
                if (pressed & PAD_L1) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L1");
                if (pressed & PAD_R1) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R1");
                if (pressed & PAD_L2) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L2");
                if (pressed & PAD_R2) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R2");
                if (pressed & PAD_SELECT) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Select");
                if (pressed & PAD_START) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Start");
                if (pressed & PAD_L3) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L3");
                if (pressed & PAD_R3) ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R3");
                if (first)
                    snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: neutral (DirectInput/HID)");
                gPS5ControllerLogBridgePadData = padData;
                snprintf(gPS5ControllerLogBridge, sizeof(gPS5ControllerLogBridge), "Bridge(DirectInput/HID): paddata=0x%04X%s", padData & 0xFFFF, gPS5ControllerLogNavTestEnabled ? " (nav on)" : "");
                snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw(DirectInput/HID): b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                         data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
                snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: btn=%04X LX=%u LY=%u RX=%u RY=%u L2=%u R2=%u",
                         buttons, ds2[4], ds2[5], ds2[2], ds2[3], ds2[16], ds2[17]);
                return;
            }
            if (data[0] || data[1] || data[2] || data[3])
                snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: non-input packet b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                         data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
            else
                snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
            snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: packet b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                     data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
            snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: waiting for input packet");
            return;
        }
    }

    snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: ");

    if (data[5] & 0x01)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Up");
    if (data[5] & 0x02)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Down");
    if (data[5] & 0x04)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Left");
    if (data[5] & 0x08)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Dpad Right");
    if (data[5] & 0x10)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L1/LB");
    if (data[5] & 0x20)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R1/RB");
    if (data[5] & 0x40)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L3");
    if (data[5] & 0x80)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R3");

    if (data[4] & 0x04)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Start/Menu");
    if (data[4] & 0x08)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Select/View");
    if (data[4] & 0x10)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Cross/A");
    if (data[4] & 0x20)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Circle/B");
    if (data[4] & 0x40)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Square/X");
    if (data[4] & 0x80)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Triangle/Y");

    lt = data[6] | (data[7] << 8);
    rt = data[8] | (data[9] << 8);
    if (lt > 0)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "L2/LT");
    if (rt > 0)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "R2/RT");

    lx = (short)((data[11] << 8) | data[10]);
    ly = (short)((data[13] << 8) | data[12]);
    rx = (short)((data[15] << 8) | data[14]);
    ry = (short)((data[17] << 8) | data[16]);
    snprintf(gPS5ControllerLogRaw, sizeof(gPS5ControllerLogRaw), "Raw: b4=%02X b5=%02X LT=%u RT=%u LX=%d LY=%d RX=%d RY=%d",
             data[4], data[5], lt, rt, lx, ly, rx, ry);
    if (ps5GetXboxUsbDs2Report(ds2)) {
        u16 buttons = ds2[0] | (ds2[1] << 8);
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: btn=%04X LX=%u LY=%u RX=%u RY=%u L2=%u R2=%u",
                 buttons, ds2[4], ds2[5], ds2[2], ds2[3], ds2[16], ds2[17]);
    } else {
        snprintf(gPS5ControllerLogDs2, sizeof(gPS5ControllerLogDs2), "DS2: data not ready");
    }
    if (lx < -8192 || lx > 8192 || ly < -8192 || ly > 8192)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Left Stick");
    if (rx < -8192 || rx > 8192 || ry < -8192 || ry > 8192)
        ps5AppendPressed(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), &first, "Right Stick");

    if (first) {
        hasSignal = data[4] || data[5] || data[6] || data[7] || data[8] || data[9] ||
                    lx < -8192 || lx > 8192 || ly < -8192 || ly > 8192 ||
                    rx < -8192 || rx > 8192 || ry < -8192 || ry > 8192;
        if (hasSignal)
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: signal b0-b9=%02X %02X %02X %02X %02X %02X %02X %02X %02X %02X",
                     data[0], data[1], data[2], data[3], data[4], data[5], data[6], data[7], data[8], data[9]);
        else
            snprintf(gPS5ControllerLogPressed, sizeof(gPS5ControllerLogPressed), "Pressed: no input found");
    }
}

static unsigned int ps5Ds2ReportToPadData(const u8 *ds2)
{
    unsigned int padData = (u16)(~(ds2[0] | (ds2[1] << 8)));

    if (ds2[4] < 64)
        padData |= PAD_LEFT;
    else if (ds2[4] > 192)
        padData |= PAD_RIGHT;
    if (ds2[5] < 64)
        padData |= PAD_UP;
    else if (ds2[5] > 192)
        padData |= PAD_DOWN;

    return padData;
}

static int gPS5XInputResetHoldFrames = 0;

void ps5PollXboxNavigation(void)
{
    u8 raw[72];
    u8 ds2[18];

    if (gPS5ControllerLogVisible) {
        gPS5XboxNavEnabled = 0;
        gPS5XInputResetHoldFrames = 0;
        return;
    }

    if (!ps5ReadControllerRaw(raw) || !(raw[4] & 0x40)) {
        gPS5XboxNavEnabled = 0;
        gPS5XboxNavPadData = 0;
        gPS5XInputResetHoldFrames = 0;
        return;
    }

    if (xinput_menu_reset_step(&gPS5XInputResetHoldFrames, (raw[4] & 0x80) != 0, raw + 8, raw[5] ? raw[5] : 64)) {
        sysRebootConsole();
        return;
    }

    if (ps5GetXboxUsbDs2Report(ds2)) {
        gPS5XboxNavEnabled = 1;
        gPS5XboxNavPadData = ps5Ds2ReportToPadData(ds2);
        return;
    }

    gPS5XboxNavEnabled = 1;
    ps5UpdateControllerBridgeStatus(raw + 8);
}

static void ps5CaptureControllerLogStep(void)
{
    u8 raw[72];
    unsigned int vid, pid, reportLen;
    char bytes[170];

    ps5ReadControllerRaw(raw);
    vid = raw[0] | (raw[1] << 8);
    pid = raw[2] | (raw[3] << 8);
    reportLen = raw[5] ? raw[5] : 64;
    ps5FormatControllerBytes(bytes, sizeof(bytes), raw + 8, reportLen);

    snprintf(gPS5ControllerLogLines[gPS5ControllerLogStep], sizeof(gPS5ControllerLogLines[gPS5ControllerLogStep]),
             "%s:\nVID=%04X PID=%04X LEN=%u\n%s",
             ps5ControllerLogSteps[gPS5ControllerLogStep], vid, pid, reportLen, bytes);

    if (gPS5ControllerLogStep + 1 > gPS5ControllerLogCaptured)
        gPS5ControllerLogCaptured = gPS5ControllerLogStep + 1;

    if (ps5ControllerLogSteps[gPS5ControllerLogStep + 1] != NULL)
        gPS5ControllerLogStep++;

    snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Captured. Cross: next  Square: save  Circle: close");
}

static int ps5WriteControllerLogPath(const char *path)
{
    int fd;
    int i;
    char line[256];
    char writablePath[64];

    snprintf(writablePath, sizeof(writablePath), "%s", path);
    fd = openFile(writablePath, O_WRONLY | O_CREAT | O_TRUNC);
    if (fd < 0)
        return 0;

    snprintf(line, sizeof(line), "PS2L Controller Raw Log\n%s\n\n", gPS5ControllerLogDevice);
    write(fd, line, strlen(line));

    for (i = 0; ps5ControllerLogSteps[i] != NULL; i++) {
        if (gPS5ControllerLogLines[i][0]) {
            write(fd, gPS5ControllerLogLines[i], strlen(gPS5ControllerLogLines[i]));
            write(fd, "\n\n", 2);
        }
    }

    close(fd);
    return 1;
}

static void ps5SaveControllerLog(void)
{
    mkdir("mc0:/PS2L", 0777);
    if (ps5WriteControllerLogPath("mc0:/PS2L/CTRL_LOG.TXT")) {
        snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Saved: mc0:/PS2L/CTRL_LOG.TXT");
        return;
    }

    mkdir("mc1:/PS2L", 0777);
    if (ps5WriteControllerLogPath("mc1:/PS2L/CTRL_LOG.TXT")) {
        snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Saved: mc1:/PS2L/CTRL_LOG.TXT");
        return;
    }

    snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Save failed. Check memory card.");
}

static void ps5ApplyUdpfsSettingsTask(void)
{
    gPS5UdpfsUiLoading = 1;
    if (gUDPFSStartMode != START_MODE_DISABLED) {
        udpfsProbeAndRefresh();
        oplEnsureUdpfsSupportRegistered(1);
    } else {
        udpfsClearGameList();
        oplEnsureUdpfsSupportRegistered(0);
    }
    oplRefreshMergedGameList();
    gPS5UdpfsUiLoading = 0;
}

static void ps5CheckUdpfsConnectionTask(void)
{
    gPS5UdpfsUiLoading = 1;
    gPS5UdpfsCheckResult = udpfsProbeAndRefresh();
    if (gPS5UdpfsCheckResult == 0) {
        gPS5TempUdpfsEnabled = 1;
        gUDPFSStartMode = START_MODE_AUTO;
        oplEnsureUdpfsSupportRegistered(1);
        oplRefreshMergedGameList();
    }
    gPS5UdpfsUiLoading = 0;
}

static void ps5UpdateUdpfsCheckDialog(void)
{
    unsigned char conflictMac[6];

    if (gPS5UdpfsCheckDialogState != 1)
        return;

    if (gPS5UdpfsUiLoading || ioHasPendingRequests())
        return;

    if (gPS5UdpfsCheckResult == 0) {
        item_list_t *udpfs = udpfsGetObject(0);
        int count = (udpfs != NULL && udpfs->itemGetCount != NULL) ? udpfs->itemGetCount(udpfs) : 0;
        unsigned char activeIp[4], serverIp[4];
        char activeIpStr[20], serverIpStr[20];

        udpfsGetActivePs2Ip(activeIp);
        udpfsFormatIp(activeIp, activeIpStr, sizeof(activeIpStr));
        strncpy(gPS5TempUdpfsIp, activeIpStr, sizeof(gPS5TempUdpfsIp) - 1);
        gPS5TempUdpfsIp[sizeof(gPS5TempUdpfsIp) - 1] = '\0';

        if (udpfsGetServerIp(serverIp))
            udpfsFormatIp(serverIp, serverIpStr, sizeof(serverIpStr));
        else
            strncpy(serverIpStr, "Auto", sizeof(serverIpStr));

        gPS5UdpfsCheckDialogState = 2; // Success
        if (udpfsCheckIpConflict(conflictMac)) {
            snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
                     "Connected (%d games), but IP conflict detected!\nDevice %02X:%02X:%02X:%02X:%02X:%02X also uses %s.",
                     count, conflictMac[0], conflictMac[1], conflictMac[2],
                     conflictMac[3], conflictMac[4], conflictMac[5], activeIpStr);
        } else {
            snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
                     "UDPFS Connected! (LAN :62966)\nPC Server: %s:62966\nPS2 IP: %s  |  Found %d games.",
                     serverIpStr, activeIpStr, count);
        }
    } else {
        gPS5UdpfsCheckDialogState = 3; // Error
        if (gPS5UdpfsCheckResult == ERROR_ETH_UDPFS_CONFLICT) {
            snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
                     "Ethernet is in use by HTTP Covers.\n\nSave UDPFS = On and reboot the PS2.");
        } else if (udpfsCheckIpConflict(conflictMac)) {
            snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
                     "IP conflict on LAN!\nAnother device (%02X:%02X:%02X:%02X:%02X:%02X) uses %s.\nPick a free PS2 IP.",
                     conflictMac[0], conflictMac[1], conflictMac[2],
                     conflictMac[3], conflictMac[4], conflictMac[5], gPS5TempUdpfsIp);
        } else {
            snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
                     "No UDPFS server responded on LAN (:62966).\n\nCheck Ethernet cable and click\n'Start UDPFS Server' in PS2IsoManager.");
        }
    }
}

static int ps5HandleUdpfsCheckDialogInput(void)
{
    ps5UpdateUdpfsCheckDialog();
    if (gPS5UdpfsCheckDialogState == 0)
        return 0;

    if (gPS5UdpfsCheckDialogState == 2 || gPS5UdpfsCheckDialogState == 3) {
        if (getKeyOn(KEY_CIRCLE)) {
            sfxPlay(SFX_CANCEL);
            gPS5UdpfsCheckDialogState = 0;
            oplRefreshMergedGameList();
        }
    }
    return 1;
}

static void ps5CopyUdpfsSettingsToTemp(void)
{
    unsigned char ip[4];
    ip[0] = (unsigned char)ps2_ip[0];
    ip[1] = (unsigned char)ps2_ip[1];
    ip[2] = (unsigned char)ps2_ip[2];
    ip[3] = (unsigned char)ps2_ip[3];
    udpfsFormatIp(ip, gPS5TempUdpfsIp, sizeof(gPS5TempUdpfsIp));

    strncpy(gPS5TempUdpfsPrefix, gUDPFSPrefix, sizeof(gPS5TempUdpfsPrefix) - 1);
    gPS5TempUdpfsPrefix[sizeof(gPS5TempUdpfsPrefix) - 1] = '\0';
    gPS5TempUdpfsEnabled = (gUDPFSStartMode != START_MODE_DISABLED) ? 1 : 0;
}

static void ps5ApplyTempUdpfsSettings(void)
{
    unsigned char parsed[4];

    if (udpfsParseIp(gPS5TempUdpfsIp, parsed)) {
        ps2_ip[0] = parsed[0];
        ps2_ip[1] = parsed[1];
        ps2_ip[2] = parsed[2];
        ps2_ip[3] = parsed[3];
    } else {
        ps2_ip[0] = UDPFS_DEFAULT_IP_0;
        ps2_ip[1] = UDPFS_DEFAULT_IP_1;
        ps2_ip[2] = UDPFS_DEFAULT_IP_2;
        ps2_ip[3] = UDPFS_DEFAULT_IP_3;
        udpfsFormatIp(NULL, gPS5TempUdpfsIp, sizeof(gPS5TempUdpfsIp));
    }

    gUDPFSStartMode = gPS5TempUdpfsEnabled ? START_MODE_AUTO : START_MODE_DISABLED;
    strncpy(gUDPFSPrefix, gPS5TempUdpfsPrefix, sizeof(gUDPFSPrefix) - 1);
    gUDPFSPrefix[sizeof(gUDPFSPrefix) - 1] = '\0';
}

static void ps5EditUdpfsText(char *value, int maxLen, int hideText, const char *title)
{
    char tmp[CONFIG_KEY_VALUE_LEN];

    strncpy(tmp, value, sizeof(tmp) - 1);
    tmp[sizeof(tmp) - 1] = '\0';
    if (diaShowKeyb(tmp, maxLen, hideText, title)) {
        strncpy(value, tmp, maxLen - 1);
        value[maxLen - 1] = '\0';
    }
}

static void ps5StartUdpfsConnectionCheck(void)
{
    if (gPS5UdpfsCheckDialogState == 1)
        return;

    ps5ApplyTempUdpfsSettings();
    gPS5UdpfsCheckDialogState = 1;
    gPS5UdpfsCheckResult = ERROR_UDPFS_CONN;
    snprintf(gPS5UdpfsCheckDialogMessage, sizeof(gPS5UdpfsCheckDialogMessage),
             "Scanning LAN for UDPFS server (:62966)...\nPS2 IP: %s (auto-subnet enabled)", gPS5TempUdpfsIp);
    ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5CheckUdpfsConnectionTask);
}

static void ps5BtManagerRefresh(int force)
{
#ifdef PADEMU
    extern int guiFrameId;
    u8 dg_mac[6];
    hci_information_t info;
    bt_scan_results_t res;
    u8 p_addr[6], p_key[16];
    int i;

    if (!force && gPS5BtLastPollFrame != 0 && (guiFrameId - (int)gPS5BtLastPollFrame) < 15)
        return;
    gPS5BtLastPollFrame = guiFrameId;

    if ((ds34bt_get_status(0) & DS34BT_STATE_USB_CONFIGURED) && ds34bt_get_bdaddr(dg_mac)) {
        if (ds34bt_get_version(&info)) {
            snprintf(gPS5BtManagerDongle, sizeof(gPS5BtManagerDongle),
                     "Dongle: %02X:%02X:%02X:%02X:%02X:%02X  VID:%04X PID:%04X (BT %s)",
                     dg_mac[5], dg_mac[4], dg_mac[3], dg_mac[2], dg_mac[1], dg_mac[0],
                     info.vid, info.pid, info.hci_ver >= 4 ? "SSP OK" : "Classic");
        } else {
            snprintf(gPS5BtManagerDongle, sizeof(gPS5BtManagerDongle),
                     "Dongle: %02X:%02X:%02X:%02X:%02X:%02X (Ready)",
                     dg_mac[5], dg_mac[4], dg_mac[3], dg_mac[2], dg_mac[1], dg_mac[0]);
        }
    } else {
        snprintf(gPS5BtManagerDongle, sizeof(gPS5BtManagerDongle), "Dongle: Not detected (plug USB Bluetooth dongle)");
    }

    if (ds34bt_get_paired_key(p_addr, p_key)) {
        if (!gBtPairedValid || memcmp(gBtPairedAddr, p_addr, 6) != 0 || memcmp(gBtPairedKey, p_key, 16) != 0) {
            gBtPairedValid = 1;
            memcpy(gBtPairedAddr, p_addr, 6);
            memcpy(gBtPairedKey, p_key, 16);
            saveConfigQuiet(CONFIG_OPL);
            snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus),
                     "Paired & saved %02X:%02X:%02X:%02X:%02X:%02X!",
                     p_addr[5], p_addr[4], p_addr[3], p_addr[2], p_addr[1], p_addr[0]);
        }
    }

    if (gBtPairedValid) {
        snprintf(gPS5BtManagerPaired, sizeof(gPS5BtManagerPaired),
                 "Saved BT Pad: %02X:%02X:%02X:%02X:%02X:%02X%s",
                 gBtPairedAddr[5], gBtPairedAddr[4], gBtPairedAddr[3],
                 gBtPairedAddr[2], gBtPairedAddr[1], gBtPairedAddr[0],
                 (ds34bt_get_status(0) & DS34BT_STATE_RUNNING) ? " (Connected)" : "");
    } else if (ds34bt_get_status(0) & DS34BT_STATE_RUNNING) {
        snprintf(gPS5BtManagerPaired, sizeof(gPS5BtManagerPaired), "Saved BT Pad: Connected (DS3/DS4)");
    } else {
        snprintf(gPS5BtManagerPaired, sizeof(gPS5BtManagerPaired), "Saved BT Pad: None");
    }

    memset(&res, 0, sizeof(res));
    if (ds34bt_get_scan_results(&res)) {
        gPS5BtScanScanning = res.scanning ? 1 : 0;
        gPS5BtScanCount = res.count > DS34BT_MAX_SCAN_RESULTS ? DS34BT_MAX_SCAN_RESULTS : res.count;
        for (i = 0; i < gPS5BtScanCount; i++) {
            const char *nm = res.entries[i].name[0] ? res.entries[i].name : "Bluetooth Device";
            memcpy(gPS5BtScanAddrs[i], res.entries[i].bdaddr, 6);
            snprintf(gPS5BtScanLabels[i], sizeof(gPS5BtScanLabels[i]),
                     "%s  [%02X:%02X:%02X:%02X:%02X:%02X]",
                     nm,
                     res.entries[i].bdaddr[5], res.entries[i].bdaddr[4], res.entries[i].bdaddr[3],
                     res.entries[i].bdaddr[2], res.entries[i].bdaddr[1], res.entries[i].bdaddr[0]);
        }
        if (gPS5BtManagerSel >= 3 + gPS5BtScanCount)
            gPS5BtManagerSel = 2 + gPS5BtScanCount;
    }
#else
    (void)force;
#endif
}

static int ps5LoadGlobalGameGSM(void)
{
    int enable = 0;
    int vmode = 0;

    guiGameGetGSMGlobal(&enable, &vmode, NULL);
    return enable ? vmode : PS5_GSM_SEL_OFF;
}

static int ps5TryApplyVideoMode(int targetVMode)
{
    extern int gPS5TempVMode;
    extern int gVMode;
    extern int guiConfirmVideoMode(void);

    if (gVMode == targetVMode)
        return 1;

    if (!guiConfirmVideoModeChange())
        return 0;

    int oldMode = gVMode;
    int themeID = thmGetGuiValue();

    gVMode = targetVMode;
    applyConfig(themeID, -1, 1);

    if (guiConfirmVideoMode() == 0) {
        gVMode = oldMode;
        gPS5TempVMode = oldMode;
        applyConfig(themeID, -1, 1);
        return 0;
    }

    return 1;
}

static void ps5SaveSettings(void)
{
    extern int gPS5TempVMode;
    extern int gVMode;
    extern unsigned int gPS5SaveNotifyFrame;
    extern unsigned int gPS5SaveBusyFrame;
    extern int guiFrameId;
    extern int gPS5UISound;
    extern int gPS5ShowCoverImages;
    extern int gPS5ShowGamesLogo;
    extern int gPS5SortMode;
    extern int gSelectButton;

    if (gVMode != gPS5TempVMode) {
        if (!ps5TryApplyVideoMode(gPS5TempVMode))
            return;
    }

    if (gPS5TempGameGSM >= 0 && gPS5TempGameGSM < 29)
        guiGameSetGSMGlobal(1, gPS5TempGameGSM, -1);
    else
        guiGameSetGSMGlobal(0, 0, -1);

    gPS5UiSkin = gPS5TempUiSkin;
    gPS5UISound = gPS5TempUISound;
    gPS5ShowCoverImages = gPS5TempShowCoverImages;
    gPS5ShowGamesLogo = gPS5TempShowGamesLogo;
    gPS5SortMode = gPS5TempSortMode;
    gSelectButton = gPS5TempSelectButton;
#ifdef PADEMU
    guiGameSetPadEmuGlobalPortMode(gPS5TempPortMode);
    guiGameSetPadEmuGlobalController(gPS5TempControllerType);
    if (gPS5TempRemapPreset != PAD_REMAP_PRESET_CUSTOM) {
        uint32_t rlo, rhi;
        padRemapGetPresetMasks(gPS5TempRemapPreset, &rlo, &rhi);
        gPS5TempRemapLo = rlo;
        gPS5TempRemapHi = rhi;
    }
    guiGameSetPadRemapGlobal(gPS5TempRemapPreset, gPS5TempRemapLo, gPS5TempRemapHi);
#endif
    ps5ApplyTempUdpfsSettings();

    gPS5SavedUiSkin = gPS5UiSkin;
    gPS5SavedGameGSM = gPS5TempGameGSM;
    gPS5SavedUISound = gPS5UISound;
    gPS5SavedShowCoverImages = gPS5ShowCoverImages;
    gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
    gPS5SavedSortMode = gPS5SortMode;
    gPS5SavedSelectButton = gSelectButton;
#ifdef PADEMU
    gPS5SavedControllerType = gPS5TempControllerType;
    gPS5SavedPortMode = gPS5TempPortMode;
    gPS5SavedRemapPreset = gPS5TempRemapPreset;
    gPS5SavedRemapLo = gPS5TempRemapLo;
    gPS5SavedRemapHi = gPS5TempRemapHi;
#endif
    gPS5SavedVMode = gVMode;

    gPS5SaveBusyFrame = guiFrameId;
    saveConfigQuiet(CONFIG_OPL | CONFIG_NETWORK | CONFIG_GAME);
    ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5ApplyUdpfsSettingsTask);
    gPS5SaveNotifyFrame = guiFrameId;
}

void menuHandleInputMenu()
{
    if (gPS5Mode) {
        extern int gPS5TempVMode;
        extern int gPS5SubSel;
        extern int gVMode;
        extern int gSelectButton;
        extern unsigned int gPS5SaveNotifyFrame;
        extern int guiFrameId;
        extern int gPS5ActiveTab;
        extern int gPS5UISound;
        extern int gPS5ShowCoverImages;
        extern int gPS5ShowGamesLogo;
        extern int gPS5SortMode;

        if (gPS5SavedVMode == -1) {
            gPS5SavedVMode = gVMode;
            gPS5TempVMode = gVMode;
            gPS5SavedUiSkin = gPS5UiSkin;
            gPS5TempUiSkin = gPS5UiSkin;
            gPS5SavedGameGSM = ps5LoadGlobalGameGSM();
            gPS5TempGameGSM = gPS5SavedGameGSM;
            gPS5SavedSelectButton = gSelectButton;
            gPS5TempSelectButton = gSelectButton;
            gPS5SavedUISound = gPS5UISound;
            gPS5TempUISound = gPS5UISound;
            gPS5SavedShowCoverImages = gPS5ShowCoverImages;
            gPS5TempShowCoverImages = gPS5ShowCoverImages;
            gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
            gPS5TempShowGamesLogo = gPS5ShowGamesLogo;
            gPS5SavedSortMode = gPS5SortMode;
            gPS5TempSortMode = gPS5SortMode;
#ifdef PADEMU
            gPS5SavedControllerType = guiGameGetPadEmuGlobalController();
            gPS5TempControllerType = gPS5SavedControllerType;
            gPS5SavedPortMode = guiGameGetPadEmuGlobalPortMode();
            gPS5TempPortMode = gPS5SavedPortMode;
            gPS5SavedRemapPreset = guiGameGetPadRemapGlobal(&gPS5SavedRemapLo, &gPS5SavedRemapHi);
            gPS5TempRemapPreset = gPS5SavedRemapPreset;
            gPS5TempRemapLo = gPS5SavedRemapLo;
            gPS5TempRemapHi = gPS5SavedRemapHi;
#endif
            ps5CopyUdpfsSettingsToTemp();
            ps5FmcbProbe();
        }
        if (gPS5SubSel >= PS5_SET_COUNT)
            gPS5SubSel = PS5_SET_COUNT - 1;

        if (gPS5FmcbOverlayVisible) {
            int maxSel = gPS5FmcbHasBackup ? 2 : 1;

            if (gPS5FmcbOverlaySel > maxSel)
                gPS5FmcbOverlaySel = maxSel;

            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5FmcbOverlayVisible = 0;
                p5TransitionTrigger(P5_SCR_FMCB, P5_SCR_SETTINGS, -1);
                return;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5FmcbOverlaySel = (gPS5FmcbOverlaySel > 0) ? (gPS5FmcbOverlaySel - 1) : maxSel;
                return;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5FmcbOverlaySel = (gPS5FmcbOverlaySel < maxSel) ? (gPS5FmcbOverlaySel + 1) : 0;
                return;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                if (gPS5FmcbOverlaySel == 0)
                    ps5FmcbApply(1);
                else if (gPS5FmcbOverlaySel == 1)
                    ps5FmcbApply(0);
                else if (gPS5FmcbOverlaySel == 2)
                    ps5FmcbApply(2);
                return;
            }
            return;
        }

        if (gPS5BtManagerVisible) {
            int totalRows = 3 + gPS5BtScanCount;
            ps5BtManagerRefresh(0);

            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5BtManagerVisible = 0;
                p5TransitionTrigger(P5_SCR_BT, P5_SCR_SETTINGS, -1);
                return;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5BtManagerSel = (gPS5BtManagerSel > 0) ? (gPS5BtManagerSel - 1) : (totalRows - 1);
                return;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5BtManagerSel = (gPS5BtManagerSel + 1) % totalRows;
                return;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
#ifdef PADEMU
                if (gPS5BtManagerSel == 0) {
                    if (ds34bt_start_scan()) {
                        gPS5BtScanScanning = 1;
                        gPS5BtScanCount = 0;
                        snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Scanning (~8s)... Put controller in pairing mode.");
                    } else {
                        snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Scan failed: plug a USB Bluetooth dongle first.");
                    }
                    ps5BtManagerRefresh(1);
                } else if (gPS5BtManagerSel == 1) {
                    u8 dg_mac[6];
                    if ((ds34bt_get_status(0) & DS34BT_STATE_USB_CONFIGURED) && ds34bt_get_bdaddr(dg_mac)) {
                        if (ds34usb_get_status(0) & DS34USB_STATE_RUNNING) {
                            if (ds34usb_set_bdaddr(0, dg_mac))
                                snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "DS3/DS4 paired! Unplug USB cable & press PS button.");
                            else
                                snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Failed writing MAC to USB controller.");
                        } else {
                            snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Plug DS3/DS4 into USB port first to pair.");
                        }
                    } else {
                        snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "No USB Bluetooth dongle detected.");
                    }
                } else if (gPS5BtManagerSel == 2) {
                    gBtPairedValid = 0;
                    memset(gBtPairedAddr, 0, sizeof(gBtPairedAddr));
                    memset(gBtPairedKey, 0, sizeof(gBtPairedKey));
                    ds34bt_set_paired_key(0, NULL, NULL);
                    saveConfigQuiet(CONFIG_OPL);
                    snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Cleared saved Bluetooth pairing.");
                    ps5BtManagerRefresh(1);
                } else if (gPS5BtManagerSel >= 3 && (gPS5BtManagerSel - 3) < gPS5BtScanCount) {
                    int idx = gPS5BtManagerSel - 3;
                    if (ds34bt_connect_addr(gPS5BtScanAddrs[idx])) {
                        snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Connecting & pairing via SSP... wait a moment.");
                    } else {
                        snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Connect failed: check dongle & controller.");
                    }
                }
#endif
                return;
            }
            return;
        }

        if (gPS5RemapOverlayVisible) {
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5RemapOverlayVisible = 0;
                p5TransitionTrigger(P5_SCR_REMAP, P5_SCR_SETTINGS, -1);
                return;
            }
            if (getKeyOn(KEY_TRIANGLE)) {
                sfxPlay(SFX_CONFIRM);
                gPS5TempRemapLo = PAD_REMAP_IDENTITY_LO;
                gPS5TempRemapHi = PAD_REMAP_IDENTITY_HI;
                gPS5TempRemapPreset = PAD_REMAP_PRESET_DEFAULT;
                return;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5RemapOverlaySel = (gPS5RemapOverlaySel > 0) ? (gPS5RemapOverlaySel - 1) : 15;
                return;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5RemapOverlaySel = (gPS5RemapOverlaySel < 15) ? (gPS5RemapOverlaySel + 1) : 0;
                return;
            }
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                uint32_t rlo = (uint32_t)gPS5TempRemapLo;
                uint32_t rhi = (uint32_t)gPS5TempRemapHi;
                int cur = (int)padRemapGetTarget(rlo, rhi, gPS5RemapOverlaySel);
                int dir = getKeyOn(KEY_RIGHT) ? 1 : -1;
                sfxPlay(SFX_CURSOR);
                cur = (cur + dir + 16) % 16;
                padRemapSetTarget(&rlo, &rhi, gPS5RemapOverlaySel, cur);
                gPS5TempRemapLo = (unsigned int)rlo;
                gPS5TempRemapHi = (unsigned int)rhi;
                gPS5TempRemapPreset = PAD_REMAP_PRESET_CUSTOM;
                return;
            }
            return;
        }

        if (gPS5ControllerLogVisible) {
            ps5UpdateControllerLiveStatus();

            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5ControllerLogVisible = 0;
                gPS5ControllerLogNavTestEnabled = 0;
                gPS5ControllerLogBridgePadData = 0;
                p5TransitionTrigger(P5_SCR_CTRL_LOG, P5_SCR_SETTINGS, -1);
                return;
            }
            if (getKeyOn(KEY_TRIANGLE)) {
                sfxPlay(SFX_CONFIRM);
                gPS5ControllerLogNavTestEnabled = !gPS5ControllerLogNavTestEnabled;
                gPS5ControllerLogBridgePadData = 0;
                snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Nav test %s. Xbox input is active only on this screen.", gPS5ControllerLogNavTestEnabled ? "enabled" : "disabled");
                return;
            }
            if (getKeyOn(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5ControllerLogStep = gPS5ControllerLogStep > 0 ? gPS5ControllerLogStep - 1 : gPS5ControllerLogStep;
                return;
            }
            if (getKeyOn(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                if (ps5ControllerLogSteps[gPS5ControllerLogStep + 1] != NULL)
                    gPS5ControllerLogStep++;
                return;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                ps5CaptureControllerLogStep();
                return;
            }
            if (getKeyOn(KEY_SQUARE)) {
                sfxPlay(SFX_CONFIRM);
                ps5SaveControllerLog();
                return;
            }
            return;
        }

        if (ps5HandleUdpfsCheckDialogInput()) {
            return;
        }

        if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_PROMPT) {
            if (getKeyOn(KEY_UP) || getKeyOn(KEY_DOWN)) {
                extern int gPS5CoverDownloadMode;
                sfxPlay(SFX_CURSOR);
                gPS5CoverDownloadMode = (gPS5CoverDownloadMode == PS5_COVER_DOWNLOAD_MISSING) ? PS5_COVER_DOWNLOAD_FULL : PS5_COVER_DOWNLOAD_MISSING;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                extern int gPS5CoverDownloadMode;
                int downloadMode = gPS5CoverDownloadMode;
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
                oplStartGameCoverDownload(downloadMode);
            }
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
            }
            return;
        }

        if (gPS5CoverDownloadStatus == PS5_COVER_DOWNLOAD_WIP) {
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CANCEL);
                oplAbortGameCoverDownload();
            }
            return;
        }
        if (gPS5CoverDownloadStatus != PS5_COVER_DOWNLOAD_IDLE) {
            if (getKeyOn(KEY_CIRCLE)) {
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_IDLE;
            }
            return;
        }

        {
            extern int gPS5SettingsPage;
            if (gPS5SettingsPage == 1) {
                if (getKeyOn(KEY_CIRCLE)) {
                    sfxPlay(SFX_CANCEL);
                    gPS5SettingsPage = 0;
                    p5TransitionTrigger(P5_SCR_UDPFS, P5_SCR_SETTINGS, -1);
                    return;
                }

                if (getKeyOn(KEY_TRIANGLE)) {
                    sfxPlay(SFX_CONFIRM);
                    ps5StartUdpfsConnectionCheck();
                    return;
                }

                if (getKeyOn(KEY_SQUARE)) {
                    sfxPlay(SFX_CONFIRM);
                    ps5SaveSettings();
                    return;
                }

                if (getKey(KEY_UP)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5UdpfsSettingsSel = gPS5UdpfsSettingsSel > 0 ? gPS5UdpfsSettingsSel - 1 : PS5_UDPFS_SETTINGS_COUNT - 1;
                } else if (getKey(KEY_DOWN)) {
                    sfxPlay(SFX_CURSOR);
                    gPS5UdpfsSettingsSel = gPS5UdpfsSettingsSel < PS5_UDPFS_SETTINGS_COUNT - 1 ? gPS5UdpfsSettingsSel + 1 : 0;
                }

                if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                    if (gPS5UdpfsSettingsSel == 0) {
                        sfxPlay(SFX_CURSOR);
                        gPS5TempUdpfsEnabled = !gPS5TempUdpfsEnabled;
                    }
                }

                if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                    sfxPlay(SFX_CONFIRM);
                    switch (gPS5UdpfsSettingsSel) {
                        case 0:
                            gPS5TempUdpfsEnabled = !gPS5TempUdpfsEnabled;
                            break;
                        case 1:
                            diaShowIpEditor(gPS5TempUdpfsIp, sizeof(gPS5TempUdpfsIp));
                            break;
                        case 2:
                            ps5EditUdpfsText(gPS5TempUdpfsPrefix, sizeof(gPS5TempUdpfsPrefix), 0, "UDPFS Folder Prefix");
                            break;
                    }
                }
                return;
            }
        }

        // Triangle key: Back to Games tab, revert changes if not saved
        if (getKeyOn(KEY_TRIANGLE)) {
            sfxPlay(SFX_CANCEL);
            {
                extern int gPS5SettingsPage;
                gPS5SettingsPage = 0;
            }
            if (gVMode != gPS5SavedVMode) {
                gVMode = gPS5SavedVMode;
                applyConfig(thmGetGuiValue(), -1, 1);
            }
            gPS5UiSkin = gPS5SavedUiSkin;
            gPS5TempUiSkin = gPS5SavedUiSkin;
            gPS5UISound = gPS5SavedUISound;
            gPS5ShowCoverImages = gPS5SavedShowCoverImages;
            gPS5ShowGamesLogo = gPS5SavedShowGamesLogo;
            gPS5SortMode = gPS5SavedSortMode;
            gSelectButton = gPS5SavedSelectButton;
            gPS5TempVMode = gPS5SavedVMode;
            gPS5TempGameGSM = gPS5SavedGameGSM;
            gPS5TempSelectButton = gPS5SavedSelectButton;
            gPS5TempUISound = gPS5SavedUISound;
            gPS5TempShowCoverImages = gPS5SavedShowCoverImages;
            gPS5TempShowGamesLogo = gPS5SavedShowGamesLogo;
            gPS5TempSortMode = gPS5SavedSortMode;
#ifdef PADEMU
            gPS5TempControllerType = gPS5SavedControllerType;
            gPS5TempPortMode = gPS5SavedPortMode;
            gPS5TempRemapPreset = gPS5SavedRemapPreset;
            gPS5TempRemapLo = gPS5SavedRemapLo;
            gPS5TempRemapHi = gPS5SavedRemapHi;
            gPS5RemapOverlayVisible = 0;
#endif
            {
                extern int gPS5SettingsPage;
                gPS5SettingsPage = 0;
            }
            gPS5ActiveTab = 0;
            p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_GAMES, -1);
            return;
        }

        if (getKeyOn(KEY_SQUARE)) {
            sfxPlay(SFX_CONFIRM);
            ps5SaveSettings();
            return;
        }

        if (gPS5SubSel == PS5_SET_UI_SKIN) { // Focus is on UI Skin (Classic PS5 vs Persona 5)
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT) || getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempUiSkin = (gPS5TempUiSkin + 1) % PS5_SKIN_COUNT;
                gPS5UiSkin = gPS5TempUiSkin;
                if (gPS5UiSkin == PS5_SKIN_PERSONA5)
                    p5TransitionTrigger(P5_SCR_SKIN_SWAP, P5_SCR_SETTINGS, 1);
                else
                    p5TransitionReset();
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CARD_COVERS;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_MENU_RES;
            }
        } else if (gPS5SubSel == PS5_SET_MENU_RES) { // Focus is on Menu Resolution selection line
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempVMode = ps5MenuVModeStep(gPS5TempVMode, -1);
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempVMode = ps5MenuVModeStep(gPS5TempVMode, 1);
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                if (gVMode != gPS5TempVMode) {
                    if (ps5TryApplyVideoMode(gPS5TempVMode)) {
                        // User confirmed, save!
                        extern int gPS5SavedVMode;
                        gPS5SavedVMode = gVMode;
                        saveConfig(CONFIG_OPL, 0);
                    }
                }
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_UI_SKIN;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_GAME_RES; // Move down to Game Resolution
            }
        } else if (gPS5SubSel == PS5_SET_GAME_RES) { // Focus is on Global Game Resolution (GSM)
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempGameGSM = ps5GameGSMStep(gPS5TempGameGSM, -1, 0);
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempGameGSM = ps5GameGSMStep(gPS5TempGameGSM, 1, 0);
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_MENU_RES;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SELECT_BTN;
            }
        } else if (gPS5SubSel == PS5_SET_SELECT_BTN) { // Focus is on Select Button
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempSelectButton = gPS5TempSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_GAME_RES;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_UI_SOUND;
            }
        } else if (gPS5SubSel == PS5_SET_UI_SOUND) { // Focus is on UI Sound
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempUISound = !gPS5TempUISound; // Toggle On/Off
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SELECT_BTN;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SHOW_COVERS;
            }
        } else if (gPS5SubSel == PS5_SET_SHOW_COVERS) { // Focus is on Show Cover Images
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempShowCoverImages = !gPS5TempShowCoverImages;
                gPS5ShowCoverImages = gPS5TempShowCoverImages;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_UI_SOUND;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SHOW_LOGO;
            }
        } else if (gPS5SubSel == PS5_SET_SHOW_LOGO) { // Focus is on Show Games Logo
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempShowGamesLogo = !gPS5TempShowGamesLogo;
                gPS5ShowGamesLogo = gPS5TempShowGamesLogo;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SHOW_COVERS;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SORT_GAMES;
            }
        } else if (gPS5SubSel == PS5_SET_SORT_GAMES) { // Focus is on Sorting Games
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempSortMode = !gPS5TempSortMode;
                gPS5SortMode = gPS5TempSortMode;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SHOW_LOGO;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CONTROLLER;
            }
        } else if (gPS5SubSel == PS5_SET_CONTROLLER) { // Focus is on Controller
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempControllerType = gPS5TempControllerType > 0 ? gPS5TempControllerType - 1 : 2;
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempControllerType = gPS5TempControllerType < 2 ? gPS5TempControllerType + 1 : 0;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                if (gPS5TempControllerType == 2) {
                    gPS5BtManagerVisible = 1;
                    gPS5BtManagerSel = 0;
                    snprintf(gPS5BtManagerStatus, sizeof(gPS5BtManagerStatus), "Put BT pad in pairing mode and press Scan.");
                    ps5BtManagerRefresh(1);
                    p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_BT, 1);
                } else {
                    int i;
                    u8 raw[72];
                    gPS5ControllerLogVisible = 1;
                    gPS5ControllerLogStep = 0;
                    gPS5ControllerLogCaptured = 0;
                    gPS5ControllerLogNavTestEnabled = 0;
                    gPS5ControllerLogBridgePadData = 0;
                    for (i = 0; i < 20; i++)
                        gPS5ControllerLogLines[i][0] = '\0';
                    snprintf(gPS5ControllerLogStatus, sizeof(gPS5ControllerLogStatus), "Cross: capture  Square: save  Triangle: nav test  Circle: close");
                    ps5ReadControllerRaw(raw);
                    p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_CTRL_LOG, 1);
                }
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_SORT_GAMES;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_PLAYER_SLOT;
            }
        } else if (gPS5SubSel == PS5_SET_PLAYER_SLOT) { // Focus is on Player Slot
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempPortMode = gPS5TempPortMode > 0 ? gPS5TempPortMode - 1 : PADEMU_PORTMODE_COUNT - 1;
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempPortMode = (gPS5TempPortMode + 1) % PADEMU_PORTMODE_COUNT;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CONTROLLER;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_BUTTON_REMAP;
            }
        } else if (gPS5SubSel == PS5_SET_BUTTON_REMAP) { // Focus is on Button Remap
            if (getKeyOn(KEY_LEFT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempRemapPreset = gPS5TempRemapPreset > 0 ? gPS5TempRemapPreset - 1 : PAD_REMAP_PRESET_COUNT - 1;
                if (gPS5TempRemapPreset != PAD_REMAP_PRESET_CUSTOM) {
                    uint32_t rlo, rhi;
                    padRemapGetPresetMasks(gPS5TempRemapPreset, &rlo, &rhi);
                    gPS5TempRemapLo = rlo;
                    gPS5TempRemapHi = rhi;
                }
            }
            if (getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5TempRemapPreset = (gPS5TempRemapPreset + 1) % PAD_REMAP_PRESET_COUNT;
                if (gPS5TempRemapPreset != PAD_REMAP_PRESET_CUSTOM) {
                    uint32_t rlo, rhi;
                    padRemapGetPresetMasks(gPS5TempRemapPreset, &rlo, &rhi);
                    gPS5TempRemapLo = rlo;
                    gPS5TempRemapHi = rhi;
                }
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                if (gPS5TempRemapPreset != PAD_REMAP_PRESET_CUSTOM) {
                    uint32_t rlo, rhi;
                    padRemapGetPresetMasks(gPS5TempRemapPreset, &rlo, &rhi);
                    gPS5TempRemapLo = rlo;
                    gPS5TempRemapHi = rhi;
                }
                gPS5RemapOverlaySel = 0;
                gPS5RemapOverlayVisible = 1;
                p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_REMAP, 1);
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_PLAYER_SLOT;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_FMCB_AUTOBOOT;
            }
        } else if (gPS5SubSel == PS5_SET_FMCB_AUTOBOOT) { // Focus is on FMCB Auto-Boot
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                ps5FmcbProbe();
                gPS5FmcbOverlaySel = gPS5FmcbEnabled ? 1 : 0;
                gPS5FmcbOverlayVisible = 1;
                p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_FMCB, 1);
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_BUTTON_REMAP;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CARD_COVERS;
            }
        } else if (gPS5SubSel == PS5_SET_CARD_COVERS) { // Focus is on Game Covers
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CARD_UDPFS;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_UI_SKIN;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_FMCB_AUTOBOOT;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                sfxPlay(SFX_CONFIRM);
                gPS5CoverDownloadMode = PS5_COVER_DOWNLOAD_MISSING;
                gPS5CoverDownloadStatus = PS5_COVER_DOWNLOAD_PROMPT;
            }
        } else if (gPS5SubSel == PS5_SET_CARD_UDPFS) { // Focus is on UDPFS Settings
            if (getKeyOn(KEY_LEFT) || getKeyOn(KEY_RIGHT)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_CARD_COVERS;
            }
            if (getKey(KEY_DOWN)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_UI_SKIN;
            }
            if (getKey(KEY_UP)) {
                sfxPlay(SFX_CURSOR);
                gPS5SubSel = PS5_SET_FMCB_AUTOBOOT;
            }
            if (getKeyOn(KEY_CROSS) || getKeyOn(gSelectButton)) {
                extern int gPS5SettingsPage;
                sfxPlay(SFX_CONFIRM);
                gPS5SettingsPage = 1;
                gPS5UdpfsSettingsSel = 0;
                p5TransitionTrigger(P5_SCR_SETTINGS, P5_SCR_UDPFS, 1);
            }
        }
        return;
    }

    if (!mainMenu)
        return;

    if (!mainMenuCurrent)
        mainMenuCurrent = mainMenu;

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (mainMenuCurrent->prev)
            mainMenuCurrent = mainMenuCurrent->prev;
        else // rewind to the last item
            while (mainMenuCurrent->next)
                mainMenuCurrent = mainMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (mainMenuCurrent->next)
            mainMenuCurrent = mainMenuCurrent->next;
        else
            mainMenuCurrent = mainMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int id = mainMenuCurrent->item.id;

        sfxPlay(SFX_CONFIRM);

        if (id == MENU_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowConfig();
        } else if (id == MENU_GFX_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowUIConfig();
        } else if (id == MENU_AUDIO_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowAudioConfig();
        } else if (id == MENU_CONTROLLER_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiShowControllerConfig();
        } else if (id == MENU_OSD_LANGUAGE_SETTINGS) {
            if (menuCheckParentalLock() == 0)
                guiGameShowOSDLanguageConfig(1);
        } else if (id == MENU_PARENTAL_LOCK) {
            if (menuCheckParentalLock() == 0)
                guiShowParentalLockConfig();
        } else if (id == MENU_NET_CONFIG) {
            if (menuCheckParentalLock() == 0)
                guiShowNetConfig();
        } else if (id == MENU_NET_UPDATE) {
            if (menuCheckParentalLock() == 0)
                guiShowNetCompatUpdate();
        } else if (id == MENU_START_NBD) {
            if (menuCheckParentalLock() == 0)
                handleLwnbdSrv();
        } else if (id == MENU_ABOUT) {
            guiShowAbout();
        } else if (id == MENU_SAVE_CHANGES) {
            if (menuCheckParentalLock() == 0) {
                guiGameSaveOSDLanguageGlobalConfig(configGetByType(CONFIG_GAME));
#ifdef PADEMU
                guiGameSavePadEmuGlobalConfig(configGetByType(CONFIG_GAME));
                guiGameSavePadMacroGlobalConfig(configGetByType(CONFIG_GAME));
#endif
                saveConfig(CONFIG_OPL | CONFIG_NETWORK | CONFIG_GAME, 1);
                menuSetParentalLockCheckState(1); // Re-enable parental lock check.
            }
        } else if (id == MENU_EXIT) {
            if (guiMsgBox(_l(_STR_CONFIRMATION_EXIT), 1, NULL))
                sysExecExit();
        } else if (id == MENU_POWER_OFF) {
            if (guiMsgBox(_l(_STR_CONFIRMATION_POFF), 1, NULL))
                sysPowerOff();
        }

        // so the exit press wont propagate twice
        readPads();
    }
}

static void menuRenderElements(theme_element_t *elem)
{
    // selected_item can't be NULL here as we only allow to switch to "Main" rendering when there is at least one device activated
    _menuRequestConfig();

    WaitSema(menuSemaId);

    while (elem) {
        if (elem->drawElem) {
            if (gPS5Mode) {
                if (elem->type == ELEM_TYPE_BACKGROUND || elem->type == ELEM_TYPE_ITEMS_LIST) {
                    elem->drawElem(selected_item, selected_item->item->current, itemConfig, elem);
                }
            } else {
                elem->drawElem(selected_item, selected_item->item->current, itemConfig, elem);
            }
        }

        elem = elem->next;
    }
    SignalSema(menuSemaId);
}

void menuRenderMain(void)
{
    item_list_t *list = selected_item->item->userdata;

    if (list->mode == APP_MODE) {
        menuRenderElements(gTheme->appsMainElems.first);
        gTheme->itemsList = gTheme->appsItemsList;
    } else {
        menuRenderElements(gTheme->mainElems.first);
        gTheme->itemsList = gTheme->gamesItemsList;
    }
}

void menuHandleInputMain()
{
    if (gPS5Mode) {
        extern int gVMode;
        extern int gPS5TempVMode;
        extern int gPS5UISound;
        extern int gPS5ShowCoverImages;
        extern int gPS5ShowGamesLogo;
        extern int gPS5SortMode;
        if (ps5HandleUdpfsCheckDialogInput()) {
            return;
        }
        if (gPS5ActiveTab == 1 && (gPS5ControllerLogVisible || gPS5RemapOverlayVisible || gPS5BtManagerVisible || gPS5FmcbOverlayVisible)) {
            menuHandleInputMenu();
            return;
        }
        if (getKeyOn(KEY_L1)) {
            int prevTab = gPS5ActiveTab;
            sfxPlay(SFX_CURSOR);
            if (gPS5ActiveTab == 1) {
                if (gVMode != gPS5SavedVMode) {
                    gVMode = gPS5SavedVMode;
                    applyConfig(thmGetGuiValue(), -1, 1);
                }
                if (gPS5SavedUiSkin >= 0) {
                    gPS5UiSkin = gPS5SavedUiSkin;
                    gPS5TempUiSkin = gPS5SavedUiSkin;
                }
                gPS5UISound = gPS5SavedUISound;
                gPS5ShowCoverImages = gPS5SavedShowCoverImages;
                gPS5ShowGamesLogo = gPS5SavedShowGamesLogo;
                gPS5SortMode = gPS5SavedSortMode;
            }
            gPS5TempVMode = gPS5SavedVMode;
            gPS5TempGameGSM = gPS5SavedGameGSM;
            gPS5TempUISound = gPS5SavedUISound;
            gPS5TempShowCoverImages = gPS5SavedShowCoverImages;
            gPS5TempShowGamesLogo = gPS5SavedShowGamesLogo;
            gPS5TempSortMode = gPS5SavedSortMode;
#ifdef PADEMU
            gPS5TempControllerType = gPS5SavedControllerType;
            gPS5TempPortMode = gPS5SavedPortMode;
            gPS5TempRemapPreset = gPS5SavedRemapPreset;
            gPS5TempRemapLo = gPS5SavedRemapLo;
            gPS5TempRemapHi = gPS5SavedRemapHi;
#endif
            gPS5ActiveTab = gPS5ActiveTab == 1 ? 2 : 0;
            if (gPS5ActiveTab != prevTab) {
                int fromScr = prevTab == 1 ? P5_SCR_SETTINGS : (prevTab == 2 ? P5_SCR_APPS : P5_SCR_GAMES);
                int toScr = gPS5ActiveTab == 1 ? P5_SCR_SETTINGS : (gPS5ActiveTab == 2 ? P5_SCR_APPS : P5_SCR_GAMES);
                p5TransitionTrigger(fromScr, toScr, -1);
            }
            if (gPS5ActiveTab == 2)
                ps5QueueAppsScan(0);
            return;
        } else if (getKeyOn(KEY_R1)) {
            int prevTab = gPS5ActiveTab;
            sfxPlay(SFX_CURSOR);
            if (gPS5ActiveTab == 0) {
                gPS5ActiveTab = 2;
                p5TransitionTrigger(P5_SCR_GAMES, P5_SCR_APPS, 1);
                ps5QueueAppsScan(0);
                return;
            }
            if (gPS5ActiveTab == 2) {
                extern int gPS5SubSel;
                gPS5SavedVMode = gVMode; // Backup current resolution when switching to settings
                gPS5TempVMode = gVMode;
                gPS5SavedUiSkin = gPS5UiSkin;
                gPS5TempUiSkin = gPS5UiSkin;
                gPS5SavedGameGSM = ps5LoadGlobalGameGSM();
                gPS5TempGameGSM = gPS5SavedGameGSM;
                gPS5SavedUISound = gPS5UISound;
                gPS5TempUISound = gPS5UISound;
                gPS5SavedShowCoverImages = gPS5ShowCoverImages;
                gPS5TempShowCoverImages = gPS5ShowCoverImages;
                gPS5SavedShowGamesLogo = gPS5ShowGamesLogo;
                gPS5TempShowGamesLogo = gPS5ShowGamesLogo;
                gPS5SavedSortMode = gPS5SortMode;
                gPS5TempSortMode = gPS5SortMode;
#ifdef PADEMU
                gPS5SavedControllerType = guiGameGetPadEmuGlobalController();
                gPS5TempControllerType = gPS5SavedControllerType;
                gPS5SavedPortMode = guiGameGetPadEmuGlobalPortMode();
                gPS5TempPortMode = gPS5SavedPortMode;
                gPS5SavedRemapPreset = guiGameGetPadRemapGlobal(&gPS5SavedRemapLo, &gPS5SavedRemapHi);
                gPS5TempRemapPreset = gPS5SavedRemapPreset;
                gPS5TempRemapLo = gPS5SavedRemapLo;
                gPS5TempRemapHi = gPS5SavedRemapHi;
#endif
                ps5CopyUdpfsSettingsToTemp();
                {
                    extern int gPS5SettingsPage;
                    gPS5SettingsPage = 0;
                }
                gPS5SubSel = PS5_SET_CARD_COVERS;
            }
            gPS5ActiveTab = 1;
            if (prevTab != 1)
                p5TransitionTrigger(prevTab == 2 ? P5_SCR_APPS : P5_SCR_GAMES, P5_SCR_SETTINGS, 1);
            // Initialize mainMenuCurrent if needed
            if (!menuGetMainMenuCurrent()) {
                menuSetMainMenuCurrent(menuGetMainMenu());
            }
            return;
        }

        if (gPS5ActiveTab == 1) {
            menuHandleInputMenu();
            return;
        }

        if (gPS5ActiveTab == 2) {
            if (!gPS5AppsScanned && !gPS5AppsLoading)
                ps5QueueAppsScan(0);

            setButtonDelay(KEY_UP, 120);
            setButtonDelay(KEY_DOWN, 120);

            if (getKey(KEY_UP)) {
                if (gPS5AppsItemCount > 0) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AppsSelected = gPS5AppsSelected > 0 ? gPS5AppsSelected - 1 : gPS5AppsItemCount - 1;
                }
            } else if (getKey(KEY_DOWN)) {
                if (gPS5AppsItemCount > 0) {
                    sfxPlay(SFX_CURSOR);
                    gPS5AppsSelected = gPS5AppsSelected + 1 < gPS5AppsItemCount ? gPS5AppsSelected + 1 : 0;
                }
            } else if (getKeyOn(KEY_SQUARE)) {
                if (!gPS5AppsLoading) {
                    sfxPlay(SFX_CONFIRM);
                    ps5QueueAppsScan(1);
                } else {
                    sfxPlay(SFX_MESSAGE);
                }
            } else if (getKeyOn(KEY_CROSS)) {
                if (gPS5AppsItemCount > 0 && !gPS5AppsLoading) {
                    sfxPlay(SFX_CONFIRM);
                    ps5LaunchSelectedApp();
                } else {
                    sfxPlay(SFX_MESSAGE);
                }
            }
            return;
        }

        {
            int heldDirection = getKeyPressed(KEY_LEFT) ? -1 : (getKeyPressed(KEY_RIGHT) ? 1 : 0);
            int repeatDelay = PS5_CAROUSEL_REPEAT_DELAY;

            if (heldDirection == 0) {
                ps5CarouselHoldDirection = 0;
                ps5CarouselHoldStarted = 0;
            } else {
                clock_t now = clock();

                if (heldDirection != ps5CarouselHoldDirection) {
                    ps5CarouselHoldDirection = heldDirection;
                    ps5CarouselHoldStarted = now;
                } else if (now - ps5CarouselHoldStarted >= 5 * CLOCKS_PER_SEC) {
                    repeatDelay = PS5_CAROUSEL_REPEAT_DELAY_FAST;
                }
            }

            setButtonDelay(KEY_LEFT, repeatDelay);
            setButtonDelay(KEY_RIGHT, repeatDelay);
        }
        if (getKey(KEY_LEFT)) {
            ps5MenuMoveGame(-1);
        } else if (getKey(KEY_RIGHT)) {
            ps5MenuMoveGame(1);
        } else if (getKey(KEY_UP)) {
            extern void ps5MoveAlphabetGame(int direction);
            sfxPlay(SFX_CURSOR);
            gPS5CarouselNavInterrupt = 4;
            ps5MoveAlphabetGame(-1);
        } else if (getKey(KEY_DOWN)) {
            extern void ps5MoveAlphabetGame(int direction);
            sfxPlay(SFX_CURSOR);
            gPS5CarouselNavInterrupt = 4;
            ps5MoveAlphabetGame(1);
        }
    } else {
        if (getKey(KEY_LEFT)) {
            menuPrevH();
        } else if (getKey(KEY_RIGHT)) {
            menuNextH();
        } else if (getKey(KEY_UP)) {
            menuPrevV();
        } else if (getKey(KEY_DOWN)) {
            menuNextV();
        }
    }
    if (getKeyOn(KEY_CROSS)) {
        if (gPS5Mode && gPS5ActiveTab == 0 && ps5MenuGetActionGame() == NULL) {
            sfxPlay(SFX_MESSAGE);
        } else if (selected_item && selected_item->item && selected_item->item->execCross) {
            selected_item->item->execCross(selected_item->item);
        }
    } else if (getKeyOn(KEY_TRIANGLE)) {
        if (gPS5Mode && gPS5ActiveTab == 0 && ps5MenuGetActionGame() == NULL) {
            sfxPlay(SFX_MESSAGE);
        } else if (selected_item && selected_item->item && selected_item->item->execTriangle) {
            selected_item->item->execTriangle(selected_item->item);
        }
    } else if (getKeyOn(KEY_CIRCLE)) {
        if (selected_item && selected_item->item && selected_item->item->execCircle)
            selected_item->item->execCircle(selected_item->item);
    } else if (getKeyOn(KEY_SQUARE)) {
        if (gPS5Mode) {
            extern int gPS5ActiveTab;
            if (gPS5ActiveTab == 0) {
                extern unsigned int gPS5RefreshBusyFrame;
                extern int guiFrameId;
                if (gPS5UdpfsUiLoading || bdmIsDeviceLoading() || ioHasPendingRequests() || (gPS5RefreshBusyFrame && guiFrameId - (int)gPS5RefreshBusyFrame < 120)) {
                    sfxPlay(SFX_MESSAGE);
                } else {
                    sfxPlay(SFX_CONFIRM);
                    gPS5RefreshBusyFrame = guiFrameId;
                    if (gUDPFSStartMode != START_MODE_DISABLED)
                        ioPutRequest(IO_CUSTOM_SIMPLEACTION, &ps5ApplyUdpfsSettingsTask);
                    else
                        oplRefreshMergedGameList();
                }
            }
        } else {
            if (selected_item && selected_item->item && selected_item->item->execSquare)
                selected_item->item->execSquare(selected_item->item);
        }
    } else if (getKeyOn(KEY_START)) {
        if (!gPS5Mode) {
            // reinit main menu - show/hide items valid in the active context
            menuInitMainMenu();
            guiSwitchScreen(GUI_SCREEN_MENU);
        }
    } else if (getKeyOn(KEY_SELECT)) {
        if (!gPS5Mode && selected_item && selected_item->item && selected_item->item->refresh)
            selected_item->item->refresh(selected_item->item);
    } else if (getKey(KEY_L1)) {
        menuPrevPage();
    } else if (getKey(KEY_R1)) {
        menuNextPage();
    }

    // Last Played Auto Start
    if (!gPS5Mode && RemainSecs < 0) {
        DisableCron = 1; // Disable Counter
        if (gSelectButton == KEY_CIRCLE)
            selected_item->item->execCircle(selected_item->item);
        else
            selected_item->item->execCross(selected_item->item);
    }
}

void menuRenderInfo(void)
{
    item_list_t *list = selected_item->item->userdata;

    if (list->mode == APP_MODE) {
        menuRenderElements(gTheme->appsInfoElems.first);
        gTheme->itemsList = gTheme->appsItemsList;
    } else {
        menuRenderElements(gTheme->infoElems.first);
        gTheme->itemsList = gTheme->gamesItemsList;
    }
}

void menuHandleInputInfo()
{
    if (getKeyOn(KEY_CROSS)) {
        if (gSelectButton == KEY_CIRCLE)
            guiSwitchScreen(GUI_SCREEN_MAIN);
        else
            selected_item->item->execCross(selected_item->item);
    } else if (getKey(KEY_UP)) {
        menuPrevV();
    } else if (getKey(KEY_DOWN)) {
        menuNextV();
    } else if (getKeyOn(KEY_CIRCLE)) {
        if (gSelectButton == KEY_CROSS)
            guiSwitchScreen(GUI_SCREEN_MAIN);
        else
            selected_item->item->execCircle(selected_item->item);
    } else if (getKey(KEY_L1)) {
        menuPrevPage();
    } else if (getKey(KEY_R1)) {
        menuNextPage();
    }
}

static const char *ps5GameOptionValue(int menuID, char *buffer, int size)
{
    if (menuID >= GAME_PS5_MODE_BASE && menuID < GAME_PS5_MODE_BASE + COMPAT_MODE_COUNT) {
        snprintf(buffer, size, "%s", (ps5GameCompatMode & (1 << (menuID - GAME_PS5_MODE_BASE))) ? "On" : "Off");
        return buffer;
    }

    switch (menuID) {
        case GAME_PS5_GSM_RESOLUTION:
            ps5GameGSMLabel(ps5GameGSMSelection, buffer, size);
            break;
        case GAME_PS5_GSM_FIELDFIX:
            if (ps5GameGSMFieldFix < 0 || ps5GameGSMFieldFix >= PS5_GAME_GSM_FIELDFIX_COUNT)
                ps5GameGSMFieldFix = 0;
            snprintf(buffer, size, "%s", ps5GSMFieldFixNames[ps5GameGSMFieldFix]);
            break;
        case GAME_PS5_PADEMU_DRIVER:
            if (ps5GamePadEmuDriver < 0 || ps5GamePadEmuDriver >= PS5_GAME_PADDRIVER_COUNT)
                ps5GamePadEmuDriver = 0;
            snprintf(buffer, size, "%s", ps5PadDriverNames[ps5GamePadEmuDriver]);
            break;
        case GAME_PS5_PADEMU_PORT:
            if (ps5GamePadEmuPort <= 0 || ps5GamePadEmuPort > PADEMU_PORTMODE_COUNT)
                snprintf(buffer, size, "Global");
            else
                snprintf(buffer, size, "%s", ps5PortModeNames[ps5GamePadEmuPort - 1]);
            break;
        case GAME_PS5_PADEMU_REMAP:
            if (ps5GamePadRemap <= 0 || ps5GamePadRemap > PAD_REMAP_PRESET_COUNT)
                snprintf(buffer, size, "Global");
            else
                snprintf(buffer, size, "%s", ps5RemapPresetNames[ps5GamePadRemap - 1]);
            break;
        default:
            buffer[0] = '\0';
            break;
    }

    return buffer;
}

static int ps5ResolveCachedGameOptionSource(item_list_t **support, int *sourceId)
{
    item_list_t *cachedSupport = itemConfigSupport;
    const char *startup;
    int count, i;

    if (cachedSupport == NULL || !cachedSupport->enabled || sourceId == NULL || support == NULL || cachedSupport->itemGetCount == NULL)
        return 0;

    count = cachedSupport->itemGetCount(cachedSupport);
    if (itemConfigSourceId >= 0 && itemConfigSourceId < count) {
        startup = cachedSupport->itemGetStartup != NULL ? cachedSupport->itemGetStartup(cachedSupport, itemConfigSourceId) : NULL;
        if (itemConfigStartup[0] == '\0' || (startup != NULL && strcmp(startup, itemConfigStartup) == 0)) {
            *support = cachedSupport;
            *sourceId = itemConfigSourceId;
            return 1;
        }
    }

    if (itemConfigStartup[0] == '\0' || cachedSupport->itemGetStartup == NULL)
        return 0;

    for (i = 0; i < count; i++) {
        startup = cachedSupport->itemGetStartup(cachedSupport, i);
        if (startup != NULL && strcmp(startup, itemConfigStartup) == 0) {
            itemConfigSourceId = i;
            *support = cachedSupport;
            *sourceId = i;
            return 1;
        }
    }

    return 0;
}

static int ps5GameOptionsSourceIsAvailable(void)
{
    int sourceId;
    item_list_t *sourceSupport;
    opl_io_module_t *sourceModule;
    int encodedItem;

    if (itemConfigSupport != NULL && itemConfigSourceId >= 0) {
        if (!ps5ResolveCachedGameOptionSource(&sourceSupport, &sourceId))
            return 0;
        encodedItem = 1;
    } else {
        if (selected_item == NULL || selected_item->item == NULL || selected_item->item->current == NULL)
            return 0;

        if (selected_item->item->visible == 0)
            return 0;

        sourceId = selected_item->item->current->item.id;
        encodedItem = oplIsGameItemIdEncoded(sourceId);
        sourceSupport = selected_item->item->userdata;
        if (sourceSupport == NULL || sourceId < 0)
            return 0;

        if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId))
            return 0;
    }
    if (sourceSupport == NULL || sourceId < 0)
        return 0;

    sourceModule = (opl_io_module_t *)sourceSupport->owner;
    if (sourceModule == NULL)
        return 0;

    if (!encodedItem && sourceModule->menuItem.visible == 0)
        return 0;

    if (sourceSupport->itemGetCount && sourceId >= sourceSupport->itemGetCount(sourceSupport))
        return 0;

    return 1;
}

void menuRenderGameMenu()
{
    extern int gPS5Mode;

    if (gPS5Mode) {
        extern int guiFrameId;
        submenu_list_t *it;
        int count = 0, selected = 0, index = 0;
        int ps5Width, ps5Height;
        char value[64];
        int listX, labelX, listY, rowW, footerY;
        int rowStep = 40;
        int footerTop;
        int listTop = 98;
        int listBottom = 396;
        int listScrollOffset = 0;
        int focusY = 0;
        int semiBoldFont = thmGetPS5SemiBoldFont();
        int headerFont = thmGetPS5HeaderFont();

        rmGetScreenExtents(&ps5Width, &ps5Height);
        footerTop = ps5Height - 42;
        listX = 48;
        listY = listTop;
        labelX = listX + 24;
        rowW = ps5Width - labelX - 48;
        footerY = ps5Height - 19;

        p5TransitionTick();
        p5DrawBackdrop(P5_BG_OPTIONS, guiFrameId);

        if (!ps5GameOptionsSourceIsAvailable()) {
            extern int gPS5ActiveTab;
            gPS5ActiveTab = 0;
            gameMenuCurrent = gameMenu;
            guiSwitchScreen(GUI_SCREEN_MAIN);
            return;
        }

        if (!gameMenu || selected_item->item->current == NULL)
            return;

        if (!gameMenuCurrent)
            gameMenuCurrent = gameMenu;

        for (it = gameMenu; it; it = it->next, count++) {
            if (it == gameMenuCurrent)
                selected = index;
            index++;
        }

        focusY = listTop + (selected * rowStep);
        if (focusY > listBottom)
            listScrollOffset = focusY - listBottom;
        else if (focusY < listTop)
            listScrollOffset = focusY - listTop;
        listY -= listScrollOffset;

        index = 0;
        for (it = gameMenu; it; it = it->next, index++) {
            int ox = p5TransitionContentOffsetX(index);
            int oy = p5TransitionContentOffsetY(index);
            int y = listY + index * rowStep + oy;
            int focused = (selected == index);
            int rowFont = focused ? semiBoldFont : gTheme->fonts[1];
            char valFormatted[80];

            if (y < listTop - rowStep || y > listBottom + rowStep)
                continue;

            p5DrawSlantedBar(labelX - 12 + ox, y - 16, rowW + 22, 32, focused, 0, guiFrameId);
            fntRenderString(rowFont, labelX + 6 + ox, y, ALIGN_LEFT | ALIGN_VCENTER, 0, 0, submenuItemGetText(&it->item),
                            focused ? P5_COL_WHITE : P5_COL_MUTED);
            ps5GameOptionValue(it->item.id, value, sizeof(value));
            snprintf(valFormatted, sizeof(valFormatted), "< %s >", value);
            p5DrawToggleBox(rowFont, labelX + rowW + ox, y, valFormatted, focused);
        }

        /* Header banner: Persona 5 angled ribbon vs Classic PS5 minimalist black bar */
        if (p5SkinIsPersona5()) {
            rmDrawQuadColor(0.0f, 0.0f, 640.0f, 0.0f, 0.0f, 70.0f, 640.0f, 60.0f, GS_SETREG_RGBA(0x08, 0x08, 0x08, 0x7A));
            rmDrawQuadColor(0.0f, 70.0f, 640.0f, 60.0f, 0.0f, 73.0f, 640.0f, 63.0f, P5_COL_WHITE);
            rmDrawQuadColor(0.0f, 73.0f, 640.0f, 63.0f, 0.0f, 76.0f, 640.0f, 66.0f, P5_COL_RED);
        } else {
            rmDrawRectPrecise(0, 0, 640, 72, GS_SETREG_RGBA(0x00, 0x00, 0x00, 0x80));
            rmDrawRectPrecise(0, 72, 640, 1, GS_SETREG_RGBA(0x38, 0x38, 0x38, 0x48));
        }
        {
            const char *gameTitle = submenuItemGetText(&selected_item->item->current->item);
            char fittedTitle[96];
            int artW = 48;
            int artH = 48;
            int artX = 34;
            int artY = 12;
            int titleX = artX + artW + 18;

            strncpy(fittedTitle, gameTitle, sizeof(fittedTitle) - 1);
            fittedTitle[sizeof(fittedTitle) - 1] = '\0';
            fntFitString(headerFont, fittedTitle, ps5Width - titleX - 160);

            drawPS5GameHeaderArtwork(gameTitle, artX, artY, artW, artH);
            fntRenderString(headerFont, titleX, 12, ALIGN_LEFT, 0, 0, fittedTitle, P5_COL_WHITE);
            p5DrawRansomText(semiBoldFont, titleX, 38, p5SkinIsPersona5() ? "GAME OPTIONS" : "Game Options", 1, 220);
        }

        p5DrawFooterStrip(footerTop);
        {
            int nextX = p5DrawHintBadge(CROSS_ICON, "Play", semiBoldFont, 26, footerY, 1);
            p5DrawHintBadge(SQUARE_ICON, "Save", semiBoldFont, nextX, footerY, 1);
            p5DrawRightHintBadge(CIRCLE_ICON, "Close", semiBoldFont, ps5Width - 26, footerY, 1);
        }
        p5TransitionDrawOverlay(guiFrameId);
        return;
    }

    guiDrawBGPlasma();

    if (!gameMenu)
        return;

    // If the device menu that has the selected game suddenly goes invisible (device was removed), switch
    // back to the game list menu.
    if (selected_item->item->visible == 0) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
        return;
    }

    // If we enter the game settings menu and there's no selected item bail out. I'm not entirely sure how we get into
    // this state but it seems to happen on some consoles when transitioning from the game settings menu back to the game
    // list menu.
    if (selected_item->item->current == NULL)
        return;

    // draw the animated menu
    if (!gameMenuCurrent)
        gameMenuCurrent = gameMenu;

    submenu_list_t *it = gameMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == gameMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position

    // game title
    fntRenderString(gTheme->fonts[0], 320, 20, ALIGN_CENTER, 0, 0, selected_item->item->current->item.text, gTheme->selTextColor);

    // config source
    char *cfgSource = gameConfigSource();
    fntRenderString(gTheme->fonts[0], 320, 40, ALIGN_CENTER, 0, 0, cfgSource, gTheme->textColor);

    // settings list
    for (it = gameMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
        if (cp == (GAME_SAVE_CHANGES - 1) || cp == (GAME_REMOVE_CHANGES - 1))
            y += spacing / 2;
    }

    // hints
    guiDrawSubMenuHints();
}

static void ps5GameOptionChange(int menuID, int direction)
{
    if (menuID >= GAME_PS5_MODE_BASE && menuID < GAME_PS5_MODE_BASE + COMPAT_MODE_COUNT) {
        ps5GameCompatMode ^= (1 << (menuID - GAME_PS5_MODE_BASE));
        return;
    }

    switch (menuID) {
        case GAME_PS5_GSM_RESOLUTION:
            ps5GameGSMSelection = ps5GameGSMStep(ps5GameGSMSelection, direction, 1);
            break;
        case GAME_PS5_GSM_FIELDFIX:
            ps5GameGSMFieldFix += direction;
            if (ps5GameGSMFieldFix < 0)
                ps5GameGSMFieldFix = PS5_GAME_GSM_FIELDFIX_COUNT - 1;
            else if (ps5GameGSMFieldFix >= PS5_GAME_GSM_FIELDFIX_COUNT)
                ps5GameGSMFieldFix = 0;
            break;
        case GAME_PS5_PADEMU_DRIVER:
            ps5GamePadEmuDriver += direction;
            if (ps5GamePadEmuDriver < 0)
                ps5GamePadEmuDriver = PS5_GAME_PADDRIVER_COUNT - 1;
            else if (ps5GamePadEmuDriver >= PS5_GAME_PADDRIVER_COUNT)
                ps5GamePadEmuDriver = 0;
            break;
        case GAME_PS5_PADEMU_PORT:
            ps5GamePadEmuPort += direction;
            if (ps5GamePadEmuPort < 0)
                ps5GamePadEmuPort = PADEMU_PORTMODE_COUNT;
            else if (ps5GamePadEmuPort > PADEMU_PORTMODE_COUNT)
                ps5GamePadEmuPort = 0;
            break;
        case GAME_PS5_PADEMU_REMAP:
            ps5GamePadRemap += direction;
            if (ps5GamePadRemap < 0)
                ps5GamePadRemap = PAD_REMAP_PRESET_COUNT;
            else if (ps5GamePadRemap > PAD_REMAP_PRESET_COUNT)
                ps5GamePadRemap = 0;
            break;
    }
}

void menuHandleInputGameMenu()
{
    if (!gameMenu)
        return;

    if (!gameMenuCurrent)
        gameMenuCurrent = gameMenu;

    if (gPS5Mode) {
        int menuID;
        int sourceId = selected_item->item->current != NULL ? selected_item->item->current->item.id : -1;
        item_list_t *sourceSupport = selected_item->item->userdata;

        if (!ps5GameOptionsSourceIsAvailable()) {
            extern int gPS5ActiveTab;
            gPS5ActiveTab = 0;
            gameMenuCurrent = gameMenu;
            guiSwitchScreen(GUI_SCREEN_MAIN);
            return;
        }

        if (itemConfigSupport != NULL && itemConfigSourceId >= 0) {
            if (!ps5ResolveCachedGameOptionSource(&sourceSupport, &sourceId))
                return;
        } else if (sourceSupport != NULL && sourceId >= 0) {
            if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId))
                return;
        }

        if (getKey(KEY_UP)) {
            sfxPlay(SFX_CURSOR);
            if (gameMenuCurrent->prev)
                gameMenuCurrent = gameMenuCurrent->prev;
            else
                while (gameMenuCurrent->next)
                    gameMenuCurrent = gameMenuCurrent->next;
        }

        if (getKey(KEY_DOWN)) {
            sfxPlay(SFX_CURSOR);
            if (gameMenuCurrent->next)
                gameMenuCurrent = gameMenuCurrent->next;
            else
                gameMenuCurrent = gameMenu;
        }

        menuID = gameMenuCurrent->item.id;
        if (getKey(KEY_LEFT)) {
            sfxPlay(SFX_CURSOR);
            ps5GameOptionChange(menuID, -1);
        } else if (getKey(KEY_RIGHT)) {
            sfxPlay(SFX_CURSOR);
            ps5GameOptionChange(menuID, 1);
        } else if (getKeyOn(KEY_CROSS)) {
            sfxPlay(SFX_CONFIRM);
            ps5GameOptionsSave(itemConfig);
            if (sourceSupport != NULL && sourceId >= 0) {
                if (!(sourceSupport->mode >= BDM_MODE && sourceSupport->mode < UDPFS_MODE))
                    ps5DrawLaunchLoadingTransition();
                sourceSupport->itemLaunch(sourceSupport, sourceId, itemConfig);
            }
            readPads();
        } else if (getKeyOn(KEY_SQUARE)) {
            sfxPlay(SFX_CONFIRM);
            ps5GameOptionsSave(itemConfig);
            menuSaveConfig();
            guiMsgBox(_l(_STR_GAME_SETTINGS_SAVED), 0, NULL);
            ps5GameOptionsLoad(gameMenuLoadConfig(NULL));
            readPads();
        }

        if (getKeyOn(KEY_CIRCLE) || getKeyOn(KEY_START))
            guiSwitchScreen(GUI_SCREEN_MAIN);

        return;
    }

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (gameMenuCurrent->prev)
            gameMenuCurrent = gameMenuCurrent->prev;
        else // rewind to the last item
            while (gameMenuCurrent->next)
                gameMenuCurrent = gameMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (gameMenuCurrent->next)
            gameMenuCurrent = gameMenuCurrent->next;
        else
            gameMenuCurrent = gameMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int menuID = gameMenuCurrent->item.id;
        int sourceId = selected_item->item->current->item.id;
        item_list_t *sourceSupport = selected_item->item->userdata;

        if (!oplResolveGameItem(sourceId, sourceSupport, &sourceSupport, &sourceId)) {
            sfxPlay(SFX_MESSAGE);
            return;
        }

        sfxPlay(SFX_CONFIRM);

        if (menuID == GAME_COMPAT_SETTINGS) {
            guiGameShowCompatConfig(sourceId, sourceSupport, itemConfig);
        } else if (menuID == GAME_CHEAT_SETTINGS) {
            guiGameShowCheatConfig();
        } else if (menuID == GAME_GSM_SETTINGS) {
            guiGameShowGSConfig();
        } else if (menuID == GAME_VMC_SETTINGS) {
            guiGameShowVMCMenu(sourceId, sourceSupport);
#ifdef PADEMU
        } else if (menuID == GAME_PADEMU_SETTINGS) {
            guiGameShowPadEmuConfig(0);
        } else if (menuID == GAME_PADMACRO_SETTINGS) {
            guiGameShowPadMacroConfig(0);
#endif
        } else if (menuID == GAME_OSD_LANGUAGE_SETTINGS) {
            guiGameShowOSDLanguageConfig(0);
        } else if (menuID == GAME_SAVE_CHANGES) {
            if (guiGameSaveConfig(itemConfig, sourceSupport))
                configSetInt(itemConfig, CONFIG_ITEM_CONFIGSOURCE, CONFIG_SOURCE_USER);
            menuSaveConfig();
            saveConfig(CONFIG_GAME, 0);
            guiMsgBox(_l(_STR_GAME_SETTINGS_SAVED), 0, NULL);
            guiGameLoadConfig(sourceSupport, gameMenuLoadConfig(NULL));
        } else if (menuID == GAME_TEST_CHANGES) {
            guiGameTestSettings(sourceId, sourceSupport, itemConfig);
        } else if (menuID == GAME_REMOVE_CHANGES) {
            if (guiGameShowRemoveSettings(itemConfig, configGetByType(CONFIG_GAME))) {
                guiGameLoadConfig(sourceSupport, gameMenuLoadConfig(NULL));
            }
        } else if (menuID == GAME_RENAME_GAME) {
            menuRenameGame(&gameMenu);
        } else if (menuID == GAME_DELETE_GAME) {
            menuDeleteGame(&gameMenu);
        }
        // so the exit press wont propagate twice
        readPads();
    }

    if (getKeyOn(KEY_START) || getKeyOn(gSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE)) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
    }
}

void menuRenderAppMenu()
{
    guiDrawBGPlasma();

    if (!appMenu)
        return;

    // draw the animated menu
    if (!appMenuCurrent)
        appMenuCurrent = appMenu;

    submenu_list_t *it = appMenu;

    // calculate the number of items
    int count = 0;
    int sitem = 0;
    for (; it; count++, it = it->next) {
        if (it == appMenuCurrent)
            sitem = count;
    }

    int spacing = 25;
    int y = (gTheme->usedHeight >> 1) - (spacing * (count >> 1));
    int cp = 0; // current position

    // app title
    fntRenderString(gTheme->fonts[0], 320, 20, ALIGN_CENTER, 0, 0, selected_item->item->current->item.text, gTheme->selTextColor);

    for (it = appMenu; it; it = it->next, cp++) {
        // render, advance
        fntRenderString(gTheme->fonts[0], 320, y, ALIGN_CENTER, 0, 0, submenuItemGetText(&it->item), (cp == sitem) ? gTheme->selTextColor : gTheme->textColor);
        y += spacing;
    }

    // hints
    guiDrawSubMenuHints();
}

void menuHandleInputAppMenu()
{
    if (!appMenu)
        return;

    if (!appMenuCurrent)
        appMenuCurrent = appMenu;

    if (getKey(KEY_UP)) {
        sfxPlay(SFX_CURSOR);
        if (appMenuCurrent->prev)
            appMenuCurrent = appMenuCurrent->prev;
        else // rewind to the last item
            while (appMenuCurrent->next)
                appMenuCurrent = appMenuCurrent->next;
    }

    if (getKey(KEY_DOWN)) {
        sfxPlay(SFX_CURSOR);
        if (appMenuCurrent->next)
            appMenuCurrent = appMenuCurrent->next;
        else
            appMenuCurrent = appMenu;
    }

    if (getKeyOn(gSelectButton)) {
        // execute the item via looking at the id of it
        int menuID = appMenuCurrent->item.id;

        sfxPlay(SFX_CONFIRM);

        if (menuID == 0) {
            menuRenameGame(&appMenu);
        } else if (menuID == 1) {
            menuDeleteGame(&appMenu);
        }
        // so the exit press wont propagate twice
        readPads();
    }

    if (getKeyOn(KEY_START) || getKeyOn(gSelectButton == KEY_CIRCLE ? KEY_CROSS : KEY_CIRCLE)) {
        guiSwitchScreen(GUI_SCREEN_MAIN);
    }
}

submenu_list_t *menuGetMainMenu(void)
{
    return mainMenu;
}

submenu_list_t *menuGetMainMenuCurrent(void)
{
    return mainMenuCurrent;
}

void menuSetMainMenuCurrent(submenu_list_t *item)
{
    mainMenuCurrent = item;
}

menu_list_t *menuGetSelectedItem(void)
{
    return selected_item;
}
