// LoRa without board code: channel presets, air time, the frames of the deck chat, and a reader for foreign packets.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string>
#include <vector>
#include "screen.h"

enum LoraKind { KIND_DECK, KIND_MESHTASTIC, KIND_MESHCORE, KIND_LORAWAN, KIND_OTHER };
struct LoraConfig { const char* name; LoraKind kind; uint32_t hz, bandwidth; uint8_t sf, cr, sync; uint16_t preamble; };
struct LoraPacket { std::string data; int rssi = 0; float snr = 0; bool good = true; };

// Our own channel lies inside 869.40-869.65 MHz: 10 % of the time is allowed there in the EU.
inline LoraConfig deckChannel(int speed) { return {"Deck chat", KIND_DECK, 869475000, 125000, (uint8_t)(speed == 0 ? 7 : speed == 2 ? 11 : 9), 5, 0x12, 8}; }
static const LoraConfig SNIFF[] = {
  {"My decks", KIND_DECK, 869475000, 125000, 9, 5, 0x12, 8},
  {"Meshtastic Long", KIND_MESHTASTIC, 869525000, 250000, 11, 5, 0x2B, 16},
  {"Meshtastic Med.", KIND_MESHTASTIC, 869525000, 250000, 9, 5, 0x2B, 16},
  {"MeshCore EU", KIND_MESHCORE, 869618000, 62500, 8, 8, 0x12, 16},
  {"LoRaWAN", KIND_LORAWAN, 868100000, 125000, 7, 5, 0x34, 8},
};
static const LoraConfig SPECTRUM_RADIO = {"Spectrum", KIND_DECK, 866500000, 125000, 7, 5, 0x12, 8};
constexpr int SNIFF_COUNT = sizeof SNIFF / sizeof *SNIFF;

// Do these two have (almost) the same chirp slope? Then the chirp test cannot tell them apart.
inline bool lookalike(const LoraConfig& a, const LoraConfig& b) {
  auto slope = [](const LoraConfig& c) { return ((uint64_t)c.bandwidth * c.bandwidth >> c.sf) / 1000; };
  return slope(a) == slope(b);
}
// ---------- hunting: which settings are worth a try near a frequency? ----------
struct Candidate { LoraConfig radio; uint8_t sfFrom, sfTo, sfStep; };
inline std::vector<Candidate> candidatesNear(uint32_t hz) {
  static const Candidate known[] = {
    {{"My decks", KIND_DECK, 869475000, 125000, 9, 5, 0x12, 8}, 7, 11, 2},
    {{"Meshtastic", KIND_MESHTASTIC, 869525000, 250000, 11, 5, 0x2B, 16}, 7, 11, 1},
    {{"MeshCore", KIND_MESHCORE, 869618000, 62500, 8, 8, 0x12, 16}, 7, 8, 1},
  };
  static const uint32_t wan[] = {867100000, 867300000, 867500000, 867700000, 867900000, 868100000, 868300000, 868500000};
  std::vector<Candidate> out;
  auto close = [&](uint32_t x) { return (x > hz ? x - hz : hz - x) <= 130000; };   // the spectrum is only exact to about 55 kHz
  for (auto& k : known) if (close(k.radio.hz)) out.push_back(k);
  for (uint32_t w : wan) if (close(w)) out.push_back({{"LoRaWAN", KIND_LORAWAN, w, 125000, 7, 5, 0x34, 8}, 7, 12, 1});
  if (out.empty()) for (int d = -40000; d <= 40000; d += 40000) out.push_back({{"LoRa", KIND_OTHER, hz + d, 125000, 7, 5, 0x12, 8}, 7, 12, 1});
  return out;
}

// Milliseconds on the air (Semtech formula, with header and CRC).
inline uint32_t airTime(const LoraConfig& c, int bytes) {
  double symbol = (double)(1u << c.sf) / c.bandwidth * 1000;
  int slow = symbol > 16 ? 1 : 0;
  double n = ceil((8.0 * bytes - 4 * c.sf + 44) / (4 * (c.sf - 2 * slow)));
  return (uint32_t)ceil((c.preamble + 4.25 + 8 + (n > 0 ? n : 0) * c.cr) * symbol);
}
// Transmit budget: 36 s at once, then 300 s per hour. Never more than 336 s in one hour (the limit is 360).
struct AirBudget {
  static constexpr uint32_t FULL = 36000;
  uint32_t left = FULL, last = 0, rest = 0;
  void update(uint32_t now) {
    uint32_t t = now - last + rest; last = now;
    rest = t % 12; t /= 12;
    left = t > FULL - left ? FULL : left + t;
  }
  bool take(uint32_t ms, uint32_t now) { update(now); if (ms > left) return false; left -= ms; return true; }
};

// ---------- frames of the deck: "DK" 1 type from(2) number, then the body ----------
struct DeckFrame { char type = 0; uint16_t from = 0, to = 0; uint8_t number = 0; int rssi = 0, snr = 0; std::string name, text; };
constexpr size_t MAX_NAME = 10, MAX_CHAT = 100;
inline std::string packFrame(const DeckFrame& f) {   // types: M message, A message arrived, P ping, R answer to a ping
  std::string s = {'D', 'K', 1, f.type, (char)(f.from >> 8), (char)f.from, (char)f.number};
  if (f.type == 'M') { s += (char)f.name.size(); s += f.name + f.text; }
  if (f.type == 'A' || f.type == 'R') { s += {(char)(f.to >> 8), (char)f.to, (char)(int8_t)(f.rssi < -128 ? -128 : f.rssi), (char)(int8_t)f.snr}; }
  return s;
}
inline bool readFrame(const std::string& s, DeckFrame& f) {
  auto u = [&](size_t i) { return (uint8_t)s[i]; };
  if (s.size() < 7 || s[0] != 'D' || s[1] != 'K' || s[2] != 1) return false;
  f = DeckFrame();
  f.type = s[3]; f.from = u(4) << 8 | u(5); f.number = u(6);
  if (f.type == 'P') return s.size() == 7;
  if (f.type == 'A' || f.type == 'R') { if (s.size() != 11) return false; f.to = u(7) << 8 | u(8); f.rssi = (int8_t)s[9]; f.snr = (int8_t)s[10]; return true; }
  if (f.type != 'M' || s.size() < 8 || u(7) > MAX_NAME || s.size() < 8u + u(7) || s.size() > 8u + u(7) + MAX_CHAT) return false;
  f.name = ascii(s.substr(8, u(7)).c_str()); f.text = ascii(s.substr(8 + u(7)).c_str(), MAX_CHAT);
  return true;
}

// ---------- foreign packets: only what everybody can read; nothing is decrypted ----------
struct Reader {
  const std::string& s; size_t at = 0; bool ok = true;
  explicit Reader(const std::string& t) : s(t) {}
  uint32_t number(int n) { if (at + n > s.size()) { ok = false; return 0; } uint32_t v = 0; for (int i = 0; i < n; i++) v |= (uint32_t)(uint8_t)s[at + i] << 8 * i; at += n; return v; }
  void skip(size_t n) { if (at + n > s.size()) ok = false; else at += n; }
  std::string reversed(int n) { std::string o; char t[4]; for (int i = n - 1; i >= 0; i--) { if (at + i >= s.size()) { ok = false; return ""; } snprintf(t, sizeof t, "%02x", (uint8_t)s[at + i]); o += t; } at += n; return o; }
};
template <class... A> std::string print(const char* f, A... a) { char t[64]; snprintf(t, sizeof t, f, a...); return t; }

// Returns a short title and adds lines for the detail page.
inline std::string explain(const std::string& d, LoraKind kind, std::vector<std::string>& lines) {
  Reader r(d);
  if (kind == KIND_DECK) {
    DeckFrame f;
    if (!readFrame(d, f)) return "unknown";
    std::string who = print("%04X", f.from);
    lines.push_back("From deck " + who);
    if (f.type == 'M') { lines.push_back("Name: " + f.name); lines.push_back(f.text); return f.name + ": " + f.text; }
    return who + (f.type == 'P' ? " ping" : f.type == 'R' ? " ping answer" : " received");
  }
  if (kind == KIND_MESHTASTIC) {
    uint32_t to = r.number(4), from = r.number(4), id = r.number(4), flags = r.number(1), channel = r.number(1);
    r.skip(2);
    if (!r.ok) return "unknown";
    std::string target = to == 0xFFFFFFFF ? "all" : print("!%08x", (unsigned)to);
    lines.push_back(print("From !%08x", (unsigned)from));
    lines.push_back("To " + target);
    lines.push_back(print("Id %08x", (unsigned)id));
    lines.push_back(print("Hops left %d of %d", (int)(flags & 7), (int)(flags >> 5)));
    lines.push_back(print("Channel code %02x", (unsigned)channel));
    lines.push_back(print("Encrypted: %d bytes", (int)(d.size() - r.at)));
    return print("!%08x>", (unsigned)from) + (to == 0xFFFFFFFF ? "all" : print("%04x", (unsigned)(to & 0xFFFF)));
  }
  if (kind == KIND_MESHCORE) {
    static const char* types[] = {"request", "response", "message", "receipt", "advert", "group text", "group data", "anon request", "path", "trace", "multipart", "control", "?", "?", "?", "custom"};
    uint32_t h = r.number(1), route = h & 3, type = h >> 2 & 15;
    if (route == 0 || route == 3) r.skip(4);
    uint32_t path = r.number(1), hops = path & 63;
    r.skip(hops * ((path >> 6) + 1));
    if (!r.ok || r.at >= d.size()) return "unknown";
    lines.push_back(std::string("Type: ") + types[type]);
    lines.push_back(route < 2 ? "Sent to everybody" : "Sent on a known way");
    lines.push_back(print("Hops so far: %d", (int)hops));
    if (type == 4) {                                    // an advert is public: key, time, signature, name
      lines.push_back(print("Key %02x%02x%02x%02x...", (uint8_t)d[r.at], r.at + 1 < d.size() ? (uint8_t)d[r.at + 1] : 0, r.at + 2 < d.size() ? (uint8_t)d[r.at + 2] : 0, r.at + 3 < d.size() ? (uint8_t)d[r.at + 3] : 0));
      r.skip(32 + 4 + 64);
      uint32_t f = r.number(1);
      if (f & 0x10) r.skip(8);
      if (f & 0x20) r.skip(2);
      if (f & 0x40) r.skip(2);
      if (r.ok && f & 0x80) { std::string name = ascii(d.substr(r.at).c_str(), 32); lines.push_back("Name: " + name); return "Advert " + name; }
    } else lines.push_back(print("Data: %d bytes", (int)(d.size() - r.at)));
    return std::string("MC ") + types[type];
  }
  if (kind == KIND_OTHER) { lines.push_back("Unknown network"); return print("LoRa, %d bytes", (int)d.size()); }
  static const char* types[] = {"join request", "join accept", "data up", "data down", "data up, ack", "data down, ack", "rejoin", "special"};
  uint32_t type = r.number(1) >> 5;
  if (!r.ok || d.size() < 12) return "unknown";
  lines.push_back(std::string("LoRaWAN ") + types[type]);
  if (type == 0) {
    std::string app = r.reversed(8), dev = r.reversed(8); r.skip(6);
    if (!r.ok) return "unknown";
    lines.push_back("Join " + app); lines.push_back("Dev " + dev);
    return "Join " + dev.substr(4);
  }
  if (type >= 2 && type <= 5) {
    std::string a = r.reversed(4); uint32_t control = r.number(1), count = r.number(2);
    r.skip(control & 15);
    if (!r.ok) return "unknown";
    lines.push_back("Device " + a); lines.push_back(print("Counter %u", (unsigned)count));
    if (r.at + 4 < d.size()) lines.push_back(print("Port %u, encrypted", (unsigned)(uint8_t)d[r.at]));
    return (type & 1 ? "Down " : "Up ") + a;
  }
  return types[type];
}
inline void hexLines(const std::string& d, size_t per, std::vector<std::string>& lines) {
  for (size_t i = 0; i < d.size(); i += per) {
    std::string h, a;
    for (size_t j = i; j < i + per; j++) {
      if (j < d.size()) { h += print("%02x ", (uint8_t)d[j]); a += d[j] >= 32 && d[j] < 127 ? d[j] : '.'; } else h += "   ";
    }
    lines.push_back(h + a);
  }
}
