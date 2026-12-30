// Notes and small numbers in their own part of the flash memory (LittleFS, from 0x670000).
#pragma once
#include <string>
#include <vector>
#include "core/app.h"

void storageBegin();
bool storageReady();
std::vector<NoteInfo> storageNotes();
bool storageLoad(int id, std::string& text);
bool storageSave(int& id, const std::string& text);
bool storageDelete(int id);
void storagePrint();
std::string storageText(const char* name);
void storageSetText(const char* name, const std::string& text);
int  storageNumber(const char* name);
void storageSetNumber(const char* name, int value);
