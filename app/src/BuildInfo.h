#ifndef RAGTIME_BUILD_INFO_H
#define RAGTIME_BUILD_INFO_H

#include "ragtime/update/Checker.h"

// What this copy is, for the update checker: its version, the commit it
// was built from (cmake/SourceCommit.cmake), whether packaging/ made it,
// and the computer it is for.
ragtime::update::Build thisBuild();

#endif
