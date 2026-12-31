#pragma once
#include "battery.h"
#include "detector.h"
class TFT_eSPI;

struct View { ps::Status status; ps::Region region; bool muted, silent, demo, logging, noCard; Battery battery; int heard, tracked; uint8_t conf; bool phoneSiren; };
struct Blips { ps::Blip at[ps::Detector::kTracks]; int count; };
struct Row { const char* name; char value[14]; };

void uiMain(TFT_eSPI& g, const View& v, bool full);   // full redraws everything
void uiScopeBegin();                                  // reserves the scope's memory; call before the radios start
void uiScope(TFT_eSPI& g, const Blips& b, uint32_t now);
void uiMenu(TFT_eSPI& g, const Row* rows, int count, int selected, bool full);
void uiKansas(TFT_eSPI& g);
void uiSplash(TFT_eSPI& g);
int uiMenuRowAt(int y, int count);                    // -1 if none, count for Back
int uiFooterAt(int x, int y);                         // 0 mute, 1 ignore, -1 none
enum Tab { TAB_RADAR, TAB_LIST, TAB_SETUP, TAB_COUNT };
int uiTabAt(int x, int y);                            // -1 if none
void uiList(TFT_eSPI& g, const ps::Track* t, int count, int selected, bool full);
int uiListRowAt(int y);                               // -1 if none
const int kListRows = 9;
