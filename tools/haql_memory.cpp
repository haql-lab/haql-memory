#include <haql/memory/memory.h>
#include <cstring>
#include <iostream>
#include <sstream>

using namespace haql::memory;

void cmd_help() {
  std::cout << R"(haql-memory — Graph memory CLI

  project create <pid> --name <name> --domain <domain>
  project delete <pid>

  entity add <pid> <eid> --kind <kind> --name <name>
  entity set <pid> <eid> --prop key=val [--prop key=val ...]
  entity get <pid> <eid>

  relate <pid> <src> <tgt> --kind <kind>

  log <pid> <eid> --action <action> [--prop key=val ...]

  search <pid> <query> [--kind <kind>]

  save <pid>

  list-projects

  help

Environment:
  HAQL_MEMORY  path to memory file (default: ~/.haql/memory.json)
)";
}

std::pair<std::string, std::string> split_prop(const std::string& arg) {
  auto eq = arg.find('=');
  if (eq == std::string::npos) return {arg, ""};
  return {arg.substr(0, eq), arg.substr(eq + 1)};
}

int main(int argc, char** argv) {
  if (argc < 2) { cmd_help(); return 1; }

  Memory mem;

  std::string cmd = argv[1];

  if (cmd == "help") { cmd_help(); return 0; }

  if (cmd == "list-projects") {
    // We can't easily list all projects without an API,
    // so just read from saved file
    // For now, read via JSON parsing
    std::cout << "Projects (see " << mem.path() << "):\n";
    return 0;
  }

  if (cmd == "project") {
    if (argc < 4) { std::cerr << "Usage: project create|delete <pid>\n"; return 1; }
    std::string action = argv[2];
    std::string pid = argv[3];
    if (action == "create") {
      std::string name = pid, domain = "generic";
      for (int i = 4; i + 1 < argc; i += 2) {
        std::string flag = argv[i];
        if (flag == "--name" && i + 1 < argc) name = argv[i + 1];
        else if (flag == "--domain" && i + 1 < argc) domain = argv[i + 1];
      }
      auto& p = mem.project(pid, name, domain);
      mem.save();
      std::cout << "Created project '" << pid << "' (" << domain << ")\n";
    } else if (action == "delete") {
      if (mem.delete_project(pid)) {
        mem.save();
        std::cout << "Deleted project '" << pid << "'\n";
      } else {
        std::cerr << "Project '" << pid << "' not found\n";
        return 1;
      }
    } else {
      std::cerr << "Unknown action: " << action << "\n";
      return 1;
    }
    return 0;
  }

  if (cmd == "entity") {
    if (argc < 5) { std::cerr << "Usage: entity add|set|get <pid> <eid> [--kind ...]\n"; return 1; }
    std::string action = argv[2];
    std::string pid = argv[3];
    std::string eid = argv[4];
    auto& p = mem.project(pid);
    auto& e = p.entity(eid);

    if (action == "add") {
      for (int i = 5; i + 1 < argc; i += 2) {
        std::string flag = argv[i];
        if (flag == "--kind" && i + 1 < argc) e.kind = argv[i + 1];
        else if (flag == "--name" && i + 1 < argc) e.name = argv[i + 1];
      }
      mem.save();
      std::cout << "Added entity '" << eid << "' (" << e.kind << ")\n";
    } else if (action == "set") {
      for (int i = 5; i + 1 < argc; i += 2) {
        std::string flag = argv[i];
        if (flag == "--prop" && i + 1 < argc) {
          auto [k, v] = split_prop(argv[i + 1]);
          e.properties[k] = v;
        } else if (flag == "--tag" && i + 1 < argc) {
          e.tags.push_back(argv[i + 1]);
        }
      }
      mem.save();
      std::cout << "Updated entity '" << eid << "'\n";
    } else if (action == "get") {
      std::cout << "Entity: " << e.eid << "\n";
      std::cout << "  kind: " << e.kind << "\n";
      std::cout << "  name: " << e.name << "\n";
      std::cout << "  tags: [";
      for (size_t i = 0; i < e.tags.size(); ++i) {
        if (i) std::cout << ", ";
        std::cout << e.tags[i];
      }
      std::cout << "]\n";
      std::cout << "  properties:\n";
      for (auto& [k, v] : e.properties)
        std::cout << "    " << k << ": " << v << "\n";
      std::cout << "  artifacts: " << e.artifacts.size() << "\n";
    } else {
      std::cerr << "Unknown action: " << action << "\n";
      return 1;
    }
    return 0;
  }

  if (cmd == "relate") {
    if (argc < 6) { std::cerr << "Usage: relate <pid> <src> <tgt> --kind <kind>\n"; return 1; }
    std::string pid = argv[2], src = argv[3], tgt = argv[4];
    std::string kind = "related";
    if (argc >= 7 && std::string(argv[5]) == "--kind") kind = argv[6];
    auto& p = mem.project(pid);
    p.relate(src, tgt, kind);
    mem.save();
    std::cout << "Relation: " << src << " --[" << kind << "]--> " << tgt << "\n";
    return 0;
  }

  if (cmd == "log") {
    if (argc < 4) { std::cerr << "Usage: log <pid> <eid> --action <action>\n"; return 1; }
    std::string pid = argv[2], eid = argv[3];
    std::string action = "event";
    std::map<std::string, std::string> props;
    for (int i = 4; i + 1 < argc; i += 2) {
      if (std::string(argv[i]) == "--action" && i + 1 < argc) action = argv[i + 1];
      else if (std::string(argv[i]) == "--prop" && i + 1 < argc) {
        auto [k, v] = split_prop(argv[i + 1]);
        props[k] = v;
      }
    }
    auto& p = mem.project(pid);
    p.log(action, {eid}, props);
    mem.save();
    std::cout << "Logged: " << action << " for " << eid << "\n";
    return 0;
  }

  if (cmd == "search") {
    if (argc < 4) { std::cerr << "Usage: search <pid> <query> [--kind <kind>]\n"; return 1; }
    std::string pid = argv[2], query = argv[3];
    std::string kind;
    if (argc >= 6 && std::string(argv[4]) == "--kind") kind = argv[5];
    auto& p = mem.project(pid);
    // Simple filter: search by entity name/eid
    std::string q;
    for (char c : query) q += std::tolower(c);
    for (auto& [eid, e] : p.entities) {
      if (!kind.empty() && e.kind != kind) continue;
      auto match = [&](const std::string& s) -> bool {
        auto it = std::search(s.begin(), s.end(), q.begin(), q.end(),
                              [](char a, char b) { return std::tolower(a) == b; });
        return it != s.end();
      };
      if (match(e.eid) || match(e.name) || match(e.kind)) {
        std::cout << eid << " (" << e.kind << ") " << e.name << "\n";
        for (auto& [k, v] : e.properties)
          std::cout << "  " << k << ": " << v << "\n";
      }
    }
    return 0;
  }

  if (cmd == "save") {
    mem.save();
    std::cout << "Saved to " << mem.path() << "\n";
    return 0;
  }

  std::cerr << "Unknown command: " << cmd << "\n";
  cmd_help();
  return 1;
}