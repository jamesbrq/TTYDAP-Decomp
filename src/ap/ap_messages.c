// AP: the message side of the mod (include/ap/messages.h; ap/archive/PLAN-mod-port.md phase 8a). Ported from TTYDAP
// rel/source/OWR.cpp: msgSearchHook and badgeFpDescription, MsgAnalizeHook, msgWindow_Entry_Hook and the number
// prompt window (handleNumericInput, numericWindow_Main, numericWindow_Disp, replaceMultipleCharacters). The hooks
// are direct calls from msgdrv.c now.
//
// The mod's MessageData / TextCommand are MsgWinData / MsgChar: its TextCommand flags, type, char_or_param1,
// param2, param3 are value, glyph, x, y, iconY. Its MessageData.command_count is the word at 0x10, nextEntry here
// (the playback position, 0 after the parse), not charCount: MsgAnalize's insert therefore overwrites entry 0 with
// the 0xFFF0 entry and sets nextEntry to 1 (playback starts after it), which is how msgWindow_Entry finds it. Kept
// as the mod has it. Its Window.alpha (0x4) is WindowEntry.priority, and Window.param (0x8) is type.

#include "ap/messages.h"
#include "ap/state.h"
#include "ap/util.h"
#include "data/item_data.h"
#include "driver/dispdrv.h"
#include "driver/icondrv.h"
#include "driver/msgdrv.h"
#include "driver/swdrv.h"
#include "driver/windowdrv.h"
#include "icon_ids.h"
#include "manager/fontmgr.h"
#include "mario/mario_pouch.h"
#include "pmario_sound.h"
#include "seq/seq_mapchange.h"
#include "system.h"
#include "libc_decls.h"
#include <dolphin/gx.h>
#include <dolphin/pad.h>
#include <string.h>

// msgdrv.c: the game's functions (AP_MOD)
const char* msgSearch_vanilla(const char* tag);           // msgdrv.c: the game's msgSearch
void msgAnalize_vanilla(smartEntry* smart, char* msg);     // msgdrv.c: the game's msgAnalize
s32 ap_msgMain(smartEntry* smart);
BOOL ap_msgDisp(smartEntry* smart, u8 alpha, f32 x, f32 y);

#define NUMSELECT_GLYPH 0xFFF0 // the prompt's entry: x initial, y min, iconY max, value the step

ApNumericInput ap_numericInput;
s8 ap_badgeVanillaFp[AP_BADGE_FP_COUNT];

// --- msgSearch ---

/**
 * A badge's menu description states its vanilla FP cost: "2 FP are required" (English), "pour 2 PF" (French,
 * Italian, Spanish), "2 BP kostet" (German), "ＦＰは『２』" (Japanese, a full-width digit). The cost a randomized
 * badge really has goes in its place: the vanilla number only where it stands right before the FP word or, in
 * Japanese, in the 『』 after ＦＰ (other numbers in the text, like JP's "２コいじょう", stay).
 */
static const char* badgeFpDescription(const char* msgKey, const char* msg) {
    static char buffers[2][512];
    static s32 next = 0;
    ApState* st = ap_state();
    s32 i;
    ItemData* item;
    s32 vanilla;
    s32 now;
    u32 n;
    char* out;
    char* w;
    const u8* u;
    u32 p;
    u32 q;
    u32 b;

    if (st == NULL || st->apSettings == NULL || !st->apSettings->badgeFP || strncmp(msgKey, "menu_", 5) != 0) {
        return msg;
    }
    for (i = 0; i < AP_BADGE_FP_COUNT; i++) {
        item = &itemDataTable[ITEM_POWER_JUMP + i];
        if (item->menu_description == NULL || strcmp(item->menu_description, msgKey) != 0) {
            continue;
        }
        vanilla = ap_badgeVanillaFp[i];
        now = item->battle_params != NULL ? item->battle_params->baseFpCost : vanilla;
        if (now == vanilla || vanilla < 0 || vanilla > 9 || now < 0 || now > 9) {
            return msg;
        }
        n = strlen(msg);
        if (n >= sizeof(buffers[0])) {
            return msg;
        }
        out = buffers[next];
        next ^= 1;
        memcpy(out, msg, n + 1);
        // English Charge / Charge P: "requires one FP" in words
        if (vanilla == 1) {
            w = strstr(out, "one FP");
            if (w != NULL) {
                w[0] = (char)('0' + now);
                memmove(w + 1, w + 3, strlen(w + 3) + 1);
                return out;
            }
        }
        u = (const u8*)out;
        for (p = 0; p < n; p++) {
            // ASCII: "<cost> FP" / "<cost> PF" / "<cost> BP" (Shift-JIS trail bytes are never 0x30-0x39)
            if (out[p] == '0' + vanilla && (p == 0 || out[p - 1] < '0' || out[p - 1] > '9') &&
                (out[p + 1] < '0' || out[p + 1] > '9')) {
                q = p + 1;
                while (out[q] == ' ') {
                    q++;
                }
                if ((out[q] == 'F' && out[q + 1] == 'P') || (out[q] == 'P' && out[q + 1] == 'F') ||
                    (out[q] == 'B' && out[q + 1] == 'P')) {
                    out[p] = (char)('0' + now);
                    return out;
                }
            }
            // Japanese: 『<full-width cost>』 (81 77, 82 4F+d, 81 78) with ＦＰ (82 65 82 6F) just before
            if (p + 5 < n && u[p] == 0x81 && u[p + 1] == 0x77 && u[p + 2] == 0x82 && u[p + 3] == 0x4F + vanilla &&
                u[p + 4] == 0x81 && u[p + 5] == 0x78) {
                for (b = p >= 10 ? p - 10 : 0; b + 3 < p; b++) {
                    if (u[b] == 0x82 && u[b + 1] == 0x65 && u[b + 2] == 0x82 && u[b + 3] == 0x6F) {
                        out[p + 3] = (char)(0x4F + now);
                        return out;
                    }
                }
            }
        }
        return msg; // no stated cost found: as it is
    }
    return msg;
}

static const char kNoMessages[] = "<col ff0000ff>No messages.";
static const char* const kPartnerSuffixes[] = {"kur", "nok", "win", "yos", "viv", "bom", "chu"};
#define PARTNER_SUFFIX_COUNT (sizeof(kPartnerSuffixes) / sizeof(kPartnerSuffixes[0]))

const char* ap_messages_Search(const char* msgKey) {
    const char* msg;
    u32 len;
    BOOL partnerKey;
    u32 i;
    char fallback[64];
    const char* alt;

    if (!strncmp(msgKey, "stg4_jin_19", 11) && strcmp(msgKey, "stg4_jin_19_select")) {
        return msgSearch_vanilla("stg4_jin_19_viv");
    }
    if (!strncmp(msgKey, "stg4_jin_33", 11)) {
        return msgSearch_vanilla("stg4_jin_33_viv");
    }
    if (!strncmp(msgKey, "stg4_jin_34", 11)) {
        return msgSearch_vanilla("stg4_jin_34_viv");
    }
    if (!strncmp(msgKey, "stg4_jin_36", 11)) {
        return msgSearch_vanilla("stg4_jin_36_viv");
    }
    if (!strncmp(msgKey, "stg4_jin_38", 11)) {
        return msgSearch_vanilla("stg4_jin_38_viv");
    }
    if (!strcmp(msgKey, "stg6_rsh_diary_01")) {
        // the question whether to read the diary, off the train
        if (strcmp(_next_area, "rsh")) {
#if VERSION == VERSION_JP
            return "\x82\xD3\x82\xB5\x82\xAC\x82\xC8\x81\x40\x82\xBF\x82\xA9\x82\xE7\x82\xC5\n\x82\xC9\x82\xC1\x82\xAB"
                   "\x82\xAA\x81\x40\x82\xD0\x82\xE7\x82\xAF\x82\xC8\x82\xA2\n<o>";
#else
            return "An unseen force prevents\n"
                   "you from opening the diary.\n<o>";
#endif
        }
    }
    if (strcmp(msgKey, "stg6_rsh_diary_01_yn") == 0) {
        // its yes/no answers, off the train
        if (strcmp(_next_area, "rsh") != 0) {
#if VERSION == VERSION_JP
            return "<select 0 1 150 40>\n\x82\xB4\x82\xF1\x82\xCB\x82\xF1\n\x82\xB5\x82\xA9\x82\xBD\x82\xC8\x82\xA2";
#else
            return "<select 0 0 0 40>Dang\n"
                   "Shoot";
#endif
        }
    }

    msg = badgeFpDescription(msgKey, msgSearch_vanilla(msgKey));

    // Partner lines (evt_msg_print_party / evt_msg_print_battle_party) append the current partner's suffix to the
    // key, and vanilla only ships the partners you could have there (e.g. the first Iron Clefts fight has
    // stg3_tou_266_kur/_nok/_win but no _yos). Fall back to another partner's line instead of "No messages.".
    if (strncmp(msg, kNoMessages, sizeof(kNoMessages) - 1) != 0) {
        return msg;
    }
    len = strlen(msgKey);
    if (len < 5 || len >= 64 || msgKey[len - 4] != '_') {
        return msg;
    }
    partnerKey = FALSE;
    for (i = 0; i < PARTNER_SUFFIX_COUNT; i++) {
        partnerKey |= strcmp(&msgKey[len - 3], kPartnerSuffixes[i]) == 0;
    }
    if (!partnerKey) {
        return msg;
    }
    memcpy(fallback, msgKey, len + 1);
    for (i = 0; i < PARTNER_SUFFIX_COUNT; i++) {
        memcpy(&fallback[len - 3], kPartnerSuffixes[i], 4);
        alt = msgSearch_vanilla(fallback);
        if (strncmp(alt, kNoMessages, sizeof(kNoMessages) - 1) != 0) {
            return alt;
        }
    }
    return msg;
}

// --- the number prompt ---

void ap_messages_Analize(smartEntry* smart, char* text) {
    MsgWinData* data;
    MsgChar* commands;
    const char* pos;
    const char* end;
    s32 tagsProcessed;
    s32 minVal;
    s32 maxVal;
    s32 initialVal;
    s32 stepVal;
    s32 parsed;
    u32 commandCount;
    u32 insertPos;
    u32 i;
    MsgChar* newCmd;

    if (smart == NULL || text == NULL) {
        return;
    }
    msgAnalize_vanilla(smart, text);
    if (!strstr(text, "<numselect")) {
        return;
    }
    data = (MsgWinData*)smart->address;
    if (data == NULL || (u32)data->nextEntry > 1000) {
        return;
    }
    if (!ap_ptrIsValid(data)) {
        return;
    }
    commands = data->entries;
    pos = text;
    tagsProcessed = 0;
    while ((pos = strstr(pos, "<numselect")) != NULL && tagsProcessed < 3) {
        end = strchr(pos, '>');
        if (end == NULL) {
            break;
        }
        minVal = 0;
        maxVal = 99;
        initialVal = 0;
        stepVal = 1;
        parsed = sscanf(pos + 10, " %ld %ld %ld %ld", &minVal, &maxVal, &initialVal, &stepVal);
        if (swByteGet(1724) > 0) { // the value the prompt opens with, once
            initialVal = swByteGet(1724);
            swByteSet(1724, 0);
        }
        if (parsed < 3 || minVal > maxVal || stepVal <= 0) {
            pos = end + 1;
            continue;
        }

        // insert before the END entry (the count the mod uses: see the top)
        commandCount = (u32)data->nextEntry;
        insertPos = commandCount;
        for (i = 0; i < commandCount; i++) {
            if (commands[i].glyph == MSG_GLYPH_END) {
                insertPos = i;
                break;
            }
        }
        if (insertPos >= 999) {
            break;
        }
        if (insertPos < commandCount) {
            memmove(&commands[insertPos + 1], &commands[insertPos], (commandCount - insertPos) * sizeof(MsgChar));
        }
        newCmd = &commands[insertPos];
        memset(newCmd, 0, sizeof(MsgChar));
        newCmd->value = (u32)stepVal;
        newCmd->glyph = NUMSELECT_GLYPH;
        newCmd->x = (s16)initialVal;
        newCmd->y = (s16)minVal;
        newCmd->iconY = (s16)maxVal;
        newCmd->scale = 1.0f;
        data->nextEntry = (s32)(commandCount + 1);
        tagsProcessed++;
        pos = end + 1;
    }
}

/** Writes value (3 characters, "%3d") over the 3 entries from startIndex. */
static void replaceMultipleCharacters(smartEntry* smart, u32 startIndex, s32 value) {
    char newChars[4];
    MsgWinData* data;
    u32 commandCount;
    MsgChar* cmd;
    s32 i;
    char c;

    ap_util_snprintf(newChars, sizeof(newChars), "%3d", value);
    data = (MsgWinData*)smart->address;
    commandCount = (u32)data->nextEntry;
    for (i = 0; i < 3 && (startIndex + i) < commandCount; i++) {
        cmd = &data->entries[startIndex + i];
        if (cmd->glyph >= 0xFFF4) {
            continue;
        }
        if (i == 0) {
            cmd->x = 0;
            cmd->y = -10;
        }
        c = newChars[i];
        if (c == ' ') {
            cmd->glyph = 0x0000;
            cmd->value &= ~(0x08 | 0x02);
        } else if (c >= '0' && c <= '9') {
#if VERSION == VERSION_JP
            // the JP font's glyphs aren't the US ones: msgAnalize draws an ASCII digit in Japanese as the full-width
            // digit (Shift-JIS 0x824F + digit)
            cmd->glyph = kanjiSearch((u16)(0x824F + (c - '0')));
#else
            cmd->glyph = 0x0053 + (c - '0');
#endif
            cmd->value = 0x08;
        }
    }
}

static void handleNumericInput(void) {
    u32 btnTrg = keyGetButtonTrg(0);
    u32 btnRep = keyGetButtonRep(0);
    u32 dirTrg = keyGetDirTrg(0);
    u32 dirRep = keyGetDirRep(0);
    BOOL upPressed = ((btnTrg | btnRep) & PAD_BUTTON_UP) || ((dirTrg | dirRep) & 0x1000);
    BOOL downPressed = ((btnTrg | btnRep) & PAD_BUTTON_DOWN) || ((dirTrg | dirRep) & 0x2000);
    ApNumericInput* input = &ap_numericInput;
    s32 currentValue = input->currentValue;
    s32 oldValue = currentValue;
    s32 minValue = input->minValue;
    s32 maxValue = input->maxValue;
    s32 stepSize = input->stepSize;

    if (upPressed) {
        if (currentValue + stepSize <= maxValue) {
            currentValue += stepSize;
        }
    } else if (downPressed) {
        if (currentValue - stepSize >= minValue) {
            currentValue -= stepSize;
        }
    } else {
        return;
    }
    if (currentValue < minValue) {
        currentValue = input->minValue;
    } else if (currentValue > maxValue) {
        currentValue = maxValue;
    }
    input->currentValue = (s16)currentValue;
    if (oldValue != currentValue) {
        psndSFXOn((const char*)0x20005);
    }
}

static void numericWindow_Disp(CameraId cameraId, void* user) {
    const WindowEntry* window = (const WindowEntry*)user;
    GXColor fogColor;
    GXColor frameColor;
    u8 alpha;
    f32 widthHalf;
    f32 textX;
    f32 textY;
    f32 windowPosX;
    Vec upArrowPos;
    Vec downArrowPos;

    (void)cameraId;
    fogColor.r = 0x66;
    fogColor.g = 0x06;
    fogColor.b = 0x42;
    fogColor.a = 0x80;
    GXSetFog(GX_FOG_NONE, 0.0f, 0.0f, 0.0f, 0.0f, fogColor);

    alpha = (u8)(window->priority & 0xFF); // the mod's Window.alpha
    frameColor.r = 0xFF;
    frameColor.g = 0xFF;
    frameColor.b = 0xFF;
    frameColor.a = alpha;
    windowDispGX_Waku_col(window->x, window->y, window->width, window->height, 30.0f, 0, frameColor);
    replaceMultipleCharacters(window->userdata, 0, ap_numericInput.currentValue);

    widthHalf = window->width / 2.0f;
    textX = window->x + (widthHalf - 30.0f);
    textY = window->y - (window->height / 4.0f);
    ap_msgDisp(window->userdata, alpha, textX, textY);

    // the arrows
    windowPosX = window->x + widthHalf;
    upArrowPos.x = windowPosX;
    upArrowPos.y = window->y - 15.0f;
    upArrowPos.z = 0.0f;
    downArrowPos.x = windowPosX;
    downArrowPos.y = (window->y - window->height) - 20.0f;
    downArrowPos.z = 0.0f;
    iconDispGxAlpha(&upArrowPos, 0x10, 0.8f, ICON_ARROW_UP, alpha);
    iconDispGxAlpha(&downArrowPos, 0x10, 0.8f, ICON_ARROW_DOWN, alpha);
}

static void numericWindow_Main(WindowEntry* window) {
    ApNumericInput* input = &ap_numericInput;
    s32 windowAlpha;
    u32 btnTrg;

    ap_msgMain(window->userdata);
    windowAlpha = window->priority; // the mod's Window.alpha
    switch (window->state) {
        case 5: // fade in
            windowAlpha = windowAlpha + 25 < 255 ? windowAlpha + 25 : 255;
            window->priority = (s16)windowAlpha;
            if (windowAlpha >= 255) {
                window->state = 1;
            }
            break;
        case 1: // active
            handleNumericInput();
            btnTrg = keyGetButtonTrg(0);
            if (btnTrg & PAD_BUTTON_A) {
                input->selectedValue = input->currentValue;
                window->state = 7;
                psndSFXOn((const char*)0x20012);
            } else if (btnTrg & PAD_BUTTON_B) {
                input->selectedValue = -1;
                window->state = 7;
                psndSFXOn((const char*)0x20013);
            }
            break;
        case 7: // fade out
            if (windowAlpha <= 0) {
                window->state = 4;
                window->flags &= ~2;
                input->active = FALSE;
                return;
            }
            windowAlpha = windowAlpha - 25 > 0 ? windowAlpha - 25 : 0;
            window->priority = (s16)windowAlpha;
            break;
    }
    dispEntry(CAMERA_2D, 400.0f - (f32)windowAlpha, DISP_MODE_OPAQUE, numericWindow_Disp, window);
}

void ap_messages_WindowEntry(s32 windowId) {
    WindowEntry* window = windowGetPointer(windowId);
    smartEntry* smart;
    MsgWinData* data;
    u32 commandCount;
    u32 i;
    MsgChar* cmd;
    ApNumericInput* input;

    if (window == NULL) {
        return;
    }
    smart = window->userdata;
    if (smart == NULL || smart->address == NULL) {
        return;
    }
    data = (MsgWinData*)smart->address;
    commandCount = (u32)data->nextEntry; // (see the top)
    if (commandCount == 0 || commandCount > 1000) {
        return;
    }
    input = &ap_numericInput;
    for (i = 0; i < commandCount; i++) {
        cmd = &data->entries[i];
        if (cmd->glyph != NUMSELECT_GLYPH) {
            continue;
        }
        input->initialValue = cmd->x;
        input->minValue = cmd->y;
        input->maxValue = cmd->iconY;
        input->stepSize = (u8)((cmd->value & 0xFF) ? cmd->value : 1);
        input->currentValue = input->initialValue;
        input->active = TRUE;
        input->window_id = windowId;

        window->main = numericWindow_Main;
        window->type = 6;
        window->x = -100.0f;
        window->y = 0.0f;
        window->width = 200.0f;
        window->height = 80.0f;
        cmd->value |= 0x80000000;
        break;
    }
}
