// AI chat: the messages, the picture, and the text format of the relay. No network code, so the PC test can check it.
//   POST /ask {"text": "..."} -> 202 {"id": "..."}     GET /answer/<id> -> 202 not ready, 200 {"text": "..."}
#pragma once
#include "app.h"
#include "app_notes.h"

inline std::string jsonQuote(const std::string& s) {
  std::string o = "\"";
  for (unsigned char c : s) { if (c == '"' || c == '\\') { o += '\\'; o += (char)c; } else if (c < 32) { char t[8]; snprintf(t, sizeof t, "\\u%04x", c); o += t; } else o += (char)c; }
  return o + "\"";
}
// Reads the text at s[i] == '"'. Afterwards i is behind it. False: the text ends too early (o has what was there).
inline bool jsonString(const std::string& s, size_t& i, std::string& o) {
  auto hex = [&](uint32_t& u) { u = 0; if (i + 4 > s.size()) return false; for (int k = 0; k < 4; k++) { char c = s[i++] | 32; if (c >= '0' && c <= '9') c -= '0'; else if (c >= 'a' && c <= 'f') c -= 'a' - 10; else return false; u = u << 4 | (uint8_t)c; } return true; };
  o.clear();
  for (i++; i < s.size();) {
    char c = s[i++];
    if (c == '"') return true;
    if (c != '\\') { o += c; continue; }
    if (i >= s.size()) return false;
    c = s[i++];
    if (c == 'n') o += '\n'; else if (c == 't') o += ' '; else if (c == 'r' || c == 'b' || c == 'f') continue;
    else if (c == 'u') {
      uint32_t u, v; if (!hex(u)) return false;
      if (u >= 0xD800 && u < 0xDC00 && s.compare(i, 2, "\\u") == 0) { i += 2; if (!hex(v)) return false; u = 0x10000 + ((u & 0x3FF) << 10) + (v & 0x3FF); }
      if (u < 0x80) o += (char)u;
      else if (u < 0x800) { o += (char)(0xC0 | u >> 6); o += (char)(0x80 | (u & 63)); }
      else if (u < 0x10000) { o += (char)(0xE0 | u >> 12); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
      else { o += (char)(0xF0 | u >> 18); o += (char)(0x80 | (u >> 12 & 63)); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
    } else o += c;
  }
  return false;
}
// The text that belongs to a name in the outer { } of the answer. A name inside another text or a deeper { } does not count.
inline bool jsonFind(const std::string& s, const char* name, std::string& value) {
  int depth = 0; std::string t;
  for (size_t i = 0; i < s.size();) {
    char c = s[i];
    if (c == '{' || c == '[') depth++; else if (c == '}' || c == ']') depth--;
    if (c != '"') { i++; continue; }
    if (!jsonString(s, i, t)) return false;
    size_t j = s.find_first_not_of(" \t\r\n", i);
    if (depth != 1 || j == std::string::npos || s[j] != ':') continue;
    j = s.find_first_not_of(" \t\r\n", j + 1);
    if (t != name) continue;
    if (j == std::string::npos || s[j] != '"') return false;
    return jsonString(s, j, value);
  }
  return false;
}

// Collects a web answer. feed() is true when everything is there.
struct HttpAnswer {
  static constexpr size_t MAX = 8192;
  int status = 0; std::string raw, body;
  bool feed(const char* p, size_t n) {
    raw.append(p, std::min(n, MAX - raw.size()));
    size_t e = raw.find("\r\n\r\n"); if (e == std::string::npos) return raw.size() >= MAX;
    if (!status && raw.compare(0, 5, "HTTP/") == 0) { size_t a = raw.find(' '); if (a < e) status = atoi(raw.c_str() + a + 1); }
    std::string head = raw.substr(0, e + 2); for (char& c : head) if (c >= 'A' && c <= 'Z') c += 32;
    body = raw.substr(e + 4);
    size_t a = head.find("\r\ncontent-length:"); return raw.size() >= MAX || (a != std::string::npos && body.size() >= (size_t)atol(head.c_str() + a + 17));
  }
};
inline std::string relayProblem(int status) {
  if (status == 0) return "No answer from the relay.";
  if (status == 401 || status == 403) return "The relay refused the token. Type: /token TOKEN";
  if (status == 429) return "Question limit reached (20 an hour, 200 a day). Try again later.";
  return "Relay error " + std::to_string(status) + ".";
}
// "http://10.0.0.5:8080/" -> "10.0.0.5:8080"; empty if it can't be an address
inline std::string relayAddress(std::string s) {
  if (s.rfind("http://", 0) == 0) s = s.substr(7);
  while (!s.empty() && (s.back() == '/' || s.back() == ' ')) s.pop_back();
  if (s.empty() || s.size() > 60) return "";
  for (char c : s) if (!isalnum((unsigned char)c) && c != '.' && c != ':' && c != '-') return "";
  return s;
}
inline bool goodId(const std::string& s) { if (s.empty() || s.size() > 64) return false; for (char c : s) if (!isalnum((unsigned char)c) && c != '-' && c != '_' && c != '.') return false; return true; }

// One question. request(head, data, answer) gives "" or the problem. True: answer is from the AI; false: it says what went wrong.
template <class Request, class Clock, class Wait>
bool askRelay(const std::string& text, const std::string& token, std::string& answer, Request request, Clock clock, Wait wait) {
  std::string key = token.empty() ? "" : "X-Deck-Token: " + token + "\r\n", id; HttpAnswer h; answer.clear();
  std::string bad = request("POST /ask HTTP/1.0\r\n" + key, "{\"text\":" + jsonQuote(text) + "}", h);
  if (!bad.empty()) { answer = "Relay: " + bad + "."; return false; }
  if (h.status != 202 && h.status != 200) { answer = relayProblem(h.status); return false; }
  if (!jsonFind(h.body, "id", id) || !goodId(id)) { answer = "The relay sent no id."; return false; }
  for (uint32_t t0 = clock(); clock() - t0 < 60000;) {
    wait(3000); h = HttpAnswer(); bad = request("GET /answer/" + id + " HTTP/1.0\r\n" + key, "", h);
    if (!bad.empty() || !h.status || h.status == 202 || h.status == 429 || h.status >= 500) continue;     // a short problem: ask again
    if (h.status != 200) { answer = h.status == 404 ? "The relay lost the question." : relayProblem(h.status); return false; }
    if (jsonFind(h.body, "text", answer)) return true;
    if (answer.empty()) { answer = "The relay sent no text."; return false; }
    answer += "... (cut)"; return true;
  }
  answer = "No answer, try again."; return false;
}

struct Chat {
  enum Who { ME, AI, NOTE };
  struct Msg { Who who; std::string text; };
  static constexpr size_t MAX_MSGS = 12, MAX_BYTES = 6000;
  std::vector<Msg> msgs;
  bool thinking = false; uint32_t since = 0;
  int top = 0;                                                       // first row on the screen

  void add(Who who, const std::string& text) {
    std::string t; size_t a = 0;                                     // plain letters, but keep the line breaks
    for (size_t e; a <= text.size(); a = e + 1) { e = std::min(text.find('\n', a), text.size()); if (a) t += '\n'; t += ascii(text.substr(a, e - a).c_str(), 4000); }
    while (!t.empty() && (t.back() == '\n' || t.back() == ' ')) t.pop_back();
    if (t.size() > 4000) t = t.substr(0, 4000) + "...";
    msgs.push_back({who, (who == ME ? ">" : who == NOTE ? "* " : "") + (t.empty() ? "(empty)" : t)});
    size_t sum = 0; for (auto& m : msgs) sum += m.text.size();
    while (msgs.size() > 1 && (msgs.size() > MAX_MSGS || sum > MAX_BYTES)) { sum -= msgs[0].text.size(); msgs.erase(msgs.begin()); }
    jump = true;
  }
  void scroll(int rows) { top += rows; jump = false; }               // draw() keeps it inside
  bool key(uint8_t code) {
    switch (code) {
      case KEY_UP: scroll(-1); return true; case KEY_DOWN: scroll(1); return true;
      case KEY_PGUP: scroll(-4); return true; case KEY_PGDN: scroll(4); return true;
      case KEY_HOME: scroll(-9999); return true; case KEY_END: scroll(9999); return true;
    }
    return false;
  }
  void draw(Screen& s, const std::string& state, const std::string& input, bool relay, uint32_t now) {
    s.clear();
    s.bar("AI chat", thinking ? std::to_string((now - since) / 1000) + "s" : state);
    int r = s.rowH(SMALL), c = s.cols(SMALL) - 1, y = s.barH() + 1, inputY = s.h() - r - 1, fit = (inputY - 1 - y) / r, last = 0;
    struct Part { const std::string* text; int start, len; }; std::vector<Part> rows;
    for (auto& m : msgs) {
      last = rows.size();
      for (auto& w : wrapText(m.text, c)) if (w.len || w.start < (int)m.text.size()) rows.push_back({&m.text, w.start, w.len});
    }
    const std::string dots = std::string("thinking") + std::string(1 + now / 400 % 3, '.');
    if (thinking) rows.push_back({&dots, 0, (int)dots.size()});
    int most = std::max(0, (int)rows.size() - fit);
    if (jump) { top = thinking ? most : std::min(last, most); jump = false; }      // a long answer is read from its first line
    top = std::max(0, std::min(top, most));
    for (int i = 0; i < fit && top + i < (int)rows.size(); i++) s.text(1, y + i * r, rows[top + i].text->substr(rows[top + i].start, rows[top + i].len).c_str(), SMALL);
    if (rows.empty()) {
      s.center(y + r / 2, relay ? "Type a question, Enter" : "No relay yet. Type", SMALL); s.center(y + 2 * r, relay ? "Up/Down = scroll" : "/relay ADDRESS:PORT", SMALL); s.center(y + 3 * r + r / 2, relay ? "Tab = VPN status" : "or /relay fake to try it", SMALL);
    }
    if (most) { int space = fit * r, size = std::max(4, space * fit / (int)rows.size()); s.fill(s.w() - 2, y + (space - size) * top / most, 2, size); }
    s.fill(0, inputY - 1, s.w(), 1);
    std::string in = input;
    if (in.rfind("/token ", 0) == 0) for (size_t i = 7; i + 1 < in.size(); i++) in[i] = '*';           // only the last letter can be seen
    if ((int)in.size() > c - 2) in = in.substr(in.size() - (c - 2));
    s.text(1, inputY + 1, (">" + in + (now / 500 % 2 ? "_" : "")).c_str(), SMALL);
  }
 private:
  bool jump = false;
};
