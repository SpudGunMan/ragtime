# Sourced by the packaging scripts: sets RAGTIME_VERSION (from the top-level
# CMakeLists.txt) and RAGTIME_RELEASE, the part every release file name
# shares, such as 1.0.0-1a2b3c4. RAGTIME_RELEASE_TAG, when set, names a
# test build after the version (1.1.0-rc1-1a2b3c4); the hash is the commit
# built.
RAGTIME_VERSION=$(sed -n 's/^project(ragtime VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
RAGTIME_RELEASE_TAG=${RAGTIME_RELEASE_TAG-}
RAGTIME_RELEASE=$RAGTIME_VERSION${RAGTIME_RELEASE_TAG:+-$RAGTIME_RELEASE_TAG}-$(git rev-parse --short=7 HEAD 2>/dev/null || echo nogit)
