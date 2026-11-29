// AP: small helpers the AP code shares (include/ap/util.h; ap/archive/PLAN-mod-port.md phase 8a). Ported from TTYDAP
// rel/source/util.cpp (ptrIsValid, getTextMultilineIncrement, getStageRankFromLevel), common.cpp (GetCurrentMap,
// GetCurrentArea) and OWR.cpp (checkIfInGame, checkIfInGameNotBattle, OWR::DrawString). The rest of util.cpp
// (the partner spawns) is src/ap/ap_party.c since phase 1; util.cpp's button checks and common.cpp's other
// accessors and address tables had no callers and were dropped (GetStorySequence read GSW 0).

#include "ap/util.h"
#include "driver/seqdrv.h"
#include "manager/fontmgr.h"
#include "mario/mariost.h"
#include "libc_decls.h"
#include <dolphin/gx.h>
#include <dolphin/os/OSModule.h>
#include <string.h>

static BOOL inGameRel(void) {
    const OSModuleInfo* rel = (const OSModuleInfo*)gp->relocationBase;

    if (rel == NULL) {
        return FALSE;
    }
    return rel->id != AP_REL_ID_DMO;
}

BOOL ap_checkIfInGame(void) {
    SequenceType next = seqGetNextSeq();
    SequenceType cur;

    if (next != SEQ_GAME && next != SEQ_BATTLE) {
        return FALSE;
    }
    cur = seqGetSeq();
    if (cur != SEQ_GAME && cur != SEQ_BATTLE) {
        return FALSE;
    }
    return inGameRel();
}

BOOL ap_checkIfInGameNotBattle(void) {
    if (seqGetNextSeq() != SEQ_GAME) {
        return FALSE;
    }
    if (seqGetSeq() != SEQ_GAME) {
        return FALSE;
    }
    return inGameRel();
}

void ap_DrawString(const char* text, f32 x, f32 y, u32 color, f32 scale) {
    char buf[128];
    GXColor c;
    f32 lineDecrement;
    const char* newline;
    s32 lineLength;

    if (text == NULL) {
        return;
    }
    c.r = (u8)(color >> 24);
    c.g = (u8)(color >> 16);
    c.b = (u8)(color >> 8);
    c.a = (u8)color;
    FontDrawStart();
    FontDrawColor(c);
    FontDrawEdge();
    FontDrawScale(scale);

    lineDecrement = 32.0f * scale;
    while (1) {
        newline = strchr(text, '\n');
        if (newline == NULL) {
            break; // the last line
        }
        lineLength = newline - text;
        if (lineLength > 0) { // no empty strings
            if (lineLength > (s32)sizeof(buf) - 1) {
                lineLength = sizeof(buf) - 1;
            }
            strncpy(buf, text, lineLength);
            buf[lineLength] = '\0';
            FontDrawString(x, y, buf);
        }
        text = newline + 1;
        y -= lineDecrement;
    }
    FontDrawString(x, y, text);
}

u32 ap_ptrIsValid(const void* ptr) {
    u32 raw = (u32)ptr;

    if (raw >= 0x80000000 && raw < 0x81800000) {
        return AP_PTR_CACHED;
    }
    if (raw >= 0xC0000000 && raw < 0xC1800000) {
        return AP_PTR_UNCACHED;
    }
    return AP_PTR_INVALID;
}

f32 ap_getTextMultilineIncrement(const char* text, f32 scale, u32 additionalLines) {
    u16 numLines;

    FontGetMessageWidthLine(text, &numLines);
    return (f32)(s32)(numLines + additionalLines) * (32.0f * scale);
}

u16 ap_getStageRankFromLevel(u16 level) {
    if (level >= 30) {
        return 3;
    } else if (level >= 20) {
        return 2;
    } else if (level >= 10) {
        return 1;
    }
    return 0;
}

const char* ap_GetCurrentMap(void) {
    if (gp == NULL) {
        return NULL;
    }
    return gp->currentMapName;
}

const char* ap_GetCurrentArea(void) {
    if (gp == NULL) {
        return NULL;
    }
    return gp->currentAreaName;
}

s32 ap_util_snprintf(char* buffer, s32 max, const char* format, ...) {
    char temp[256];
    va_list args;
    s32 ret;
    s32 n;

    if (buffer == NULL || max <= 0) {
        return -1;
    }
    va_start(args, format);
    ret = vsprintf(temp, format, args);
    va_end(args);
    n = ret < max - 1 ? ret : max - 1;
    if (n < 0) {
        n = 0;
    }
    memcpy(buffer, temp, n);
    buffer[n] = '\0';
    return ret;
}
