#pragma once

#include <string>

// Resolve "file" relative to the directory this DLL was loaded from.
// Everything this build reads *and* writes is anchored there: settings.ini,
// EBengin.log and the Dumps folder are named as "<DLL folder>\..." by the
// README, by the diagnostics line and by the "Open settings folder" button.
// Defined in main.cpp.
std::string ResolveAssetPath(const char* file);

// Same, with the documented fallback to the process working directory: when
// "file" is not next to the DLL but IS in the working directory, the bare
// relative name is returned, so a read-only asset can also be picked up from
// there.  The module-relative copy always wins, and a file that is in
// neither place keeps the module-relative path - so a missing asset fails
// exactly as before.  Only for read-only assets: a file this build writes
// must not be read from one place and written to another.
// Defined in main.cpp.
std::string ResolveAssetPathWithFallback(const char* file);
