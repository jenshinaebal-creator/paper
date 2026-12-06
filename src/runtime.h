#pragma once

namespace paper {

// Complete C++ source of the MainLib runtime. It is written to the temporary
// build directory and compiled into every Paper program, exactly like the
// object files the import system is specified around.
const char *runtimeSource();

} // namespace paper
