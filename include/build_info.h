#pragma once
// Which image is actually on the board.
//
// `__DATE__`/`__TIME__` are baked into whichever translation unit compiles them, and an
// incremental build does not recompile a file that has not changed — so a stamp sitting in
// main.cpp reports when main.cpp was last edited, not when the running image was built. That
// is worse than having no stamp at all: it looks like an answer.
//
// So the stamp lives alone in build_info.cpp, and `make` deletes that one object before every
// build. Touching the file is not enough — SCons decides by content hash, not mtime.

namespace inkwall {

const char *build_stamp();

}  // namespace inkwall
