// VPN mode: only Wi-Fi, Tailscale (MicroLink), the keyboard and the display run. It starts and ends with a restart.
#pragma once
#include <string>
class OledScreen; class Board;
void vpnStart();                       // for the menu: restart into the VPN mode
bool vpnWanted();                      // at the start: true only once, so any crash or power loss ends in the menu
[[noreturn]] void vpnRun(OledScreen& screen, Board& board);
std::string vpnProblem();
