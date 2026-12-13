#pragma once
#include <windows.h>
enum { IDLE, CONNECTING, BUFFERING, LIVE, FAILED_NET, BAD_FORMAT, NO_AUDIO, ENDED };
#define BANDS 24
typedef struct {int state,kbps; float bars[BANDS];} Meter;
void audioStart(const WCHAR *url);
void audioStop(void);
void audioVolume(int level);
Meter audioMeter(void);
