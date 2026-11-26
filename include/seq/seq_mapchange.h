#pragma once

#include "driver/seqdrv.h"
#include "dolphin/gx/GXStruct.h"

// for seqdrv
extern char _next_area[0x20]; // AP: the area being changed to
extern char _next_map[0x20]; // AP: the map being changed to
void seq_mapChangeInit(SequenceWork* work);
void seq_mapChangeMain(SequenceWork* work);
void seq_mapChangeExit(SequenceWork* work);

void _relUnLoad(void);
void _unload(const char* prevMap, const char* nextMap, const char* bero);
