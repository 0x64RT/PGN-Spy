#pragma once

#include <string>
#include <vector>

// One count per ply. Zero means the position could not be verified.
std::vector<int> countLegalMoves(const std::vector<std::string>& moves,
                                const std::string& fen, bool chess960);
