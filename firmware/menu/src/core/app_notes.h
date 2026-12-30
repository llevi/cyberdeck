#pragma once
#include "app.h"

// Splits text into screen rows. Breaks at spaces if possible.
struct Row { int start, len; };
inline std::vector<Row> wrapText(const std::string& t, int cols) {
  std::vector<Row> out;
  int n = t.size(), start = 0;
  for (;;) {
    int i = start;
    while (i < n && t[i] != '\n' && i - start < cols) i++;
    if (i < n && t[i] == '\n') { out.push_back({start, i - start}); start = i + 1; continue; }
    if (i >= n) {
      out.push_back({start, i - start});
      if (i - start >= cols) out.push_back({n, 0});   // the cursor needs a free place
      return out;
    }
    if (t[i] == ' ') { out.push_back({start, i - start}); start = i + 1; continue; }  // the space hangs over the edge
    int b = i;
    while (b > start && t[b - 1] != ' ') b--;
    if (b == start) b = i;                            // one very long word
    out.push_back({start, b - start});
    start = b;
  }
}

class NotesApp : public App {
 public:
  static constexpr size_t MAX_TEXT = 4000;
  static constexpr int MAX_NOTES = 50;
  const char* name() const override { return "Notes"; }

  void begin(Board& b, uint32_t) override { editing = confirm = false; message = ""; list = List(); notes = b.notes(); }
  void end(Board& b) override { if (editing) close(b); }

  bool key(Board& b, const Key& k, uint32_t now) override {
    if (editing) return editKey(b, k, now);
    message = "";
    if (confirm) {
      if (k.repeat) return true;
      confirm = false;
      if (k.code == KEY_ENTER) { if (!b.deleteNote(notes[list.sel - 1].id)) message = "not deleted"; notes = b.notes(); list.clamp(notes.size() + 1); }
      return true;
    }
    if (list.key(k, notes.size() + 1)) return true;
    if (k.code == KEY_ENTER && !k.repeat) { open(b); return true; }
    if (list.sel > 0 && !k.repeat && (k.code == KEY_DEL || (k.ch | 32) == 'd')) { confirm = true; return true; }
    if (k.repeat) return false;
    if ((k.ch | 32) == 'n') { list.sel = 0; open(b); return true; }
    if ((k.ch | 32) == 'p') { b.printNotes(); message = "sent to USB"; return true; }
    return false;
  }

  void tick(Board& b, uint32_t now) override {
    if (editing && dirty && (int32_t)(now - changed) > 3000) { save(b); if (failed) changed = now; }
  }

  void draw(Board& b, Screen& s, uint32_t now) override {
    if (!b.storageOk()) { s.bar("Notes", ""); s.center(s.h() / 2 - 8, "Storage error"); s.center(s.h() / 2 + 3, "Notes are not saved"); return; }
    if (editing) { drawEditor(s, now); return; }
    s.bar("Notes", message.empty() ? std::to_string(notes.size()) : message);
    if (confirm) {
      s.center(s.barH() + 6, "Delete this note?");
      s.center(s.barH() + 18, ascii(notes[list.sel - 1].title.c_str(), s.cols(NORMAL)).c_str());
      s.center(s.barH() + 34, "Enter = yes");
      return;
    }
    list.draw(s, notes.size() + 1, NORMAL, [&](int i) { return i ? ascii(notes[i - 1].title.c_str(), s.cols(NORMAL) - 1) : std::string("+ New note"); });
  }

  bool editing = false, confirm = false, dirty = false, failed = false;
  std::string text, message;
  int cursor = 0, id = 0;
  List list;
  std::vector<NoteInfo> notes;

 private:
  int cols = 21, rows = 5, top = 0;
  bool fresh = false;
  uint32_t changed = 0;

  void open(Board& b) {
    if (!b.storageOk()) return;
    text.clear(); id = 0;
    if (list.sel > 0) {
      id = notes[list.sel - 1].id;
      if (!b.loadNote(id, text)) { message = "can't open"; return; }   // never overwrite what could not be read
    } else if ((int)notes.size() >= MAX_NOTES) { message = "50 notes max"; return; }
    cursor = text.size(); top = 0; dirty = failed = false; editing = fresh = true;
  }
  void save(Board& b) {
    if (text.find_first_not_of(" \n") == std::string::npos) {           // an empty note is no note
      failed = id && !b.deleteNote(id);
      if (!failed) id = 0;
    } else failed = !b.saveNote(id, text);
    dirty = failed;
  }
  void close(Board& b) {
    if (dirty) save(b);
    editing = false;
    int was = id;
    notes = b.notes(); list.sel = 0;
    for (size_t i = 0; i < notes.size(); i++) if (notes[i].id == was) list.sel = i + 1;
    if (failed) message = "NOT SAVED";
  }
  int rowOf(const std::vector<Row>& r) const { int i = r.size() - 1; while (i > 0 && r[i].start > cursor) i--; return i; }
  void vertical(int d) {
    auto r = wrapText(text, cols);
    int i = rowOf(r), col = cursor - r[i].start, j = i + d;
    if (j < 0) { cursor = 0; return; }
    if (j >= (int)r.size()) { cursor = text.size(); return; }
    cursor = r[j].start + (col < r[j].len ? col : r[j].len);
    if (rowOf(r) != j && cursor > r[j].start) cursor--;                 // a full row ends where the next one starts
  }
  void insert(char c, uint32_t now) {
    if (text.size() >= MAX_TEXT) return;
    text.insert(text.begin() + cursor++, c); dirty = true; changed = now;
  }
  void erase(int at, uint32_t now) { if (at < 0 || at >= (int)text.size()) return; text.erase(at, 1); dirty = true; changed = now; }

  bool editKey(Board& b, const Key& k, uint32_t now) {
    if (fresh && k.repeat) return true;                                 // the key that opened the note is still down
    fresh = false;
    auto r = wrapText(text, cols);
    switch (k.code) {
      case KEY_ESC: close(b); return true;
      case KEY_LEFT: if (cursor > 0) cursor--; return true;
      case KEY_RIGHT: if (cursor < (int)text.size()) cursor++; return true;
      case KEY_UP: vertical(-1); return true;
      case KEY_DOWN: if (k.button && cursor == (int)text.size()) cursor = 0; else vertical(1); return true;   // PRG has no "up"
      case KEY_PGUP: for (int i = 0; i < rows - 1; i++) vertical(-1); return true;
      case KEY_PGDN: for (int i = 0; i < rows - 1; i++) vertical(1); return true;
      case KEY_HOME: cursor = r[rowOf(r)].start; return true;
      case KEY_END: { int i = rowOf(r); cursor = r[i].start + r[i].len; if (rowOf(r) != i && cursor > r[i].start) cursor--; return true; }
      case KEY_BACK: if (cursor > 0) erase(--cursor, now); return true;
      case KEY_DEL: erase(cursor, now); return true;
      case KEY_ENTER: if (!k.pad && !k.button) insert('\n', now); return true;       // a tap must not change the text
      case KEY_TAB: insert(' ', now); insert(' ', now); return true;
    }
    if (k.ctrl && (k.ch == 's' || k.ch == 'S')) { save(b); return true; }
    if (k.ch >= 32 && k.ch < 127 && !k.ctrl) insert(k.ch, now);
    return true;
  }
  void drawEditor(Screen& s, uint32_t now) {
    cols = (s.w() - 1) / s.charW(NORMAL); rows = (s.h() - s.barH() - 1) / s.rowH(NORMAL);
    auto r = wrapText(text, cols);
    int at = rowOf(r);
    if (at < top) top = at;
    if (at >= top + rows) top = at - rows + 1;
    if (top > (int)r.size() - 1) top = r.size() - 1;
    s.bar(id ? "Edit note" : "New note", failed ? "NOT SAVED" : text.size() >= MAX_TEXT ? "FULL" : dirty ? "*" : id ? "saved" : "");
    for (int i = 0; i < rows && top + i < (int)r.size(); i++) {
      int y = s.barH() + 1 + i * s.rowH(NORMAL);
      s.text(1, y, ascii(text.substr(r[top + i].start, r[top + i].len).c_str(), cols).c_str());
      if (top + i == at && (now - changed < 500 || now / 500 % 2 == 0))
        s.fill(1 + (cursor - r[at].start < cols ? cursor - r[at].start : cols - 1) * s.charW(NORMAL), y + s.rowH(NORMAL) - 2, s.charW(NORMAL) - 1, 2, ACCENT);
    }
  }
};
