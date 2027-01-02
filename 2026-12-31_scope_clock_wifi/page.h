// The web pages, as plain text building, so sim/ can test them on the Mac.
// They never show the saved password or the saved network's name.
#pragma once
#include <string>
#include <vector>
#include "brain.h"
#include "zones.h"

inline std::string html_escape(const std::string &s) {
  std::string o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else if (c == '\'') o += "&#39;";
    else if ((unsigned char)c < 32) o += ' ';
    else o += c;
  }
  return o;
}

// Null if the details can be used, else what is wrong with them.
inline const char *wifi_problem(const std::string &name, const std::string &pass) {
  if (name.empty()) return "Pick a network or type its name.";
  if (name.size() > 32) return "A network name has at most 32 characters.";
  if (!pass.empty() && (pass.size() < 8 || pass.size() > 63)) return "A Wi-Fi password has 8 to 63 characters. Leave it empty for an open network.";
  if (name.find('\0') != std::string::npos || pass.find('\0') != std::string::npos) return "That name or password can't be used.";
  return nullptr;
}

inline std::string page(const std::string &body) {
  return "<!doctype html><html lang=en><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
         "<title>Scope clock</title><style>body{font-family:sans-serif;max-width:22em;margin:1em auto;padding:0 1em}"
         "input,select,button{font-size:1.2em;padding:.5em;margin:.3em 0 1em;width:100%;box-sizing:border-box}"
         ".bad{background:#fdd;padding:.6em}.on{background:#257de0;color:#fff}</style></head><body><h2>Scope clock</h2>" + body + "</body></html>";
}

// The list of zones, and the script that asks the phone for its own. If the clock doesn't
// know the phone's zone, the page says so and nothing is picked.
inline std::string zone_field(const char *current) {
  std::string s = "<label>Time zone<select name=zone id=zone required><option value=''>Pick your time zone...</option><optgroup label='United States'>";
  for (const char *n : ZONES_FIRST) s += std::string("<option>") + n;
  s += "</optgroup><optgroup label='All'>";
  for (const ZoneName &z : ZONES) if (z.in_list) s += std::string("<option>") + z.name;
  s += "</optgroup></select></label><p id=zmsg></p><script>(function(){var z=document.getElementById('zone'),m=document.getElementById('zmsg'),"
       "saved='" + std::string(current) + "',p='';"
       "function pick(n){z.value=n;if(z.value!==n){var o=document.createElement('option');o.textContent=n;z.appendChild(o);z.value=n;}}"
       "function ask(t){m.className='bad';m.textContent=t;}"
       "try{p=Intl.DateTimeFormat().resolvedOptions().timeZone||'';}catch(e){}"
       "if(saved){pick(saved);return;}"
       "if(!p){ask('Your phone did not report its time zone. Please pick one.');return;}"
       "var x=new XMLHttpRequest();x.open('GET','/zone?name='+encodeURIComponent(p));"
       "x.onload=function(){if(z.value)return;if(x.status==200&&x.responseText=='known'){pick(p);m.textContent='Read from your phone. Change it if it is wrong.';}"
       "else ask('Your phone says its time zone is \"'+p+'\", which this clock does not know. Please pick the one that matches your time.');};"
       "x.onerror=function(){if(!z.value)ask('Could not check your phone\\'s time zone. Please pick one.');};x.send();})();</script>";
  return s;
}

inline bool zone_known(const std::string &name) {
  for (const ZoneName &z : ZONES) if (name == z.name) return true;
  return false;
}

inline std::string setup_page(const std::vector<std::string> &nearby, const char *problem, bool has_saved) {
  std::string s;
  if (problem) s += "<p class=bad>" + html_escape(problem) + "</p>";
  s += "<form method=post action=/save><label>Your Wi-Fi network<select name=pick><option value=''>Pick one...</option>";
  for (const std::string &n : nearby) s += "<option value=\"" + html_escape(n) + "\">" + html_escape(n) + "</option>";
  s += "</select></label><label>Not in the list? Type its name<input name=other maxlength=32 autocapitalize=off autocorrect=off></label>"
       "<label>Password<input name=pass type=password maxlength=63></label>" + zone_field("") + "<button>Save and connect</button></form>";
  if (has_saved)
    s += "<p>A network is already saved. The clock tries it again by itself when nobody is using this page.</p>"
         "<form method=post action=/forget><button>Forget the saved Wi-Fi</button></form>";
  return page(s);
}

// What the page says about the saved drawing. Empty if there is none.
inline std::string with_comma(uint32_t n) {
  std::string s = std::to_string(n);
  return n < 1000 ? s : s.substr(0, s.size() - 3) + "," + s.substr(s.size() - 3);     // up to 999,999
}
inline std::string drawing_text(uint32_t pictures, uint32_t points, float fps) {
  char speed[20];
  snprintf(speed, sizeof speed, "%g", fps);
  return "Saved drawing: " + (pictures == 1 ? "one picture, " : with_comma(pictures) + " pictures at " + speed + " a second, ") + with_comma(points) + " points.";
}

// Sends a CSV file. The page itself turns away a file far too large to try.
const uint32_t MAX_FILE_MB = 16;
inline std::string csv_field(const std::string &drawing) {
  const std::string mb = std::to_string(MAX_FILE_MB);
  return "<form method=post action=/csv enctype=multipart/form-data onsubmit=\"var f=document.getElementById('file').files[0],m=document.getElementById('cmsg');"
         "if(f&&f.size>" + mb + "*1048576){m.className='bad';m.textContent='That file is over " + mb + " MB, which is too large for the clock.';return false;}"
         "m.className='';m.textContent='Sending. A large file can take a minute.';\">"
         "<p><b>Draw from CSV</b><br>" + (drawing.empty() ? "" : html_escape(drawing) + "<br>") +
         "Columns: x,y or frame,x,y or frame,x,y,draw. Up to 150,000 points and 2,000 pictures.</p>"
         "<label>File<input id=file name=file type=file accept='.csv,.txt,text/csv,text/plain' required></label>"
         "<label>Pictures a second, for an animation<input name=fps type=number min=0.1 max=80 step=any value=20 required></label>"
         "<p id=cmsg></p><button>Draw this file</button></form>";
}

// One button for each picture. The one on the scope now is marked.
// With no drawing saved, the CSV button asks for a file instead.
inline std::string pick_field(int pick, bool has_drawing) {
  std::string s = "<form method=post action=/show><p>On the scope:</p>";
  for (int i = 0; i < N_PICKS; i++) {
    const std::string n = PICK_NAMES[i], label = i == VIEW_CSV ? "Draw from CSV" : n;
    s += "<button name=show value=" + n + (i == VIEW_CSV && !has_drawing ? " onclick=\"document.getElementById('file').click();return false\"" : "") +
         (i == pick ? " class=on>" + label + " &#10003;" : ">" + label) + "</button>";
  }
  return s + "</form>";
}

inline std::string status_page(const std::string &status, const char *problem, const char *zone, int pick, const std::string &drawing) {
  return page((problem ? "<p class=bad>" + html_escape(problem) + "</p>" : "") + "<p>" + html_escape(status) + "</p>" + pick_field(pick, !drawing.empty()) + csv_field(drawing) +
              "<form method=post action=/zone>" + zone_field(zone) + "<button>Save time zone</button></form><form method=post action=/forget onsubmit=\"return confirm('Forget the saved Wi-Fi?')\">"
              "<button>Forget the saved Wi-Fi</button></form><p>The clock then opens its own hotspot, CLOCK, to be set up again.</p>");
}
