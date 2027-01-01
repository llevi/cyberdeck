#pragma once
#include "app.h"
#include "app_notes.h"

// Files on a WebDAV server in your own network: look into folders, read a text, keep it as a note, send a note.
class FilesApp : public App {
 public:
  enum Page { HOME, SETUP, FOLDER, WAIT, VIEW, KEEP, PICK, NAME, REPLACE, MESSAGE };
  static constexpr size_t MAX_VIEW = 16000;
  const char* name() const override { return "Files"; }
  bool secret() const override { return true; }
  void begin(Board&, uint32_t) override { page = HOME; home = List(); wipe(); }
  void end(Board& b) override { b.filesStop(); wipe(); }

  bool key(Board& b, const Key& k, uint32_t) override {
    bool esc = k.code == KEY_ESC && !k.repeat, back = esc || (k.code == KEY_BACK && !k.repeat), enter = k.code == KEY_ENTER && !k.repeat, sure = enter && !k.pad;
    switch (page) {
      case HOME:
        if (home.key(k, 2)) return true;
        if (!enter) return false;
        if (home.sel == 0 && b.net().ssid.empty()) say(HOME, "No Wi-Fi saved", "Settings > Update");
        else if (home.sel == 0 && !b.files().url.empty()) { dir = "/"; load(b); }
        else { page = SETUP; field = 0; note.clear(); for (auto& x : in) x.clear(); in[0] = b.files().url.empty() ? "https://" : b.files().url; in[1] = b.files().user; }
        return true;
      case SETUP:
        if (esc) { wipe(); page = HOME; }
        else if (sure) { DavServer s; note = field ? "" : or_(davParse(in[0], "", "", s)); if (note.empty() && ++field == 3) { b.filesServer(in[0], in[1], in[2]); wipe(); page = HOME; home.sel = 0; } }
        else type(k, in[field], 100);
        return true;
      case FOLDER: {
        int n = files.items.size() + 1;
        if (list.key(k, n)) return true;
        if (back || (k.code == KEY_LEFT && !k.repeat)) { if (dir == "/") { leave(b); page = HOME; } else { size_t p = dir.rfind('/', dir.size() - 2); from = dir.substr(p + 1, dir.size() - p - 2); dir.erase(p + 1); load(b); } return true; }
        if (!enter && !(k.code == KEY_RIGHT && !k.repeat)) return true;
        if (!list.sel) { notes = b.notes(); picks = List(); page = PICK; return true; }
        const DavEntry& e = files.items[list.sel - 1]; file = e.name;
        if (e.dir) { dir += e.name + "/"; load(b); } else if (e.size > MAX_VIEW) say(FOLDER, "Too big to show", size(e.size) + ", 16K is the most"); else start(b, FileJob::GET, dir + file);
        return true;
      }
      case WAIT: if (back) { b.filesStop(); if (had) dir = shownDir; from.clear(); sent = false; page = had ? FOLDER : HOME; if (!had) leave(b); } return true;
      case VIEW: {
        int last = (int)rows.size() > lines ? rows.size() - lines : 0;
        if (back) { text.clear(); rows.clear(); page = FOLDER; } else if (enter) page = KEEP;
        else if (k.code == KEY_UP) top--; else if (k.code == KEY_DOWN) { if (k.button) top = top >= last ? 0 : top + lines - 1; else top++; }
        else if (k.code == KEY_PGUP) top -= lines - 1; else if (k.code == KEY_PGDN || k.code == KEY_SPACE) top += lines - 1; else if (k.code == KEY_HOME) top = 0; else if (k.code == KEY_END) top = last;
        if (top > last) top = last;
        if (top < 0) top = 0;
        return true;
      }
      case KEEP:
        if (back) page = VIEW;
        else if (sure) {
          int id = 0; bool full = (int)b.notes().size() >= NotesApp::MAX_NOTES, ok = !full && text.size() <= NotesApp::MAX_TEXT && b.saveNote(id, text);
          say(VIEW, ok ? "Saved in Notes" : full ? "50 notes max" : text.size() > NotesApp::MAX_TEXT ? "Too long for Notes" : "Not saved", ok ? "" : full ? "Delete one first" : text.size() > NotesApp::MAX_TEXT ? "4000 letters max" : "Storage error");
        }
        return true;
      case PICK:
        if (picks.key(k, notes.size())) return true;
        if (back) page = FOLDER;
        else if (enter && !notes.empty()) {
          file.clear(); for (char c : ascii(notes[picks.sel].title.c_str(), 30)) file += isalnum((uint8_t)c) || strchr(" -_.", c) ? c : '_';
          while (!file.empty() && strchr(" .", file.back())) file.pop_back();
          while (!file.empty() && strchr(" .", file[0])) file.erase(0, 1);
          if (file.empty()) file = "note";
          file += ".txt"; page = NAME;
        }
        return true;
      case NAME:
        if (esc) page = PICK;
        else if (sure) { if (!file.empty() && file[0] != '.' && file.back() != ' ') send(b, false); }
        else if (!strchr("/\\:*?\"<>|", k.ch ? k.ch : 'x')) type(k, file, 60);
        return true;
      case REPLACE: if (back) page = NAME; else if (sure) send(b, true); return true;
      case MESSAGE: if (back || enter) page = after; return true;
    }
    return false;
  }
  void tick(Board& b, uint32_t) override {
    if (page != WAIT) return;
    FilesInfo i = b.files();
    if (i.state == FILE_ERROR) { b.filesAck(); if (op == FileJob::LIST && !had) leave(b); say(had ? FOLDER : HOME, "Did not work:", i.problem); if (had) dir = shownDir; from.clear(); sent = false; }
    else if (i.state == FILE_EXISTS) { b.filesAck(); page = REPLACE; }
    else if (i.state == FILE_DONE && op == FileJob::LIST) {
      b.filesTake(files, text); had = true; shownDir = dir; list = List(); page = FOLDER;
      std::stable_sort(files.items.begin(), files.items.end(), [](const DavEntry& x, const DavEntry& y) { return x.dir != y.dir ? x.dir : strcasecmp(ascii(x.name.c_str()).c_str(), ascii(y.name.c_str()).c_str()) < 0; });     // accents: near their letter
      for (size_t n = 0; n < files.items.size(); n++) if (files.items[n].name == from) list.sel = n + 1;
      from.clear(); if (sent) { sent = false; say(FOLDER, "Sent", ""); }
    }
    else if (i.state == FILE_DONE && op == FileJob::GET) {
      DavList none; std::string raw; b.filesTake(none, raw); size_t odd = 0; for (uint8_t c : raw) odd += !c || (c < 32 && !strchr("\n\r\t\f", c));
      if (odd * 50 > raw.size()) { say(FOLDER, "Not a text file", ""); return; }
      if (!raw.compare(0, 3, "\xEF\xBB\xBF")) raw.erase(0, 3);
      text.clear(); for (size_t p = 0; p < raw.size();) { size_t e = raw.find('\n', p); if (e == std::string::npos) e = raw.size(); std::string l; for (size_t q = p; q < e; q++) if (raw[q] == '\t') l += "  "; else if (raw[q] != '\r') l += raw[q]; text += ascii(l.c_str(), MAX_VIEW); if (e < raw.size()) text += '\n'; p = e + 1; }
      top = cols = 0; page = VIEW;
    }
    else if (i.state == FILE_DONE) { b.filesAck(); sent = true; from = file; load(b); }
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    int y = s.barH() + 2, r = s.rowH(NORMAL), c = s.cols(NORMAL); FilesInfo i = b.files();
    switch (page) {
      case HOME:
        s.bar("Files", ""); home.draw(s, 2, NORMAL, [](int n) { return std::string(n ? "Set up the server" : "Open the server"); });
        s.text(2, y + 3 * r, i.url.empty() ? "No server yet" : ascii(i.url.c_str(), s.cols(SMALL) - 1).c_str(), SMALL);
        if (i.lowK) s.text(2, y + 4 * r, ("Free KB: " + std::to_string(i.freeK) + ", lowest " + std::to_string(i.lowK)).c_str(), SMALL);
        break;
      case SETUP: {
        static const char* const T[] = {"Server address", "User", "Password"}; s.bar(T[field], std::to_string(field + 1) + "/3"); edit(s, y + 2, in[field], now);
        s.center(y + 3 * r + 1, !note.empty() ? note.c_str() : field == 0 ? "https://SERVER/FOLDER" : field == 1 ? "empty = no login" : !strncasecmp(in[0].c_str(), "http://", 7) ? "http: NOT encrypted!" : "encrypted (https)", SMALL); s.center(y + 4 * r, "Enter = next  Esc = stop", SMALL); break;
      }
      case FOLDER:
        s.bar(dir == "/" ? "/" : tail(ascii(dir.c_str(), 200), c - 7), files.more ? "150+" : std::to_string(files.items.size()));
        list.draw(s, files.items.size() + 1, NORMAL, [&](int n) -> std::string {
          if (!n) return "+ Send a note here";
          const DavEntry& e = files.items[n - 1]; std::string z = e.dir ? "/" : size(e.size); size_t w = c - 2 - z.size(); return e.dir ? ascii(e.name.c_str(), w) + "/" : pad(ascii(e.name.c_str(), w), w) + " " + z;
        });
        break;
      case WAIT:
        s.bar("Files", ""); s.center(y + r, i.state == FILE_JOIN ? "Joining Wi-Fi" : op == FileJob::PUT ? "Sending" : "Reading"); s.center(y + 2 * r + 2, std::string(1 + now / 400 % 3, '.').c_str()); s.center(y + 4 * r, "Esc = stop", SMALL); break;
      case VIEW: {
        int w = (s.w() - 4) / s.charW(NORMAL); lines = (s.h() - s.barH() - 1) / r; if (w != cols) { cols = w; rows = wrapText(text, cols); }
        int last = (int)rows.size() > lines ? rows.size() - lines : 0; s.bar(ascii(file.c_str(), c - 5), std::to_string(last ? top * 100 / last : 100) + "%");
        for (int n = 0; n < lines && top + n < (int)rows.size(); n++) s.text(1, s.barH() + 1 + n * r, text.substr(rows[top + n].start, rows[top + n].len).c_str());
        break;
      }
      case KEEP: s.bar("Keep it", ""); s.center(y + 4, "Save a copy"); s.center(y + 4 + r, "in Notes?"); s.center(y + 3 * r, "Enter = yes"); s.center(y + 4 * r + 1, "accents are lost", SMALL); break;
      case PICK: s.bar("Send which note?", std::to_string(notes.size())); if (notes.empty()) s.center(y + r, "No notes"); else picks.draw(s, notes.size(), NORMAL, [&](int n) { return ascii(notes[n].title.c_str(), c - 1); }); break;
      case NAME: s.bar("File name", ""); edit(s, y + 2, file, now); s.center(y + 4 * r, "Enter = send", SMALL); break;
      case REPLACE: s.bar("Already there", ""); s.center(y + 4, ascii(file.c_str(), c).c_str()); s.center(y + 4 + r, "Replace it?"); s.center(y + 3 * r, "Enter = yes"); break;
      case MESSAGE: s.bar("Files", ""); s.center(y + r - 2, big.c_str()); s.center(y + 2 * r + 2, ascii(small.c_str(), s.cols(SMALL)).c_str(), SMALL); s.center(y + 4 * r, "Enter = back", SMALL); break;
    }
  }
  Page page = HOME; List home, list, picks; DavList files; std::string dir = "/", text, file, in[3]; int top = 0, field = 0; std::vector<NoteInfo> notes; std::vector<Row> rows;

 private:
  Page after = HOME; std::string big, small, note, from, shownDir; FileJob::Op op = FileJob::LIST; bool had = false, sent = false; int cols = 0, lines = 5;
  static std::string or_(const char* p) { return p ? p : ""; }
  static std::string size(uint32_t n) { return n < 1000 ? std::to_string(n) : n < 1000000 ? std::to_string((n + 512) / 1024) + "K" : n < 1000000000 ? std::to_string(n / 1048576) + "M" : "big"; }
  static std::string tail(const std::string& s, size_t n) { return s.size() <= n ? s : s.substr(s.size() - n); }
  void wipe() { in[2].assign(in[2].size(), 0); for (auto& x : in) x.clear(); files = DavList(); text.clear(); rows.clear(); notes.clear(); had = sent = false; from.clear(); note.clear(); }
  void leave(Board& b) { b.filesStop(); files = DavList(); had = false; }
  void say(Page next, const std::string& a, const std::string& z) { after = next; big = a; small = z; page = MESSAGE; }
  void start(Board& b, FileJob::Op o, const std::string& path, const std::string& data = "", bool force = false) { FileJob j; j.op = op = o; j.path = path; j.text = data; j.force = force; page = WAIT; b.filesStart(j); }
  void load(Board& b) { start(b, FileJob::LIST, dir); }
  void send(Board& b, bool force) {
    std::string t; if (!b.loadNote(notes[picks.sel].id, t)) { say(FOLDER, "Can't read the note", ""); return; }
    start(b, FileJob::PUT, dir + file, t, force);
  }
  static void type(const Key& k, std::string& t, size_t most) { if (k.code == KEY_BACK) { if (!t.empty()) t.pop_back(); } else if (k.ch >= 32 && k.ch < 127 && !k.ctrl && t.size() < most) t += k.ch; }
  static void edit(Screen& s, int y, const std::string& t, uint32_t now) {        // two rows, the end is always visible
    int c = (s.w() - 4) / s.charW(NORMAL), r = s.rowH(NORMAL), first = (int)t.size() / c > 1 ? (t.size() / c - 1) * c : 0, at = t.size() - first;
    for (int i = 0; i < 2; i++) if (first + i * c < (int)t.size()) s.text(2, y + i * (r + 2), t.substr(first + i * c, c).c_str());
    if (now / 500 % 2 == 0) s.fill(2 + at % c * s.charW(NORMAL), y + at / c * (r + 2) + r - 1, s.charW(NORMAL) - 1, 2, ACCENT);
  }
};
