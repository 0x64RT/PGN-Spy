#pragma once

#include <iosfwd>

bool PreparePGN(std::istream& input, std::ostream& output, bool untaggedChess960);
