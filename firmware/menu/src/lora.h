// The SX1262 radio of the Heltec V3.
#pragma once
#include "core/lora.h"

void loraHold();                               // at start: keep the chip switched off
bool loraStart(const LoraConfig& c);           // (again) with these settings, and listen
void loraStop();
bool loraReceive(LoraPacket& p);
int  loraSend(const std::string& data);        // 1 started, 0 channel busy, -1 error
bool loraSending();
void loraProbe(const LoraConfig& c);           // look for chirps with these settings
int  loraProbed();                             // -1 still looking, 0 nothing, 1 chirps
int  loraLevel(uint32_t hz);                   // signal strength on this frequency, in dBm
