// Bluetooth LE: keeps the keyboard connected and lists devices nearby.
#pragma once
#include <vector>
#include "core/app.h"
#include "core/hid_parser.h"

void bleBegin();
KeyboardInfo bleKeyboard();
void bleForget();
void bleScan(bool on);
void bleList(std::vector<BtDevice>& list);
bool bleNext(HidEvents& ev);      // next keyboard or touchpad event; false if there is none
bool bleHeld(uint8_t key);        // is this key still pressed?
