# haql-memory

Header-only C++20 **project memory and graph store** — the persistence layer
used by [haql-assistant](../haql-assistant) (and reusable from any C++
project). Zero external dependencies: a minimal JSON writer/reader, a
graph-shaped domain model, and a tiny CLI, all in one header plus tools.

## Installation

```bash
pip install haql-memory          # builds from source (CMake >= 3.20, C++20 compiler); installs `haql-memory` CLI and header
```

## Data model

- `Project` — a workspace (id, name, domain)
- `Entity` — labeled node with arbitrary `key=value` properties
- `Relation` — directed edge between entities (`kind`)
- `Event` — appended log entries (`action` + props) on entities
- `Artifact` — referenced files/binary blobs (e.g., imported LAS logs)

Everything lives in one JSON file (`$HAQL_MEMORY`, default
`~/.haql/memory.json`). Writes are mutex-guarded; projects are lazily
loaded and explicitly saved.

## CLI

```bash
build/tools/haql-memory help

project create <pid> --name <name> --domain <domain>
project delete <pid>
entity   add|set|get   <pid> <eid> ...
relate   <pid> <src> <tgt> --kind <kind>
log      <pid> <eid> --action <action> [--prop key=val ...]
search   <pid> <query> [--kind <kind>]
save     <pid>
list-projects
```

## Using the library

```cpp
#include <haql/memory/memory.h>

haql::memory::Memory mem;
auto& proj = mem.project("demo");          // create/open
mem.add_entity(&proj, "w1", "well", {{"api", "35"}});
mem.relate(&proj, "w1", "r1", "near");
mem.save();
```

## Build

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

Targets: `haql_memory` (INTERFACE library), the `haql-memory` CLI, and
`benchmark_memory` (performance harness).

## Layout

- `include/haql/memory/memory.h` — everything: JSON I/O, domain model,
  graph store (single self-contained header)
- `tools/` — `haql_memory.cpp` (CLI), `benchmark_memory.cpp`

## License

MIT. See [LICENSE](LICENSE).
