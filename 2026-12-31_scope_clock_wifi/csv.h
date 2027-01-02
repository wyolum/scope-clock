// Reads a CSV file of XY points as it arrives, in pieces of any size.
//   x,y             one still picture
//   frame,x,y       an animation; frame is anything that changes from picture to picture
//   frame,x,y,draw  draw 0 travels to the point without drawing
// A header row is optional. With one, the columns can be in any order and others are ignored.
// Blank lines and lines starting with # are skipped. The first problem stops it, and names the line.
#pragma once
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

struct PointSink {
  // Empty, or what is wrong.
  virtual std::string point(double x, double y, bool draw, bool new_picture) = 0;
};

class Csv {
 public:
  static const size_t MAX_LINE = 400;

  explicit Csv(PointSink &sink) : sink_(sink) {}
  void begin() {
    problem_.clear(); line_.clear(); frame_.clear();
    number_ = 1; columns_ = 0; rows_ = 0; bytes_ = 0;
    after_cr_ = false;
    x_ = y_ = f_ = d_ = -1;
  }
  const std::string &problem() const { return problem_; }

  void feed(const char *s, size_t n) {
    for (size_t i = 0; i < n && problem_.empty(); i++) {
      unsigned char c = s[i];
      static const unsigned char MARK[] = {0xef, 0xbb, 0xbf};           // Excel starts its UTF-8 files with these
      if (bytes_ < 3 && c == MARK[bytes_]) { bytes_++; continue; }
      bytes_ = 3;
      if (c == '\n' && after_cr_) { after_cr_ = false; continue; }      // the second half of a Windows line end
      after_cr_ = c == '\r';
      if (c == '\n' || c == '\r') { end_line(); continue; }
      if (c == 0 || c == 0xff || c == 0xfe) problem_ = "That isn't a plain CSV text file. If it came from a spreadsheet, export it as CSV (UTF-8).";
      else if (line_.size() >= MAX_LINE) wrong("is too long. The most is 400 characters.");
      else line_ += (char)c;
    }
  }
  // After the last piece. True if all of it was good.
  bool finish() {
    if (problem_.empty() && !line_.empty()) end_line();
    if (problem_.empty() && !rows_) problem_ = "That file has no points in it.";
    return problem_.empty();
  }

 private:
  PointSink &sink_;
  std::string problem_, line_, frame_;
  std::vector<std::string> cell_;
  uint32_t number_ = 1, rows_ = 0;
  size_t columns_ = 0;
  int x_ = -1, y_ = -1, f_ = -1, d_ = -1, bytes_ = 0;      // the columns; -1: there isn't one
  bool after_cr_ = false;

  void wrong(const std::string &what) { problem_ = "Line " + std::to_string(number_) + " " + what; }

  static std::string shown(const std::string &s) {                      // what was in the file, safe to repeat
    std::string o;
    for (char c : s.substr(0, 20)) o += c >= 32 && c < 127 ? c : '?';
    return "\"" + o + (s.size() > 20 ? "..." : "") + "\"";
  }

  void split() {
    cell_.assign(1, "");
    bool quoted = false;
    for (size_t i = 0; i < line_.size(); i++) {
      char c = line_[i];
      if (c == '"') {
        if (quoted && i + 1 < line_.size() && line_[i + 1] == '"') { cell_.back() += c; i++; }
        else quoted = !quoted;
      } else if (c == ',' && !quoted) cell_.push_back("");
      else cell_.back() += c;
    }
    for (std::string &s : cell_) {
      size_t a = s.find_first_not_of(" \t"), b = s.find_last_not_of(" \t");
      s = a == std::string::npos ? "" : s.substr(a, b - a + 1);
    }
  }

  static bool number(const std::string &s, double *v) {
    if (s.empty() || s.find_first_not_of("0123456789+-.eE") != std::string::npos) return false;
    char *end;
    *v = strtod(s.c_str(), &end);
    return !*end;
  }

  // The first line with anything on it: a header, or the first point.
  bool heading() {
    const char *const NEED = "The columns must be x,y or frame,x,y or frame,x,y,draw, with commas between them.";
    columns_ = cell_.size();
    double v;
    if (columns_ < 2) { wrong("has only one column. " + std::string(NEED)); return true; }
    if (number(cell_[0], &v) || number(cell_[1], &v)) {
      if (columns_ > 4) { wrong("has " + std::to_string(columns_) + " columns and there is no header row. " + NEED); return true; }
      int first = columns_ > 2;
      f_ = first - 1; x_ = first; y_ = first + 1; d_ = columns_ == 4 ? 3 : -1;
      return false;
    }
    for (size_t i = 0; i < columns_; i++) {
      std::string n = cell_[i];
      for (char &c : n) if (c >= 'A' && c <= 'Z') c += 32;
      int *to = n == "x" ? &x_ : n == "y" ? &y_ : n == "frame" ? &f_ : n == "draw" ? &d_ : nullptr;
      if (!to) continue;
      if (*to >= 0) { wrong("names the column " + n + " twice."); return true; }
      *to = i;
    }
    if (x_ < 0 || y_ < 0) wrong("is a header row without both x and y. " + std::string(NEED));
    return true;
  }

  void end_line() {
    take_line();
    line_.clear();
    number_++;
  }

  void take_line() {
    size_t a = line_.find_first_not_of(" \t,");
    if (a == std::string::npos || line_[line_.find_first_not_of(" \t")] == '#') return;
    split();
    if (!columns_ && heading()) return;
    if (cell_.size() != columns_)
      return wrong("has " + std::to_string(cell_.size()) + (cell_.size() == 1 ? " column" : " columns") + ", not " + std::to_string(columns_) + " like the first line.");
    double v[2];
    for (int k = 0; k < 2; k++) {
      const std::string &s = cell_[k ? y_ : x_], name = k ? "y" : "x";
      if (s.empty()) return wrong("has no " + name + ".");
      if (!number(s, &v[k])) return wrong("has " + shown(s) + " for " + name + ", which isn't a number.");
      if (!(fabs(v[k]) <= 1e30)) return wrong("has " + shown(s) + " for " + name + ", which is too large.");
    }
    bool draw = true;
    if (d_ >= 0) {
      std::string w = cell_[d_];
      for (char &c : w) if (c >= 'A' && c <= 'Z') c += 32;
      draw = w == "1" || w == "1.0" || w == "true" || w == "yes";
      if (!draw && w != "0" && w != "0.0" && w != "false" && w != "no") return wrong("has " + shown(cell_[d_]) + " for draw, which must be 0 or 1.");
    }
    bool fresh = !rows_ || (f_ >= 0 && cell_[f_] != frame_);
    if (fresh && f_ >= 0) frame_ = cell_[f_];
    rows_++;
    std::string w = sink_.point(v[0], v[1], draw, fresh);
    if (!w.empty()) wrong(w);
  }
};
