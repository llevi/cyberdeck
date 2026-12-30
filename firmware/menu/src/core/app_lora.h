#pragma once
#include "app_notes.h"
#include "app_scan.h"
#include "lora.h"

// LoRa playground: chat and range test between decks, a listener for other networks, and a spectrum.
// It never transmits before the user says that an antenna is connected.
class LoraApp : public App {
 public:
  enum Page { HOME, ASK, CHAT, PING, SNIFFER, DETAIL, SPECTRUM, WATCH, SETTINGS, NAME, BROKEN };
  enum Phase { SCAN, HUNT, LISTEN };
  enum State { WAIT, SENT, ARRIVED, SILENT, FAILED, OTHER };
  struct Line { std::string who, text; State state; uint8_t number; uint32_t at; };
  struct Heard { LoraPacket p; std::string title; LoraKind kind; uint32_t at; std::string radio; };
  struct Spot { uint32_t hz; int count, peak; enum { NOTHING, CHIRPS, PACKETS } state; uint32_t at, rest; };   // a place with signals
  const char* name() const override { return "LoRa"; }

  void begin(Board& b, uint32_t now) override {
    if (!id) {
      id = b.loadNumber("lora_id");
      if (!id) { while (!id) id = b.random() & 0xFFFF; b.saveNumber("lora_id", id); }
      speed = b.loadNumber("lora_speed") - 1; if (speed < 0 || speed > 2) speed = 1;
      me = ascii(b.loadText("lora_name").c_str(), MAX_NAME); if (me.empty()) me = print("Deck%04X", id);
    }
    watching = false; list = List(); out.clear(); reply.clear(); autoPing = wantPing = false; pingAt = 0;
    for (auto& l : chat) if (l.state == WAIT || l.state == SENT) l.state = SILENT;
    home(b); (void)now;
  }
  void end(Board& b) override { b.loraStop(); }

  bool key(Board& b, const Key& k, uint32_t now) override {
    bool dark = resting(now);
    touched = now;
    if (dark) return true;                                              // the first key only wakes the screen
    bool enter = k.code == KEY_ENTER && !k.repeat, back = (k.code == KEY_ESC || k.code == KEY_BACK) && !k.repeat;
    char c = k.ch | 32;
    switch (page) {
      case HOME:
        if (list.key(k, 6)) return true;
        if (!enter) return false;
        if (list.sel < 2) { target = list.sel ? PING : CHAT; page = canSend ? target : ASK; unread = page == CHAT ? 0 : unread; }
        else if (list.sel == 2) { page = SNIFFER; hunting = false; heardList = List(); if (k.button) { hopping = true; nextHop = now + HOP; } tune(b, now); }
        else if (list.sel == 3) { levels.clear(); step = 0; marker = -1; spectrum(b); }
        else if (list.sel == 4) { watching = true; page = WATCH; watchList = List(); lastListen = now; watch(b, SCAN, now); }
        else { page = SETTINGS; settings = List(); }
        return true;
      case ASK:
        if (enter && !k.pad) { canSend = true; page = target; if (page == CHAT) unread = 0; } else if (back) page = HOME;
        return true;
      case CHAT:
        if (k.code == KEY_ESC) { if (!k.repeat) page = HOME; return true; }
        if (k.button && k.code == KEY_DOWN) scroll = scroll < older ? scroll + 1 : 0;   // PRG: older lines, then the newest again
        else if (k.code == KEY_UP) scroll++;
        else if (k.code == KEY_DOWN) { if (scroll) scroll--; }
        else if (k.code == KEY_BACK) { if (!input.empty()) input.pop_back(); }
        else if (enter && !k.pad && !k.button) say(now);
        else if (k.ch >= 32 && k.ch < 127 && !k.ctrl && input.size() < MAX_CHAT) input += k.ch;
        return true;
      case PING:
        if (back) { page = HOME; autoPing = false; }
        else if (enter) wantPing = true;
        else if ((c == 'a' || (k.button && k.code == KEY_DOWN)) && !k.repeat) { autoPing = !autoPing; nextPing = now; }
        else if (c == 'c') sent = answers = 0, results.clear();
        return true;
      case SNIFFER:
        if (heardList.key(k, heard.size())) return true;
        if (back) { if (hunting) { hunting = false; spectrum(b); } else home(b); return true; }
        if (enter) { if (!heard.empty()) { chosen = heard[heardList.sel]; details(b); page = DETAIL; } return true; }
        if (k.repeat) return true;
        if (k.code == KEY_RIGHT) preset = (preset + 1) % SNIFF_COUNT, sf = channel = 0;
        else if (k.code == KEY_LEFT) preset = (preset + SNIFF_COUNT - 1) % SNIFF_COUNT, sf = channel = 0;
        else if (c == 's') sf++;
        else if (c == 'f') channel++;
        else if (c == 'c') { heard.clear(); return true; }
        else if (c == 'a') { hopping = !hopping; nextHop = now + HOP; if (hunting) { hunting = false; tune(b, now); } return true; }
        else return true;
        hopping = hunting = false; tune(b, now);
        return true;
      case DETAIL:
        if (k.code == KEY_UP) { if (top) top--; } else if (k.code == KEY_DOWN) top = k.button && top >= last ? 0 : top + 1;
        else if (back || enter || k.code == KEY_LEFT) page = watching ? WATCH : SNIFFER;
        return true;
      case WATCH:
        if (watchList.key(k, log.size() + spots.size())) return true;
        if (back) { watching = hunting = false; home(b); }
        else if (enter && watchList.sel < (int)log.size()) { chosen = log[watchList.sel]; details(b); page = DETAIL; }
        else if (enter && watchList.sel < (int)(log.size() + spots.size())) { about(spots[watchList.sel - log.size()]); page = DETAIL; }
        else if (c == 'c') { log.clear(); spots.clear(); found.clear(); packets = 0; watchList = List(); }
        return true;
      case SPECTRUM:
        if (back) home(b);
        else if (!levels.empty() && ((c == 's' && !k.repeat) || (enter && k.button))) hunt(hzAt(chosenStep()), now);
        else if (enter || (k.button && k.code == KEY_DOWN)) { levels.clear(); marker = -1; }
        else if (!levels.empty() && k.code == KEY_LEFT) marker = (chosenStep() + STEPS - 1) % STEPS;
        else if (!levels.empty() && k.code == KEY_RIGHT) marker = (chosenStep() + 1) % STEPS;
        return true;
      case SETTINGS:
        if (settings.key(k, 2)) return true;
        if (back) { home(b); return true; }
        if (enter && settings.sel == 0) { edit = me; page = NAME; }
        else if (enter) { speed = (speed + 1) % 3; b.saveNumber("lora_speed", speed + 1); }
        return true;
      case NAME:
        if (k.code == KEY_ESC) { if (!k.repeat) page = SETTINGS; }
        else if (k.code == KEY_BACK) { if (!edit.empty()) edit.pop_back(); }
        else if (enter && !k.pad) { if (edit.find_first_not_of(' ') != std::string::npos) { me = edit; b.saveText("lora_name", me); page = SETTINGS; } }
        else if (k.ch >= 32 && k.ch < 127 && !k.ctrl && edit.size() < MAX_NAME) edit += k.ch;
        return true;
      case BROKEN: return false;
    }
    return false;
  }

  void tick(Board& b, uint32_t now) override {
    if (page == BROKEN) return;
    budget.update(now);
    if (watching) { watchTick(b, now); return; }
    if (page == SPECTRUM) { sweep(b); return; }
    LoraPacket p;
    bool sniffing = page == SNIFFER || page == DETAIL;
    while (b.loraReceive(p)) if (sniffing) listen(p, now); else if (p.good) take(p, now);
    if (sniffing) {
      if (hunting) { search(b, now); return; }
      if (hopping && page == SNIFFER && (int32_t)(now - nextHop) >= 0) {
        int rounds = tuned.kind == KIND_LORAWAN ? 6 : tuned.kind == KIND_DECK ? 3 : 1;
        if (++round < rounds) { sf = round; channel = round / 2; } else { preset = (preset + 1) % SNIFF_COUNT; sf = channel = 0; round = 0; }
        nextHop = now + HOP; tune(b, now);
      }
      return;
    }
    for (auto& l : chat) if (l.state == SENT && now - l.at > 6000) l.state = SILENT;
    if (pingAt && now - pingAt > 5000) { pingAt = 0; addResult(print("#%d no answer", pingNumber)); }
    if (autoPing && (int32_t)(now - nextPing) >= 0) { wantPing = true; nextPing = now + 10000; }
    transmit(b, now);
  }

  void draw(Board& b, Screen& s, uint32_t now) override {
    if (resting(now)) {                                                 // protects the OLED: a small text that moves
      std::string t = print("%d packets", packets);
      int wx = s.w() - (int)t.size() * s.charW(SMALL), wy = s.h() - s.rowH(SMALL), n = now / 10000;
      s.text(n * 37 % (wx + 1), n * 23 % (wy + 1), t.c_str(), SMALL);
      return;
    }
    bool typing = b.keyboard().link == LINK_READY;
    int y = s.barH() + 1, r = s.rowH(SMALL), c = s.cols(SMALL) - 1;
    bool blink = now / 500 % 2 == 0;
    switch (page) {
      case HOME:
        s.bar("LoRa", canSend ? me : "listening");
        list.draw(s, 6, NORMAL, [&](int i) {
          static const char* n[] = {"Chat", "Range test", "Sniffer", "Spectrum", "Auto watch", "Settings"};
          return n[i] + (i == 0 && unread ? " (" + std::to_string(unread) + " new)" : std::string());
        });
        break;
      case BROKEN: s.bar("LoRa", "ERROR"); s.center(s.h() / 2 - 6, "Radio not found"); s.center(s.h() / 2 + 6, "Esc = menu", SMALL); break;
      case ASK:
        s.bar("LoRa", "");
        s.center(y + 2, "868 MHz antenna"); s.center(y + 12, "connected?");
        s.center(y + 25, typing ? "Enter = yes" : "Double click = yes"); s.center(y + 38, "Never send without it!", SMALL);
        break;
      case CHAT: {
        s.bar("Chat", budget.left < 3000 ? "wait" : speedName());
        std::vector<std::string> rows;
        for (auto& l : chat) {
          static const char* mark[] = {" ...", " ...", " (ok)", " (no answer)", " (not sent)", ""};
          std::string t = l.who + ": " + l.text + mark[l.state];
          for (auto& w : wrapText(t, c)) if (w.len) rows.push_back(t.substr(w.start, w.len));
        }
        int inputY = s.h() - r - 1, fit = (inputY - 1 - y) / r, extra = (int)rows.size() - fit;
        older = extra > 0 ? extra : 0;
        if (scroll > extra) scroll = extra;
        if (scroll < 0) scroll = 0;
        int first = extra > 0 ? extra - scroll : 0;
        for (int i = 0; i < fit && first + i < (int)rows.size(); i++) s.text(1, y + i * r, rows[first + i].c_str(), SMALL);
        if (rows.empty()) { s.center(y + r, "Everybody can read this", SMALL); s.center(y + 2 * r, "chat: no secrets!", SMALL); }
        s.fill(0, inputY - 1, s.w(), 1);
        std::string shown = (int)input.size() > c - 2 ? input.substr(input.size() - (c - 2)) : input;
        s.text(1, inputY + 1, typing || !input.empty() ? (">" + shown + (blink ? "_" : "")).c_str() : "click=older, hold=back", SMALL);
        break;
      }
      case PING:
        s.bar("Range test", autoPing ? "auto" : speedName());
        s.text(1, y, print("Sent %d, answers %d", sent, answers).c_str(), SMALL);
        for (size_t i = 0; i < results.size() && i < (size_t)((s.h() - y) / r - 2); i++) s.text(1, y + (i + 1) * r, results[i].c_str(), SMALL);
        s.center(s.h() - r, typing ? "Enter=ping A=auto C=clear" : "click=auto, 2x=ping", SMALL);
        break;
      case SNIFFER:
        if (hunting) s.bar(print("Hunt %.2f", huntHz / 1e6), locked ? print("SF%d", tuned.sf) : std::string(1 + now / 300 % 3, '.'));
        else s.bar(tuned.name, hopping ? "auto" : std::to_string(heard.size()));
        if (heard.empty() && hunting) {
          s.center(y + 1, locked ? "Found LoRa chirps!" : now - huntAt > 120000 ? "No LoRa chirps yet" : "Looking for LoRa", SMALL);
          s.center(y + 13, locked ? (std::string("Waiting") + (blink ? "" : ".")).c_str() : print("SF%d", tuned.sf).c_str());
          s.center(y + 27, tuned.name, SMALL); s.center(s.h() - r, print("%.3f MHz BW%g", tuned.hz / 1e6, tuned.bandwidth / 1e3).c_str(), SMALL);
          break;
        }
        if (heard.empty()) {
          s.center(y + 1, radioText().c_str(), SMALL); s.center(y + 13, blink ? "Listening" : "Listening.");
          if (typing) { s.center(s.h() - 2 * r, "Left/Right = network", SMALL); s.center(s.h() - r, "A=auto S=SF F=channel", SMALL); }
          break;
        }
        heardList.draw(s, heard.size(), SMALL, [&](int i) { return pad(heard[i].title, c - 6) + (heard[i].p.good ? " " : "!") + right(heard[i].p.rssi, 4); });
        break;
      case DETAIL: {
        int fit = (s.h() - y) / r, most = (int)lines.size() - fit;
        last = most > 0 ? most : 0;
        if (top > most) top = most;
        if (top < 0) top = 0;
        s.bar(isSpot ? "Signal" : "Packet", age(now - chosen.at) + " ago");
        for (int i = 0; i < fit && top + i < (int)lines.size(); i++) s.text(1, y + i * r, lines[top + i].substr(0, c).c_str(), SMALL);
        break;
      }
      case WATCH: {
        s.bar(phase == HUNT ? print("Hunt %.2f", huntHz / 1e6) : phase == SCAN ? "Watching" : std::string(tuned.name), std::to_string(packets));
        int n = log.size() + spots.size();
        if (!n) {
          s.center(y + 1, phase == LISTEN ? radioText().c_str() : "863-870 MHz", SMALL); s.center(y + 13, blink ? "Nothing yet" : "Nothing yet.");
          s.center(s.h() - 2 * r, "You can leave it alone:", SMALL); s.center(s.h() - r, "it makes a list", SMALL);
          break;
        }
        watchList.draw(s, n, SMALL, [&](int i) {
          if (i < (int)log.size()) return pad(log[i].title, c - 9) + ending(now - log[i].at, log[i].p.rssi);
          const Spot& p = spots[i - log.size()];
          return pad(print("%.2f ", p.hz / 1e6) + (p.state == Spot::PACKETS ? "LoRa" : p.state == Spot::CHIRPS ? "chirps" : "signal"), c - 9) + ending(now - p.at, p.peak);
        });
        break;
      }
      case SPECTRUM: {
        int wide = s.w() / STEPS, x0 = (s.w() - wide * STEPS) / 2, foot = s.h() - r, high = foot - y - 1, best = 0;
        if (levels.empty()) { s.bar("868 MHz", "..."); break; }
        // The noise is always a little above the bottom, in quiet and in loud places.
        std::vector<int> sorted;
        for (auto& l : levels) sorted.push_back(l.now);
        std::sort(sorted.begin(), sorted.end());
        int noise = sorted[STEPS / 2];
        for (int i = 0; i < STEPS; i++) {
          if (levels[i].peak > levels[best].peak) best = i;
          if (i == marker) for (int k = y; k < foot; k += 4) s.fill(x0 + i * wide, k, 1, 2);       // dotted line: the chosen place
          int v = height(levels[i].now - noise, high), p = height(levels[i].peak - noise, high);
          s.fill(x0 + i * wide, foot - v, wide, v);
          s.fill(x0 + i * wide, foot - 1 - p, wide, 1, ACCENT);
        }
        bool data = sorted.back() > -126, found = marker >= 0 || levels[best].peak >= noise + 10;
        if (marker >= 0) best = marker;
        s.bar("868 MHz", !data ? "NO DATA" : found ? print("%.2f %d", hzAt(best) / 1e6, levels[best].peak) : "quiet");
        s.text(0, foot, "863", SMALL); s.center(foot, found && now / 2000 % 2 ? (typing ? "S = sniff" : "2x = sniff") : print("noise %d", noise).c_str(), SMALL); s.text(s.w() - 3 * s.charW(SMALL), foot, "870", SMALL);
        break;
      }
      case SETTINGS:
        s.bar("LoRa settings", "");
        settings.draw(s, 2, NORMAL, [&](int i) { return i ? std::string("Speed: ") + speedName() : "Name: " + me; });
        s.center(y + 26, "Use the same speed", SMALL); s.center(y + 34, "on both decks", SMALL);
        break;
      case NAME:
        s.bar("Your name", std::to_string(edit.size()) + "/" + std::to_string(MAX_NAME));
        s.text(2, y + 10, (edit + (blink ? "_" : "")).c_str()); s.center(s.h() - r, "Enter = save", SMALL);
        break;
    }
  }

  Page page = HOME, target = HOME;
  bool canSend = false, autoPing = false, hopping = false, hunting = false, locked = false;
  uint32_t huntHz = 0;
  int id = 0, speed = 1, sent = 0, answers = 0, unread = 0, preset = 0;
  std::string me, input, edit;
  std::vector<Line> chat;
  std::vector<Heard> heard;
  std::vector<std::string> results, lines;
  AirBudget budget;
  LoraConfig tuned = SNIFF[0];
  bool watching = false;
  Phase phase = SCAN;
  int packets = 0;
  std::vector<Heard> log;
  std::vector<Spot> spots;
  std::vector<LoraConfig> found;                                       // settings that gave packets

 private:
  static constexpr uint32_t HOP = 10000;
  static constexpr int STEPS = 64;                                     // one every 110 kHz, each 125 kHz wide
  struct Level { int now, peak; };
  struct Try { LoraConfig radio; uint32_t until; bool rest; };
  std::vector<Try> tries;
  static const uint32_t TURN = 20000;
  size_t at = 0, turn = 0, foundNext = 0;
  bool isSpot = false, gotPacket = false, gotChirps = false;
  int listens = 0, sweeps = 0;
  uint32_t touched = 0, phaseAt = 0, phaseEnd = 0, lastListen = 0;
  List watchList;
  int hits = 0, marker = -1;
  bool probing = false;
  uint32_t huntAt = 0, lockEnd = 0, nextSync = 0;
  struct Out { std::string data; char type; uint8_t number; uint32_t since; };
  std::vector<Level> levels;
  std::vector<Out> out;
  std::string reply; uint32_t replyAt = 0;
  List list, settings, heardList;
  Heard chosen;
  int scroll = 0, older = 0, top = 0, last = 0, step = 0, sf = 0, channel = 0, round = 0, pingNumber = 0;
  uint8_t number = 0;
  bool wantPing = false;
  uint32_t pingAt = 0, nextPing = 0, nextHop = 0, tryAt = 0;

  const char* speedName() const { return speed == 0 ? "fast" : speed == 2 ? "far" : "normal"; }
  std::string radioText() const { return print("%.3f MHz SF%d BW%g", tuned.hz / 1e6, tuned.sf, tuned.bandwidth / 1e3); }
  void home(Board& b) { tuned = deckChannel(speed); page = b.loraStart(tuned) ? HOME : BROKEN; }
  void addResult(const std::string& t) { results.insert(results.begin(), t); if (results.size() > 8) results.pop_back(); }

  void tune(Board& b, uint32_t) {
    tuned = SNIFF[preset];
    if (tuned.kind == KIND_LORAWAN) tuned.hz += channel % 3 * 200000;
    if (tuned.kind == KIND_DECK) tuned = deckChannel((speed + sf) % 3), tuned.name = SNIFF[0].name;   // only our three speeds
    else tuned.sf = 7 + (tuned.sf - 7 + sf) % 6;
    if (!b.loraStart(tuned)) page = BROKEN;
  }
  void spectrum(Board& b) { page = b.loraStart(SPECTRUM_RADIO) ? SPECTRUM : BROKEN; }
  int chosenStep() const {
    if (marker >= 0) return marker;
    int best = 0;
    for (int i = 0; i < (int)levels.size(); i++) if (levels[i].peak > levels[best].peak) best = i;
    return best;
  }
  // Hunting: test all likely settings for chirps, very quickly, again and again. When the same setting
  // shows chirps twice in a row, stay there and wait for whole packets. Settings with the same chirp slope
  // look the same in this test (SF9 at 125 kHz, SF11 at 250 kHz), so these take turns until a packet comes.
  void hunt(uint32_t hz, uint32_t now) {
    page = SNIFFER; heardList = List(); heard.clear();
    aim(hz, now);
  }
  void aim(uint32_t hz, uint32_t now) {
    hunting = true; locked = hopping = probing = false; huntHz = hz; huntAt = now;
    tries.clear(); at = hits = 0;
    for (auto& c : candidatesNear(hz)) for (int s = c.sfFrom; s <= c.sfTo; s += c.sfStep) { Try t{c.radio, 0, false}; t.radio.sf = s; tries.push_back(t); }
    tuned = tries[0].radio;
  }

  // ---------- auto watch: spectrum -> hunt at new signals -> listen to known networks -> spectrum ...
  bool resting(uint32_t now) const { return page == WATCH && now - touched > 120000; }
  static std::string age(uint32_t ms) {
    unsigned s = ms / 1000;
    return s < 60 ? print("%us", s) : s < 3600 ? print("%um", s / 60) : s < 172800 ? print("%uh", s / 3600) : print("%ud", s / 86400);
  }
  static std::string ending(uint32_t ms, int level) { return print("%4s%5d", age(ms).c_str(), level); }   // " 12m  -97"
  void watch(Board& b, Phase p, uint32_t now) {
    phase = p; phaseAt = now; phaseEnd = now + 30000; hunting = false;
    if (p == SCAN) { levels.clear(); step = sweeps = 0; if (!b.loraStart(SPECTRUM_RADIO)) page = BROKEN; }
    if (p == LISTEN) {                                                  // in turn: what we found here, and the usual networks
      lastListen = now;
      if (listens++ % 2 == 0 && !found.empty()) { tuned = found[foundNext++ % found.size()]; if (!b.loraStart(tuned)) page = BROKEN; return; }
      int rounds = SNIFF[preset].kind == KIND_LORAWAN ? 6 : SNIFF[preset].kind == KIND_DECK ? 3 : 1;
      if (++round >= rounds) { round = 0; preset = (preset + 1) % SNIFF_COUNT; }
      sf = round; channel = round / 2;
      tune(b, now);
    }
  }
  void watchTick(Board& b, uint32_t now) {
    if (phase == SCAN) {
      int first = step;
      sweep(b);
      if (step < first) sweeps++;
      if (sweeps) {
        std::vector<int> sorted;
        for (auto& l : levels) sorted.push_back(l.now);
        std::nth_element(sorted.begin(), sorted.begin() + STEPS / 2, sorted.end());
        int limit = sorted[STEPS / 2] + 12, best = -1;
        for (int i = 0; i < 10; i++) { int k = (first + i) % STEPS; if (levels[k].now >= limit && (best < 0 || levels[k].now > levels[best].now)) best = k; }
        if (best >= 0 && signal(b, best, now)) return;
      }
      if ((int32_t)(now - phaseEnd) >= 0) watch(b, LISTEN, now);
      return;
    }
    LoraPacket p;
    while (b.loraReceive(p)) if (p.good) keep(p, now); else if (phase == HUNT) gotChirps = true;
    if (phase == LISTEN) { if ((int32_t)(now - phaseEnd) >= 0) watch(b, SCAN, now); return; }
    search(b, now);
    if (locked) gotChirps = true;
    if (page == BROKEN || locked || now - huntAt < 45000) return;
    for (auto& s : spots) if (s.hz == huntHz) {
      s.state = gotPacket ? Spot::PACKETS : s.state == Spot::PACKETS ? s.state : gotChirps ? Spot::CHIRPS : s.state;
      s.rest = now + (gotPacket ? 180000 : 600000);
    }
    watch(b, now - lastListen > 120000 ? LISTEN : SCAN, now);           // busy air must not stop the listening
  }
  // A signal at this step of the spectrum. Returns true if a hunt starts.
  bool signal(Board& b, int i, uint32_t now) {
    int best = i, level = levels[i].now;
    for (int k = i - 3; k <= i + 3; k++) if (k >= 0 && k < STEPS) { int v = b.loraLevel(hzAt(k)); if (v > level) level = v, best = k; }   // strong signals are wide: find the middle
    uint32_t hz = hzAt(best);
    Spot* s = nullptr;
    for (auto& x : spots) if ((x.hz > hz ? x.hz - hz : hz - x.hz) < 120000) s = &x;
    if (!s) {
      if (spots.size() >= 12) spots.erase(std::min_element(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return (int32_t)(a.at - b.at) < 0; }));
      spots.push_back({hz, 0, -127, Spot::NOTHING, now - 60000, now});
      s = &spots.back();
    }
    if (now - s->at >= 2000) s->count++;
    s->at = now;
    if (level > s->peak) s->peak = level;
    if ((int32_t)(now - s->rest) < 0) return false;                     // tried a short time ago
    phase = HUNT; gotPacket = gotChirps = false;
    aim(s->hz, now);
    return true;
  }
  static uint32_t sooner(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0 ? a : b; }
  void keep(const LoraPacket& p, uint32_t now) {
    std::vector<std::string> unused;
    log.insert(log.begin(), Heard{p, explain(p.data, tuned.kind, unused), tuned.kind, now, radioText()});
    if (watchList.sel) watchList.sel++;                                 // stay on the same packet
    if (log.size() > 60) log.pop_back();
    watchList.clamp(log.size() + spots.size());
    packets++; gotPacket = true;
    bool known = false;
    for (auto& f : found) if (f.hz == tuned.hz && f.sf == tuned.sf && f.bandwidth == tuned.bandwidth && f.sync == tuned.sync) known = true;
    if (!known) { if (found.size() >= 6) found.erase(found.begin()); found.push_back(tuned); }
    if (phase == HUNT) lockEnd = nextSync = sooner(now + 120000, huntAt + 300000);   // the right settings: stay, but not forever
    else phaseEnd = sooner(now + 60000, phaseAt + 180000);
  }
  void about(const Spot& s) {
    lines.clear(); top = 0; isSpot = true; chosen.at = s.at;
    lines = {print("%.2f MHz (+-0.06)", s.hz / 1e6), print("Seen %d times", s.count), print("Strongest %d dBm", s.peak)};
    if (s.state == Spot::PACKETS) lines.push_back("LoRa: packets caught");
    else if (s.state == Spot::CHIRPS) { lines.push_back("LoRa chirps, but no"); lines.push_back("whole packet yet"); }
    else { lines.push_back("No LoRa found so far"); }
  }
  void search(Board& b, uint32_t now) {
    if (locked) {
      if ((int32_t)(now - nextSync) >= 0 && (int32_t)(now - lockEnd) < 0) {
        nextSync = now + TURN;
        if (tries[at].radio.kind == KIND_OTHER) {                // unknown network: try the usual sync words
          tuned.sync = tuned.sync == 0x12 ? 0x34 : tuned.sync == 0x34 ? 0x2B : 0x12;
          tuned.kind = tuned.sync == 0x34 ? KIND_LORAWAN : tuned.sync == 0x2B ? KIND_MESHTASTIC : KIND_OTHER;
        } else {
          size_t before = turn;
          do turn = (turn + 1) % tries.size(); while (!lookalike(tries[turn].radio, tries[at].radio));
          if (turn == before) return;                             // no lookalikes: just keep listening
          tuned = tries[turn].radio;
        }
        if (!b.loraStart(tuned)) page = BROKEN;
      }
      if ((int32_t)(now - lockEnd) < 0) return;
      locked = false; hits = 0; tries[at].rest = true; tries[at].until = now + 60000; // nothing came: try the others first
      at = (at + 1) % tries.size();
    }
    if (probing) {
      int r = b.loraProbed();
      if (r < 0) return;
      probing = false;
      if (r && ++hits >= 2) {
        locked = true; turn = at; lockEnd = now + 3 * TURN; nextSync = now + TURN;
        if (!b.loraStart(tuned)) page = BROKEN;
        return;
      }
      if (!r) { hits = 0; at = (at + 1) % tries.size(); }
    }
    for (size_t i = 0; i < tries.size() && tries[at].rest; i++) {
      if ((int32_t)(now - tries[at].until) >= 0) tries[at].rest = false; else at = (at + 1) % tries.size();
    }
    if (tries[at].rest) return;
    tuned = tries[at].radio;
    b.loraProbe(tuned); probing = true;
  }
  void listen(const LoraPacket& p, uint32_t now) {
    if (hunting && locked && p.good) { lockEnd = now + 600000; nextSync = lockEnd; }   // the right settings: stay
    std::vector<std::string> unused;
    Heard h{p, p.good ? explain(p.data, tuned.kind, unused) : "damaged", tuned.kind, now, radioText()};
    heard.insert(heard.begin(), h);
    if (heardList.sel) heardList.sel++;                                // stay on the same packet
    if (heard.size() > 40) heard.pop_back();
    heardList.clamp(heard.size());
  }
  void details(Board&) {
    lines.clear(); top = 0; isSpot = false;
    lines.push_back(print("%d dBm SNR %.0f, %d B", chosen.p.rssi, chosen.p.snr, (int)chosen.p.data.size()));
    lines.push_back(chosen.radio);
    std::vector<std::string> more;
    if (chosen.p.good) explain(chosen.p.data, chosen.kind, more); else more.push_back("Damaged on the way");
    for (auto& m : more) for (auto& w : wrapText(m, 24)) if (w.len) lines.push_back(m.substr(w.start, w.len));
    hexLines(chosen.p.data, 6, lines);
  }

  void say(uint32_t now) {
    size_t a = input.find_first_not_of(' ');
    if (a == std::string::npos) return;
    DeckFrame f; f.type = 'M'; f.from = id; f.number = ++number; f.name = me; f.text = input;
    chat.push_back({"me", input, WAIT, f.number, now});
    if (chat.size() > 30) chat.erase(chat.begin());
    out.push_back({packFrame(f), 'M', f.number, now});
    input.clear(); scroll = 0;
  }
  void take(const LoraPacket& p, uint32_t now) {
    DeckFrame f;
    if (!readFrame(p.data, f) || f.from == id) return;
    if (f.type == 'M') {
      chat.push_back({f.name, f.text, OTHER, 0, now});
      if (chat.size() > 30) chat.erase(chat.begin());
      if (page != CHAT) unread++;
    }
    if ((f.type == 'M' || f.type == 'P') && canSend) {                  // answer after a random pause: other decks answer too
      DeckFrame a; a.type = f.type == 'M' ? 'A' : 'R'; a.from = id; a.to = f.from; a.number = f.number; a.rssi = p.rssi; a.snr = lroundf(p.snr);
      reply = packFrame(a); replyAt = now + 100 + (id * 31u + f.number * 7u) % 400;
    }
    if (f.to != id) return;
    if (f.type == 'A') for (auto& l : chat) if (l.number == f.number && (l.state == SENT || l.state == SILENT)) l.state = ARRIVED;
    if (f.type == 'R' && pingAt && f.number == (uint8_t)pingNumber) {
      pingAt = 0; answers++;
      addResult(print("#%d there %d here %d", (int)f.number, f.rssi, p.rssi));
    }
  }
  void transmit(Board& b, uint32_t now) {
    if (b.loraSending() || (int32_t)(now - tryAt) < 0) return;
    if (wantPing && canSend && !pingAt) {
      wantPing = false;
      DeckFrame f; f.type = 'P'; f.from = id; f.number = ++number;
      out.push_back({packFrame(f), 'P', f.number, now});
      pingNumber = f.number;
    }
    bool answer = !reply.empty() && (int32_t)(now - replyAt) >= 0;
    if (!canSend || (!answer && out.empty())) return;
    const std::string& data = answer ? reply : out[0].data;
    uint32_t ms = airTime(tuned, data.size());
    int done = -1;                                                      // -1 waits, 0 failed, 1 sent
    if (budget.left >= ms) {
      int r = b.loraSend(data);
      if (r > 0) { budget.take(ms, now); done = 1; }
      else if (r < 0) done = 0;
      else tryAt = now + 100 + b.random() % 400;                        // somebody is talking
    }
    if (answer) { if (done >= 0 || now - replyAt > 3000) reply.clear(); return; }
    if (done < 0 && now - out[0].since > 20000) done = 0;
    if (done < 0) return;
    if (out[0].type == 'P') { if (done) { sent++; pingAt = now | 1; } else addResult("not sent"); }
    else for (auto& l : chat) if (l.state == WAIT && l.number == out[0].number) { l.state = done ? SENT : FAILED; l.at = now; }
    out.erase(out.begin());
  }

  static uint32_t hzAt(int i) { return 863050000 + (uint64_t)6900000 * i / (STEPS - 1); }
  static int height(int above, int high) { int v = (above + 6) * high / 65; return v < 0 ? 0 : v > high - 1 ? high - 1 : v; }   // 65 dB
  void sweep(Board& b) {
    if (levels.empty()) { levels.assign(STEPS, {-127, -127}); step = 0; }
    for (int i = 0; i < 10; i++) {
      int v = b.loraLevel(hzAt(step));
      Level& l = levels[step];
      l.now = v;
      if (v > l.peak) l.peak = v; else if (round % 3 == 0) l.peak--;      // peaks sink slowly, about 1 dB per second
      if (++step == STEPS) { step = 0; round++; }
    }
  }
};
