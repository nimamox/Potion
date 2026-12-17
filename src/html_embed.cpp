#include "potion/html_embed.hpp"
#include "potion/reading_positions.hpp"
#include <algorithm>
#include <cctype>
#include <unordered_set>
#include <vector>

namespace potion {
namespace {
struct ScriptToken {
  std::size_t start, end;
  std::string text;
};

// A small lexer, not a JavaScript evaluator. Unknown/unterminated literals leave
// the script untouched. In particular, never rewrite examples inside strings,
// comments or regular expressions.
bool script_tokens(const std::string &script, std::vector<ScriptToken> &tokens) {
  bool regex_allowed = true;
  std::vector<bool> control_parentheses;
  for (std::size_t i = 0; i < script.size();) {
    const unsigned char c = script[i];
    if (std::isspace(c)) { ++i; continue; }
    const std::size_t start = i;
    if (c == '/' && i + 1 < script.size() && script[i + 1] == '/') {
      i = script.find('\n', i + 2);
      if (i == std::string::npos) break;
      continue;
    }
    if (c == '/' && i + 1 < script.size() && script[i + 1] == '*') {
      i = script.find("*/", i + 2);
      if (i == std::string::npos) return false;
      i += 2; continue;
    }
    if (c == '`') return false; // Newer syntax is outside this ES5 adaptation.
    if (c == '\'' || c == '"') {
      const char quote = script[i++];
      bool closed = false;
      while (i < script.size()) {
        const char next = script[i++];
        if (next == '\\') { if (i < script.size()) ++i; }
        else if (next == quote) { closed = true; break; }
        else if (next == '\n' || next == '\r') return false;
      }
      if (!closed) return false;
      regex_allowed = false;
    } else if (c == '/' && regex_allowed) {
      ++i;
      bool closed = false, character_class = false;
      while (i < script.size()) {
        const char next = script[i++];
        if (next == '\\') { if (i < script.size()) ++i; }
        else if (next == '[') character_class = true;
        else if (next == ']') character_class = false;
        else if (next == '/' && !character_class) { closed = true; break; }
        else if (next == '\n' || next == '\r') return false;
      }
      if (!closed) return false;
      while (i < script.size() && std::isalpha(static_cast<unsigned char>(script[i]))) ++i;
      regex_allowed = false;
    } else if (std::isalnum(c) || c == '_' || c == '$') {
      ++i;
      while (i < script.size()) {
        const unsigned char next = script[i];
        if (!std::isalnum(next) && next != '_' && next != '$') break;
        ++i;
      }
      const std::string word = script.substr(start, i - start);
      regex_allowed = word == "return" || word == "throw" || word == "case" ||
          word == "delete" || word == "void" || word == "typeof" || word == "new" ||
          word == "in" || word == "instanceof" || word == "else" || word == "do";
    } else {
      ++i;
      const std::string previous = tokens.empty() ? "" : tokens.back().text;
      if (c == '(') {
        control_parentheses.push_back(previous == "if" || previous == "while" ||
            previous == "for" || previous == "with" || previous == "switch" || previous == "catch");
        regex_allowed = true;
      } else if (c == ')') {
        regex_allowed = !control_parentheses.empty() && control_parentheses.back();
        if (!control_parentheses.empty()) control_parentheses.pop_back();
      } else if (c == '.' || c == ']') regex_allowed = false;
      else {
        if (i < script.size() && ((script[i] == '=' &&
            std::string("=<>!+-*/%&|^").find(c) != std::string::npos) ||
            (script[i] == c && std::string("+-&|<>").find(c) != std::string::npos))) {
          ++i;
          if (i < script.size() && script[i] == '=' && (c == '=' || c == '!')) ++i;
        }
        if (script.substr(start, i - start) != "++" && script.substr(start, i - start) != "--")
          regex_allowed = true;
      }
    }
    tokens.push_back({start, i, script.substr(start, i - start)});
  }
  return true;
}

std::string canvas_script(const std::string &script) {
  std::vector<ScriptToken> tokens;
  if (!script_tokens(script, tokens)) return script;
  std::unordered_set<std::string> canvases;
  const auto identifier = [](const std::string &s) {
    return !s.empty() && (std::isalpha(static_cast<unsigned char>(s[0])) || s[0] == '_' || s[0] == '$');
  };
  for (std::size_t i = 0; i + 5 < tokens.size(); ++i)
    if (identifier(tokens[i].text) && (!i || tokens[i - 1].text != ".") &&
        tokens[i + 1].text == "." && tokens[i + 2].text == "getContext" &&
        tokens[i + 3].text == "(" &&
        (tokens[i + 4].text == "'2d'" || tokens[i + 4].text == "\"2d\"") &&
        tokens[i + 5].text == ")") canvases.insert(tokens[i].text);
  std::string result;
  std::size_t copied = 0;
  for (std::size_t i = 0; i + 7 < tokens.size(); ++i) {
    if (!canvases.count(tokens[i].text) || (i && tokens[i - 1].text == ".") ||
        tokens[i + 1].text != "." ||
        (tokens[i + 2].text != "width" && tokens[i + 2].text != "height") ||
        tokens[i + 3].text != "=" || tokens[i + 4].text != "Math" ||
        tokens[i + 5].text != "." || tokens[i + 6].text != "round" || tokens[i + 7].text != "(") continue;
    std::size_t end = i + 8;
    unsigned depth = 1;
    for (; end < tokens.size(); ++end) {
      if (tokens[end].text == "(") ++depth;
      else if (tokens[end].text == ")" && !--depth) break;
    }
    if (end == tokens.size()) continue;
    if (end + 1 < tokens.size() && tokens[end + 1].text != ";" &&
        tokens[end + 1].text != "," && tokens[end + 1].text != ")" &&
        tokens[end + 1].text != "]" && tokens[end + 1].text != "}") continue;
    result += script.substr(copied, tokens[i].start - copied);
    result += "__potionCanvasSize(" + tokens[i].text + ",\"" + tokens[i + 2].text + "\",";
    result += script.substr(tokens[i + 4].start, tokens[end].end - tokens[i + 4].start) + ")";
    copied = tokens[end].end;
    i = end;
  }
  return result.empty() ? script : result + script.substr(copied);
}

std::string canvas_html(const std::string &html) {
  std::string lower = html, result;
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  std::size_t copied = 0, at = 0;
  while ((at = lower.find("<script", at)) != std::string::npos) {
    const auto after_name = at + 7;
    if (after_name < lower.size() && lower[after_name] != '>' &&
        !std::isspace(static_cast<unsigned char>(lower[after_name]))) { at = after_name; continue; }
    std::size_t open = after_name;
    char quote = 0;
    for (; open < lower.size(); ++open) {
      if (quote) { if (lower[open] == quote) quote = 0; }
      else if (lower[open] == '\'' || lower[open] == '"') quote = lower[open];
      else if (lower[open] == '>') break;
    }
    if (open == lower.size()) break;
    const auto close = lower.find("</script", open);
    if (open == std::string::npos || close == std::string::npos) break;
    bool javascript = true;
    for (std::size_t p = after_name; p < open;) {
      while (p < open && std::isspace(static_cast<unsigned char>(lower[p]))) ++p;
      const auto name_start = p;
      while (p < open && !std::isspace(static_cast<unsigned char>(lower[p])) && lower[p] != '=') ++p;
      const std::string name = lower.substr(name_start, p - name_start);
      while (p < open && std::isspace(static_cast<unsigned char>(lower[p]))) ++p;
      std::string value;
      if (p < open && lower[p] == '=') {
        ++p;
        while (p < open && std::isspace(static_cast<unsigned char>(lower[p]))) ++p;
        if (p < open && (lower[p] == '\'' || lower[p] == '"')) {
          const char delimiter = lower[p++];
          const auto start = p;
          while (p < open && lower[p] != delimiter) ++p;
          value = lower.substr(start, p - start);
          if (p < open) ++p;
        } else {
          const auto start = p;
          while (p < open && !std::isspace(static_cast<unsigned char>(lower[p]))) ++p;
          value = lower.substr(start, p - start);
        }
      }
      if (name == "type") javascript = value.empty() || value == "text/javascript" ||
          value == "application/javascript" || value == "text/ecmascript" || value == "application/ecmascript";
    }
    result += html.substr(copied, open + 1 - copied);
    const std::string body = html.substr(open + 1, close - open - 1);
    result += javascript ? canvas_script(body) : body;
    copied = close;
    at = close + 8;
  }
  return result + html.substr(copied);
}

std::string normalized_id(const std::string &id) {
  PageUuid uuid;
  if (!parse_page_uuid(id, uuid)) return {};
  std::string result;
  for (const unsigned char c : id)
    if (c != '-') result += static_cast<char>(std::tolower(c));
  return result;
}
bool html_filename(std::string name) {
  std::transform(name.begin(), name.end(), name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return (name.size() > 5 && name.compare(name.size() - 5, 5, ".html") == 0) ||
         (name.size() > 4 && name.compare(name.size() - 4, 4, ".htm") == 0);
}
const char *policy() {
  return "default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; "
         "img-src data:; connect-src 'none'; object-src 'none'; frame-src 'none'; "
         "form-action 'none'; base-uri 'none'";
}
}
bool notion_html_file_url(const std::string &url) {
  if (url.compare(0, 8, "https://") != 0 ||
      url.find_first_of("\\\r\n\t") != std::string::npos) return false;
  const auto slash = url.find('/', 8);
  if (slash == std::string::npos) return false;
  const std::string host = url.substr(8, slash - 8);
  const bool hosted = host == "file.notion.so" ||
      host == "secure.notion-static.com" ||
      host == "prod-files-secure.s3.us-west-2.amazonaws.com" ||
      (host == "s3.us-west-2.amazonaws.com" &&
       url.compare(slash, 26, "/secure.notion-static.com/") == 0);
  const auto end = url.find_first_of("?#", slash);
  return hosted && html_filename(url.substr(slash, end - slash));
}
std::string html_embed_block_id(const std::string &source) {
  const std::string prefix = "notion-file-block://";
  if (source.compare(0, prefix.size(), prefix) == 0) {
    const auto slash = source.find('/', prefix.size());
    const auto name = source.find("name=", slash);
    if (slash == std::string::npos || name == std::string::npos) return {};
    const auto end = source.find_first_of("&#", name);
    if (!html_filename(source.substr(name + 5, end - name - 5))) return {};
    return normalized_id(source.substr(prefix.size(), slash - prefix.size()));
  }
  if (!notion_html_file_url(source)) return {};
  const std::string marker = "#notion_record=block.";
  const auto at = source.find(marker);
  if (at == std::string::npos) return {};
  const auto start = at + marker.size(), end = source.find('.', start);
  return normalized_id(source.substr(start, end - start));
}
std::string html_embed_response_headers() {
  // Both modern and legacy WebKit CSP headers: Mesquite predates CSP2.
  return std::string("\r\nContent-Security-Policy: ") + policy() +
      "; sandbox allow-scripts\r\nX-WebKit-CSP: " + policy() +
      "\r\nX-Content-Type-Options: nosniff\r\nReferrer-Policy: no-referrer";
}
std::string html_embed_document(const std::string &html, const std::string &block_id) {
  const std::string id = normalized_id(block_id);
  if (id.empty()) return {};
  // Only measured DOM/Canvas/SVG compatibility shims are injected, with no bridge to
  // Potion: uploaded scripts remain inside the opaque iframe, which scrolls
  // independently of the reader. Keep this bootstrap ES5 for old Mesquite.
  return "<!doctype html><meta charset=\"utf-8\"><script>" +
      std::string(R"JS((function(){"use strict";
// Missing DOM/Canvas methods on old Mesquite must not abort uploaded ES5 scripts.
var list=document.querySelectorAll('*'), listProto=Object.getPrototypeOf(list);
if(listProto&&!listProto.forEach)listProto.forEach=Array.prototype.forEach;
var tokenList=document.createElement('div').classList;
if(tokenList){tokenList.toggle('potion-probe',false);
if(tokenList.contains('potion-probe')){var tokenProto=Object.getPrototypeOf(tokenList),toggle=tokenProto.toggle;
tokenProto.toggle=function(token,force){if(arguments.length>1){if(force)this.add(token);else this.remove(token);return !!force;}return toggle.call(this,token);};}}
var context=document.createElement('canvas').getContext('2d');
// Repeated same-size native resets corrupt old WebKit/Cairo Canvas paths.
// DOM dimension accessors cannot be overridden on Mesquite. The narrow script
// adaptation below routes common Math.round sizing assignments here instead.
window.__potionCanvasSize=function(canvas,name,value){canvas[name]=value;return value;};
if(context&&!context.setLineDash){
var canvasProto=Object.getPrototypeOf(context),save=canvasProto.save,restore=canvasProto.restore,clear=canvasProto.clearRect,begin=canvasProto.beginPath;
canvasProto.save=function(){var r=this._potionCanvasReset;save.call(this);if(r)r.depth++;};
canvasProto.restore=function(){var r=this._potionCanvasReset;if(!r||r.depth>0){restore.call(this);if(r)r.depth--;}};
window.__potionCanvasSize=function(canvas,name,value){
if(!canvas||canvas.tagName!=='CANVAS'||typeof canvas.getContext!=='function'){canvas[name]=value;return value;}
var r=canvas._potionCanvasReset,c,same=r&&typeof value==='number'&&isFinite(value)&&value>0&&Math.floor(value)===value&&canvas[name]===value;
// A native resize also clears origin taint. Preserve that behavior by using
// the native setter if the bitmap cannot be read (or has zero dimensions).
if(same){try{r.context.getImageData(0,0,1,1);}catch(error){same=false;}}
if(same){c=r.context;while(r.depth>0){restore.call(c);r.depth--;}restore.call(c);save.call(c);clear.call(c,0,0,canvas.width,canvas.height);begin.call(c);}
else{canvas[name]=value;c=canvas.getContext('2d');if(c){r=canvas._potionCanvasReset||{context:c,depth:0};r.context=c;r.depth=0;canvas._potionCanvasReset=r;c._potionCanvasReset=r;save.call(c);}}
return value;};
}
if(context&&!context.setLineDash){Object.getPrototypeOf(context).setLineDash=function(dash){
if('webkitLineDash' in this)this.webkitLineDash=dash;else if('mozDash' in this)this.mozDash=dash;};}
document.addEventListener('change',function(event){var input=event.target;
if(input&&input.tagName==='INPUT'&&input.getAttribute('type')==='range'){
var changed=document.createEvent('Event');changed.initEvent('input',true,false);input.dispatchEvent(changed);}},false);
function fit(){var all=document.querySelectorAll('svg[viewBox]'),i,s,v,w;
for(i=0;i<all.length;i++){s=all[i];if(!s.getAttribute('height')){v=s.getAttribute('viewBox').split(/[ ,]+/);w=s.clientWidth||(s.parentNode&&s.parentNode.clientWidth);if(v.length===4&&w>0&&Number(v[2])>0)s.style.height=Math.round(w*Number(v[3])/Number(v[2]))+'px';}}}
window.addEventListener('load',fit,false);window.addEventListener('resize',fit,false);
}());</script>)JS") + canvas_html(html);
}
}
