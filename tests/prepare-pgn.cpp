#include "../PGN Spy/PreparePGN.h"

#include <fstream>
#include <string>

int main(int argc, char** argv)
{
    if (argc != 3 && argc != 4)
        return 2;
    std::ifstream input(argv[1], std::ios::binary);
    std::ofstream output(argv[2], std::ios::binary);
    bool untaggedChess960 = argc == 4 && std::string(argv[3]) == "--untagged-chess960";
    return input && output && PreparePGN(input, output, untaggedChess960) ? 0 : 1;
}
