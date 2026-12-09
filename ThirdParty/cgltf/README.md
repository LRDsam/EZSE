# cgltf

`cgltf.h` from https://github.com/jkuhlmann/cgltf, kept in git as is (not changed).

- Version: v1.15 (from the top of the header)
- Commit: 360db1a95480fe102ae9c69b27c5d101167ff5ba
- Downloaded from: https://raw.githubusercontent.com/jkuhlmann/cgltf/360db1a95480fe102ae9c69b27c5d101167ff5ba/cgltf.h
- License: MIT (see the end of `cgltf.h`)

Compiled once in `cgltf.c`, which defines `CGLTF_IMPLEMENTATION`, as the static library `cgltf`.
Only the engine uses it (`Engine` links it `PRIVATE`); its public headers have no cgltf types.
