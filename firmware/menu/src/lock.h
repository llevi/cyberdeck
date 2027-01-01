// The passphrase lock on the board: secrets in the NVS memory, encrypted as soon as there is a passphrase. See core/vault.h.
#pragma once
#include <string>
#include "core/app.h"
void lockScrub();                      // first thing at the start: after a change, old values must leave the flash for real
void lockBegin();
LockInfo lockInfo();
bool lockTry(const std::string& pass);
bool lockMake(const std::string& pass);
void lockWork();
void lockClose();
void lockForget();                     // deletes all secrets and the passphrase; restart after it
std::string secretLoad(const char* space, const char* key);      // empty: not there, or still locked
bool secretSave(const char* space, const char* key, const std::string& value);      // false while locked
