#pragma once
#include <deque>
#include "app.h"

class SnakeApp : public App {
 public:
  struct Cell { int x, y; bool operator==(const Cell& o) const { return x == o.x && y == o.y; } };
  enum State { READY, RUN, PAUSE, OVER };
  const char* name() const override { return "Snake"; }
  void begin(Board& b, uint32_t) override { best = b.loadNumber("snake"); state = READY; body.clear(); }

  bool key(Board& b, const Key& k, uint32_t now) override {
    Cell d{0, 0};
    char c = k.ch | 0x20;
    if (k.code == KEY_UP || c == 'w') d = {0, -1};
    else if (k.code == KEY_DOWN || c == 's') d = {0, 1};
    else if (k.code == KEY_LEFT || c == 'a') d = {-1, 0};
    else if (k.code == KEY_RIGHT || c == 'd') d = {1, 0};
    if (d.x || d.y) {
      if (state == READY || state == PAUSE) { if (state == READY) reset(b); state = RUN; next = now + delay(); }
      if (state != RUN || k.repeat) return true;
      Cell last = turns.empty() ? dir : turns.back();
      if (turns.size() < 2 && !(d == last) && !(d.x == -last.x && d.y == -last.y)) turns.push_back(d);
      return true;
    }
    if (k.repeat) return k.code == KEY_ENTER || k.code == KEY_SPACE;
    if (k.code == KEY_ENTER || k.code == KEY_SPACE || c == 'p') {
      if (state == RUN) state = PAUSE;
      else { if (state != PAUSE) reset(b); state = RUN; next = now + delay(); }
      return true;
    }
    return false;
  }
  void tick(Board& b, uint32_t now) override {
    if (state == RUN && b.keyboard().link != LINK_READY) state = PAUSE;
    if (state != RUN || !gw || (int32_t)(now - next) < 0) return;
    next = now + delay();
    step(b);
  }
  void draw(Board&, Screen& s, uint32_t) override {
    cell = s.w() / 32 < 4 ? 4 : s.w() / 32;
    int y0 = s.barH() + 1;
    gw = (s.w() - 2) / cell; gh = (s.h() - y0 - 2) / cell;
    int ox = (s.w() - gw * cell) / 2, oy = y0 + (s.h() - y0 - gh * cell) / 2;
    s.bar("Snake " + std::to_string(score), "best " + std::to_string(best));
    s.frame(ox - 1, oy - 1, gw * cell + 2, gh * cell + 2);
    for (size_t i = 0; i < body.size(); i++) s.fill(ox + body[i].x * cell, oy + body[i].y * cell, cell - (i ? 1 : 0), cell - (i ? 1 : 0));
    if (!body.empty()) s.frame(ox + food.x * cell, oy + food.y * cell, cell, cell, ACCENT);
    const char *a = nullptr, *c = "Enter = start";
    if (state == READY) a = "Arrows or WASD";
    if (state == PAUSE) { a = "Pause"; c = "Enter = go on"; }
    if (state == OVER) { a = record ? "New record!" : "Game over"; c = "Enter = again"; }
    if (a) {
      int w = 15 * s.charW(NORMAL), h = 2 * s.rowH(NORMAL) + 5, y = y0 + (s.h() - y0 - h) / 2;
      s.fill((s.w() - w) / 2, y, w, h, PAPER);
      s.frame((s.w() - w) / 2, y, w, h);
      s.center(y + 3, a); s.center(y + 3 + s.rowH(NORMAL), c);
    }
  }
  State state = READY;
  std::deque<Cell> body, turns;
  Cell dir{1, 0}, food{0, 0};
  int score = 0, best = 0, gw = 0, gh = 0;
  bool record = false;

 private:
  int cell = 4;
  uint32_t next = 0;
  uint32_t delay() const { int d = 200 - score * 4; return d < 80 ? 80 : d; }
  bool inside(Cell c) const { for (auto& b : body) if (b == c) return true; return false; }
  void reset(Board& b) {
    body.clear(); turns.clear(); dir = {1, 0}; score = 0; record = false;
    for (int i = 0; i < 4; i++) body.push_back({gw / 4 + 3 - i, gh / 2});
    placeFood(b);
  }
  void placeFood(Board& b) {
    int free = gw * gh - (int)body.size();
    if (free <= 0) return;
    int pick = b.random() % free;
    for (int y = 0; y < gh; y++) for (int x = 0; x < gw; x++) if (!inside({x, y}) && pick-- == 0) { food = {x, y}; return; }
  }
  void step(Board& b) {
    if (!turns.empty()) { dir = turns.front(); turns.pop_front(); }
    Cell head{body[0].x + dir.x, body[0].y + dir.y};
    bool eat = head == food;
    Cell tail = body.back();
    if (!eat) body.pop_back();                                         // the tail moves away first
    if (head.x < 0 || head.y < 0 || head.x >= gw || head.y >= gh || inside(head)) { if (!eat) body.push_back(tail); over(b); return; }
    body.push_front(head);
    if (eat) { score++; if ((int)body.size() == gw * gh) over(b); else placeFood(b); }
  }
  void over(Board& b) {
    state = OVER; record = score > best;
    if (record) { best = score; b.saveNumber("snake", best); }
  }
};
