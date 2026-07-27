#include <haql/memory/memory.h>
#include <cassert>
#include <iostream>
#include <chrono>

using namespace haql::memory;

int main() {
  // ── Create memory ──
  Memory mem("/tmp/haql_memory_test.json");

  // ── Create project ──
  auto& field = mem.project("north-sea", "North Sea Field", "oil-and-gas");
  assert(field.pid == "north-sea");
  assert(field.name == "North Sea Field");

  // ── Add wells ──
  auto& w1 = field.entity("W1", "well", "Well A1");
  w1.properties["status"] = "producing";
  w1.properties["type"] = "oil";
  w1.properties["depth_ft"] = "12500";
  w1.add_artifact("data/A1.las", "LAS", "Open-hole logs");

  auto& w2 = field.entity("W2", "well", "Well B2");
  w2.properties["status"] = "injector";

  // ── Add formations ──
  auto& f1 = field.entity("F1", "formation", "Brent Group");
  f1.properties["top_ft"] = "10500";
  f1.properties["bottom_ft"] = "11200";

  // ── Relations ──
  field.relate("W1", "F1", "penetrates");
  field.relate("W2", "F1", "penetrates");

  // ── Events ──
  field.log("imported_las", {"W1"}, {{"file", "A1.las"}});
  field.log("ran_simulation", {"W1", "W2"}, {{"epochs", "500"}});

  // ── Query ──
  auto related = field.get_related("W1");
  assert(!related.empty());

  auto search = mem.search_entities("W1");
  assert(!search.empty());

  // ── Save/load round-trip ──
  assert(mem.save());

  Memory mem2("/tmp/haql_memory_test.json");
  assert(mem2.search_entities("W1").size() == 1);

  auto& field2 = mem2.project("north-sea");
  auto& w1b = field2.entity("W1");
  assert(w1b.properties.at("depth_ft") == "12500");
  assert(w1b.artifacts.size() == 1);

  std::cout << "All assertions passed. ";
  std::cout << field2.entities.size() << " entities, "
            << field2.relations.size() << " relations, "
            << field2.events.size() << " events.\n";

  // ── Benchmark ──
  auto t0 = std::chrono::high_resolution_clock::now();
  Memory big("/tmp/haql_memory_big.json");
  auto& bf = big.project("bench", "Benchmark", "test");
  for (int i = 0; i < 10000; ++i) {
    auto& e = bf.entity("e" + std::to_string(i), "test", "Entity " + std::to_string(i));
    e.properties["val"] = std::to_string(i * 2);
    if (i > 0) bf.relate("e" + std::to_string(i), "e" + std::to_string(i - 1), "chain");
  }
  big.save();
  auto t1 = std::chrono::high_resolution_clock::now();
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
  std::cout << "10,000 entities: " << ms << " ms\n";

  return 0;
}