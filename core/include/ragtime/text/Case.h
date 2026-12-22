// Letters' case, for names compared without it (a gear, a file's
// extension, a host name). ASCII only: other UTF-8 bytes stay as they are.
#ifndef RAGTIME_TEXT_CASE_H
#define RAGTIME_TEXT_CASE_H

#include <string>

namespace ragtime::text
{
inline std::string lower(std::string s)
{
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
} // namespace ragtime::text

#endif
