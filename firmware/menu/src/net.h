// Joins the saved Wi-Fi network only to look for and install updates from GitHub.
#pragma once
#include "core/app.h"

void netBegin();
NetInfo netInfo();
void netUse(const std::string& ssid, const std::string& password);
void netForget();
void netStart(bool install, bool sdr = false);      // sdr: the second program, not the menu
SdrInfo sdrInfo();
std::string sdrStart();       // restarts, or says why it can't
void netStop();
bool netBusy();               // the network task is using Wi-Fi: no scans now
void netConfirm();            // call when this firmware works: keeps it after an update
