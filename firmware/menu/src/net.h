// Joins the saved Wi-Fi network only to get updates from GitHub, and for the Files app while it is open.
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
FilesInfo filesInfo();        // the same task also works for the Files app
void filesServer(const std::string& url, const std::string& user, const std::string& password);
void filesStart(const FileJob& job);
void filesTake(DavList& list, std::string& text);
void filesAck();
void filesUnlock();                   // the passphrase lock was opened or closed: read the password again
void filesStop();
void netConfirm();            // call when this firmware works: keeps it after an update
