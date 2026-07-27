#ifndef HAQL_MEMORY_H
#define HAQL_MEMORY_H

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace haql::memory {

// ══════════════════════════════════════════════════════════════════════════
//  JSON writer (zero-dependency, header-only)
// ══════════════════════════════════════════════════════════════════════════
enum class JsonCtx { Object, Array };

class JsonWriter {
public:
  JsonWriter() = default;

  void begin_object() { arr_sep(); out_ << "{"; stack_.push_back(JsonCtx::Object); first_in_ctx_.push_back(true); }
  void end_object()   { stack_.pop_back(); first_in_ctx_.pop_back(); out_ << "}"; }

  void begin_array()  { arr_sep(); out_ << "["; stack_.push_back(JsonCtx::Array); first_in_ctx_.push_back(true); }
  void end_array()    { stack_.pop_back(); first_in_ctx_.pop_back(); out_ << "]"; }

  void key(const std::string& k) {
    sep();
    escape(k); out_ << ":";
    after_key_ = true;
  }

  void value() {}
  void value(const std::string& s) { arr_sep(); escape(s); }
  void value(double v) { arr_sep(); out_ << v; }
  void value(int64_t v) { arr_sep(); out_ << v; }
  void value(bool v) { arr_sep(); out_ << (v ? "true" : "false"); }
  void value_raw(const std::string& raw) { arr_sep(); out_ << raw; }

  template<typename T>
  void array(const std::vector<T>& items) {
    begin_array();
    for (const auto& item : items) {
      if constexpr (std::is_same_v<T, std::string>) {
        value(item);
      } else if constexpr (std::is_integral_v<T>) {
        value(static_cast<int64_t>(item));
      } else {
        value(static_cast<double>(item));
      }
    }
    end_array();
  }

  // Convenience: key-value for object context
  void kv(const std::string& k, const std::string& v) { key(k); value(v); }
  void kv(const std::string& k, double v) { key(k); value(v); }
  void kv(const std::string& k, int64_t v) { key(k); value(v); }
  void kv(const std::string& k, bool v) { key(k); value(v); }

  template<typename T>
  void kv_array(const std::string& k, const std::vector<T>& items) {
    key(k);
    array(items);
  }

  std::string str() const { return out_.str(); }

private:
  void sep() {
    if (first_in_ctx_.empty() || first_in_ctx_.back()) {
      if (!first_in_ctx_.empty()) first_in_ctx_.back() = false;
    } else {
      out_ << ",";
    }
  }

  void arr_sep() {
    if (after_key_) { after_key_ = false; return; }
    if (!first_in_ctx_.empty()) {
      if (first_in_ctx_.back()) { first_in_ctx_.back() = false; }
      else { out_ << ","; }
    }
  }

  void escape(const std::string& s) {
    out_ << "\"";
    for (char c : s) {
      switch (c) {
        case '"':  out_ << "\\\""; break;
        case '\\': out_ << "\\\\"; break;
        case '\n': out_ << "\\n";  break;
        case '\r': out_ << "\\r";  break;
        case '\t': out_ << "\\t";  break;
        default:   out_ << c;
      }
    }
    out_ << "\"";
  }

  std::ostringstream out_;
  std::vector<JsonCtx> stack_;
  std::vector<bool> first_in_ctx_;
  bool after_key_ = false;
};

// ══════════════════════════════════════════════════════════════════════════
//  JSON reader (minimal, zero-dependency)
// ══════════════════════════════════════════════════════════════════════════
class JsonReader {
public:
  explicit JsonReader(const std::string& json) : s_(json), pos_(0) {}

  bool ok() const { return pos_ < s_.size(); }

  void skip_ws() {
    while (pos_ < s_.size() && (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t'))
      pos_++;
  }

  char peek() { skip_ws(); return pos_ < s_.size() ? s_[pos_] : 0; }
  char next() { skip_ws(); return pos_ < s_.size() ? s_[pos_++] : 0; }

  bool expect(char c) {
    skip_ws();
    if (pos_ < s_.size() && s_[pos_] == c) { pos_++; return true; }
    return false;
  }

  bool try_parse_object(std::function<void(const std::string&)> callback) {
    if (!expect('{')) return false;
    bool first = true;
    while (pos_ < s_.size() && peek() != '}') {
      if (!first) { if (!expect(',')) break; }
      first = false;
      auto key = parse_string();
      if (!expect(':')) break;
      callback(key);
    }
    expect('}');
    return true;
  }

  bool try_parse_array(std::function<void()> callback) {
    if (!expect('[')) return false;
    bool first = true;
    while (pos_ < s_.size() && peek() != ']') {
      if (!first) { if (!expect(',')) break; }
      first = false;
      callback();
    }
    expect(']');
    return true;
  }

  std::string parse_string() {
    skip_ws();
    if (pos_ >= s_.size() || s_[pos_] != '"') return "";
    pos_++; // skip opening quote
    std::string result;
    while (pos_ < s_.size() && s_[pos_] != '"') {
      if (s_[pos_] == '\\') {
        pos_++;
        if (pos_ >= s_.size()) break;
        switch (s_[pos_]) {
          case '"': result += '"'; break;
          case '\\': result += '\\'; break;
          case 'n': result += '\n'; break;
          case 'r': result += '\r'; break;
          case 't': result += '\t'; break;
          default: result += s_[pos_]; break;
        }
      } else {
        result += s_[pos_];
      }
      pos_++;
    }
    if (pos_ < s_.size()) pos_++; // skip closing quote
    return result;
  }

  std::string parse_value() {
    skip_ws();
    if (pos_ >= s_.size()) return "";
    char c = s_[pos_];
    if (c == '"') return parse_string();
    if (c == '{' || c == '[') {
      // Return raw JSON for objects/arrays
      char closing = (c == '{') ? '}' : ']';
      int depth = 1;
      size_t start = pos_;
      pos_++;
      while (pos_ < s_.size() && depth > 0) {
        if (s_[pos_] == '"') { pos_++; while (pos_ < s_.size() && (s_[pos_] != '"' || s_[pos_-1] == '\\')) pos_++; }
        else if (s_[pos_] == c) depth++;
        else if (s_[pos_] == closing) depth--;
        pos_++;
      }
      return s_.substr(start, pos_ - start);
    }
    // Number, true, false, null
    size_t start = pos_;
    while (pos_ < s_.size() && s_[pos_] != ',' && s_[pos_] != '}' && s_[pos_] != ']' && s_[pos_] != ' ' && s_[pos_] != '\n' && s_[pos_] != '\r' && s_[pos_] != '\t')
      pos_++;
    return s_.substr(start, pos_ - start);
  }

  double parse_number() {
    auto v = parse_value();
    return std::stod(v);
  }

private:
  const std::string& s_;
  size_t pos_;
};

// ══════════════════════════════════════════════════════════════════════════
//  Data model
// ══════════════════════════════════════════════════════════════════════════
struct Artifact {
  std::string path;
  std::string kind;
  std::string description;
  std::vector<std::string> tags;

  std::string to_json() const;
  static Artifact from_json(JsonReader& jr);
};

struct Entity {
  std::string eid;
  std::string kind;
  std::string name;
  std::map<std::string, std::string> properties;
  std::vector<std::string> tags;
  std::vector<Artifact> artifacts;

  Artifact& add_artifact(const std::string& path, const std::string& kind = "",
                        const std::string& description = "",
                        const std::vector<std::string>& tags = {});

  std::string to_json() const;
  static Entity from_json(JsonReader& jr);
};

struct Relation {
  std::string source_id;
  std::string target_id;
  std::string kind;
  std::map<std::string, std::string> properties;

  std::string to_json() const;
  static Relation from_json(JsonReader& jr);
};

struct Event {
  std::string action;
  std::vector<std::string> entity_ids;
  std::map<std::string, std::string> payload;
  std::string timestamp;

  std::string to_json() const;
  static Event from_json(JsonReader& jr);
};

struct Project {
  std::string pid;
  std::string name;
  std::string domain;
  std::string created_at;
  std::map<std::string, Entity> entities;
  std::vector<Relation> relations;
  std::vector<Event> events;

  Entity& entity(const std::string& eid, const std::string& kind = "",
                 const std::string& name = "");
  Relation& relate(const std::string& source_id, const std::string& target_id,
                   const std::string& kind = "related");
  Event& log(const std::string& action,
             const std::vector<std::string>& entity_ids = {},
             const std::map<std::string, std::string>& payload = {});
  std::vector<Entity*> get_related(const std::string& eid,
                                    const std::string& kind = "");
  std::string to_json() const;
  static Project from_json(JsonReader& jr);
};

class Memory {
public:
  explicit Memory(const std::string& file_path = "");

  Project& project(const std::string& pid, const std::string& name = "",
                   const std::string& domain = "generic");
  bool delete_project(const std::string& pid);
  std::vector<std::pair<std::string, Entity*>> search_entities(
      const std::string& query, const std::string& kind = "");
  bool save();
  bool load();
  std::string path() const { return path_; }

private:
  std::string path_;
  std::map<std::string, Project> projects_;
  mutable std::mutex mtx_;
  bool dirty_ = false;
};

// ══════════════════════════════════════════════════════════════════════════
//  Inline implementations
// ══════════════════════════════════════════════════════════════════════════
inline std::string now_iso() {
  auto t = std::time(nullptr);
  char buf[64];
  std::strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&t));
  return buf;
}

// ── Artifact ──
inline std::string Artifact::to_json() const {
  JsonWriter jw;
  jw.begin_object();
  jw.kv("path", path);
  jw.kv("kind", kind);
  jw.kv("description", description);
  jw.kv_array("tags", tags);
  jw.end_object();
  return jw.str();
}

inline Artifact Artifact::from_json(JsonReader& jr) {
  Artifact a;
  jr.try_parse_object([&](const std::string& key) {
    if (key == "path") a.path = jr.parse_string();
    else if (key == "kind") a.kind = jr.parse_string();
    else if (key == "description") a.description = jr.parse_string();
    else if (key == "tags") {
      jr.try_parse_array([&]() { a.tags.push_back(jr.parse_string()); });
    } else jr.parse_value();
  });
  return a;
}

// ── Entity ──
inline Artifact& Entity::add_artifact(const std::string& path,
                                       const std::string& kind,
                                       const std::string& description,
                                       const std::vector<std::string>& tags) {
  Artifact a;
  a.path = path;
  a.kind = kind;
  a.description = description;
  a.tags = tags;
  artifacts.push_back(std::move(a));
  return artifacts.back();
}

inline std::string Entity::to_json() const {
  JsonWriter jw;
  jw.begin_object();
  jw.kv("eid", eid);
  jw.kv("kind", kind);
  jw.kv("name", name);
  jw.kv_array("tags", tags);
  // Properties as JSON object
  jw.key("properties");
  jw.begin_object();
  for (auto& [k, v] : properties) jw.kv(k, v);
  jw.end_object();
  // Artifacts
  jw.key("artifacts");
  jw.begin_array();
  for (auto& a : artifacts) jw.value_raw( a.to_json());
  jw.end_array();
  jw.end_object();
  return jw.str();
}

inline Entity Entity::from_json(JsonReader& jr) {
  Entity e;
  jr.try_parse_object([&](const std::string& key) {
    if (key == "eid") e.eid = jr.parse_string();
    else if (key == "kind") e.kind = jr.parse_string();
    else if (key == "name") e.name = jr.parse_string();
    else if (key == "tags") {
      jr.try_parse_array([&]() { e.tags.push_back(jr.parse_string()); });
    } else if (key == "properties") {
      jr.try_parse_object([&](const std::string& pk) {
        e.properties[pk] = jr.parse_string();
      });
    } else if (key == "artifacts") {
      jr.try_parse_array([&]() {
        auto raw = jr.parse_value();
        JsonReader art_jr(raw);
        e.artifacts.push_back(Artifact::from_json(art_jr));
      });
    } else jr.parse_value();
  });
  return e;
}

// ── Relation ──
inline std::string Relation::to_json() const {
  JsonWriter jw;
  jw.begin_object();
  jw.kv("source_id", source_id);
  jw.kv("target_id", target_id);
  jw.kv("kind", kind);
  jw.key("properties");
  jw.begin_object();
  for (auto& [k, v] : properties) jw.kv(k, v);
  jw.end_object();
  jw.end_object();
  return jw.str();
}

inline Relation Relation::from_json(JsonReader& jr) {
  Relation r;
  jr.try_parse_object([&](const std::string& key) {
    if (key == "source_id") r.source_id = jr.parse_string();
    else if (key == "target_id") r.target_id = jr.parse_string();
    else if (key == "kind") r.kind = jr.parse_string();
    else if (key == "properties") {
      jr.try_parse_object([&](const std::string& pk) {
        r.properties[pk] = jr.parse_string();
      });
    } else jr.parse_value();
  });
  return r;
}

// ── Event ──
inline std::string Event::to_json() const {
  JsonWriter jw;
  jw.begin_object();
  jw.kv("action", action);
  jw.kv_array("entity_ids", entity_ids);
  jw.key("payload");
  jw.begin_object();
  for (auto& [k, v] : payload) jw.kv(k, v);
  jw.end_object();
  jw.kv("timestamp", timestamp);
  jw.end_object();
  return jw.str();
}

inline Event Event::from_json(JsonReader& jr) {
  Event e;
  jr.try_parse_object([&](const std::string& key) {
    if (key == "action") e.action = jr.parse_string();
    else if (key == "entity_ids") {
      jr.try_parse_array([&]() { e.entity_ids.push_back(jr.parse_string()); });
    } else if (key == "payload") {
      jr.try_parse_object([&](const std::string& pk) {
        e.payload[pk] = jr.parse_string();
      });
    } else if (key == "timestamp") e.timestamp = jr.parse_string();
    else jr.parse_value();
  });
  return e;
}

// ── Project ──
inline Entity& Project::entity(const std::string& eid, const std::string& kind,
                                const std::string& name) {
  auto it = entities.find(eid);
  if (it != entities.end()) return it->second;
  Entity e;
  e.eid = eid;
  e.kind = kind;
  e.name = name.empty() ? eid : name;
  auto [it2, _] = entities.emplace(eid, std::move(e));
  return it2->second;
}

inline Relation& Project::relate(const std::string& source_id,
                                  const std::string& target_id,
                                  const std::string& kind) {
  Relation r;
  r.source_id = source_id;
  r.target_id = target_id;
  r.kind = kind;
  relations.push_back(std::move(r));
  return relations.back();
}

inline Event& Project::log(const std::string& action,
                            const std::vector<std::string>& entity_ids,
                            const std::map<std::string, std::string>& payload) {
  Event e;
  e.action = action;
  e.entity_ids = entity_ids;
  e.payload = payload;
  e.timestamp = now_iso();
  events.push_back(std::move(e));
  return events.back();
}

inline std::vector<Entity*> Project::get_related(const std::string& eid,
                                                   const std::string& kind) {
  std::vector<Entity*> result;
  for (auto& r : relations) {
    if (r.source_id == eid || r.target_id == eid) {
      if (!kind.empty() && r.kind != kind) continue;
      auto target = (r.source_id == eid) ? r.target_id : r.source_id;
      auto it = entities.find(target);
      if (it != entities.end()) result.push_back(&it->second);
    }
  }
  return result;
}

inline std::string Project::to_json() const {
  JsonWriter jw;
  jw.begin_object();
  jw.kv("pid", pid);
  jw.kv("name", name);
  jw.kv("domain", domain);
  jw.kv("created_at", created_at);

  jw.key("entities");
  jw.begin_object();
  for (auto& [k, v] : entities) { jw.key(k); jw.value_raw(v.to_json()); }
  jw.end_object();

  jw.key("relations");
  jw.begin_array();
  for (auto& r : relations) jw.value_raw( r.to_json());
  jw.end_array();

  jw.key("events");
  jw.begin_array();
  for (auto& e : events) jw.value_raw( e.to_json());
  jw.end_array();

  jw.end_object();
  return jw.str();
}

inline Project Project::from_json(JsonReader& jr) {
  Project p;
  jr.try_parse_object([&](const std::string& key) {
    if (key == "pid") p.pid = jr.parse_string();
    else if (key == "name") p.name = jr.parse_string();
    else if (key == "domain") p.domain = jr.parse_string();
    else if (key == "created_at") p.created_at = jr.parse_string();
    else if (key == "entities") {
      jr.try_parse_object([&](const std::string& ek) {
        auto raw = jr.parse_value();
        JsonReader ent_jr(raw);
        auto e = Entity::from_json(ent_jr);
        p.entities[ek] = std::move(e);
      });
    } else if (key == "relations") {
      jr.try_parse_array([&]() {
        auto raw = jr.parse_value();
        JsonReader rel_jr(raw);
        p.relations.push_back(Relation::from_json(rel_jr));
      });
    } else if (key == "events") {
      jr.try_parse_array([&]() {
        auto raw = jr.parse_value();
        JsonReader ev_jr(raw);
        p.events.push_back(Event::from_json(ev_jr));
      });
    } else jr.parse_value();
  });
  return p;
}

// ── Memory ──
inline Memory::Memory(const std::string& file_path) {
  path_ = file_path.empty()
      ? (std::getenv("HAQL_MEMORY")
             ? std::string(std::getenv("HAQL_MEMORY"))
             : std::string(std::getenv("HOME")
                               ? (std::string(std::getenv("HOME")) + "/.haql/memory.json")
                               : "./memory.json"))
      : file_path;
  load();
}

inline Project& Memory::project(const std::string& pid, const std::string& name,
                                 const std::string& domain) {
  std::lock_guard<std::mutex> lock(mtx_);
  auto it = projects_.find(pid);
  if (it != projects_.end()) return it->second;
  Project p;
  p.pid = pid;
  p.name = name.empty() ? pid : name;
  p.domain = domain;
  p.created_at = now_iso();
  auto [it2, _] = projects_.emplace(pid, std::move(p));
  dirty_ = true;
  return it2->second;
}

inline bool Memory::delete_project(const std::string& pid) {
  std::lock_guard<std::mutex> lock(mtx_);
  return projects_.erase(pid) > 0;
}

inline std::vector<std::pair<std::string, Entity*>>
Memory::search_entities(const std::string& query, const std::string& kind) {
  std::lock_guard<std::mutex> lock(mtx_);
  std::vector<std::pair<std::string, Entity*>> results;
  std::string q;
  for (char c : query) q += std::tolower(c);
  for (auto& [pid, proj] : projects_) {
    for (auto& [eid, ent] : proj.entities) {
      if (!kind.empty() && ent.kind != kind) continue;
      auto match = [&](const std::string& s) -> bool {
        auto it = std::search(s.begin(), s.end(), q.begin(), q.end(),
                               [](char a, char b) { return std::tolower(a) == b; });
        return it != s.end();
      };
      if (match(ent.eid) || match(ent.name)) {
        results.emplace_back(pid, &ent);
      }
    }
  }
  return results;
}

inline bool Memory::save() {
  std::lock_guard<std::mutex> lock(mtx_);
  JsonWriter jw;
  jw.begin_object();
  jw.kv("version", std::string("0.1.0"));
  jw.key("projects");
  jw.begin_object();
  for (auto& [pid, proj] : projects_) { jw.key(pid); jw.value_raw(proj.to_json()); }
  jw.end_object();
  jw.end_object();
  auto json = jw.str();

  // Atomically write to temp then rename
  auto tmp = path_ + ".tmp";
  std::ofstream ofs(tmp);
  if (!ofs) return false;
  ofs << json;
  ofs.close();
  return std::rename(tmp.c_str(), path_.c_str()) == 0;
}

inline bool Memory::load() {
  std::lock_guard<std::mutex> lock(mtx_);
  projects_.clear();
  std::ifstream ifs(path_);
  if (!ifs) return false;
  std::string content((std::istreambuf_iterator<char>(ifs)),
                       std::istreambuf_iterator<char>());
  if (content.empty()) return false;
  JsonReader jr(content);
  jr.try_parse_object([&](const std::string& key) {
    if (key == "projects") {
      jr.try_parse_object([&](const std::string& pid) {
        auto raw = jr.parse_value();
        JsonReader proj_jr(raw);
        auto p = Project::from_json(proj_jr);
        projects_[pid] = std::move(p);
      });
    } else jr.parse_value();
  });
  return true;
}

} // namespace haql::memory
#endif // HAQL_MEMORY_H