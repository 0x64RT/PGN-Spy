/*
*  Program: uci-analyser: a UCI-based Chess Game Analyser
*  Copyright (C) 1994-2015 David Barnes
*  This program is free software; you can redistribute it and/or modify
*  it under the terms of the GNU General Public License as published by
*  the Free Software Foundation; either version 1, or (at your option)
*  any later version.
*
*  This program is distributed in the hope that it will be useful,
*  but WITHOUT ANY WARRANTY; without even the implied warranty of
*  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
*  GNU General Public License for more details.
*
*  You should have received a copy of the GNU General Public License
*  along with this program; if not, write to the Free Software
*  Foundation, Inc., 675 Mass Ave, Cambridge, MA 02139, USA.
*
*  David Barnes may be contacted as D.J.Barnes@kent.ac.uk
*  http://www.cs.kent.ac.uk/people/staff/djb/
*
*  This software has been modified for compatibility with PGN Spy.  The original may be found at:
*  https://www.cs.kent.ac.uk/people/staff/djb/chessplag/
*
*/

#include <fstream>
#include <algorithm>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <errno.h>
#include <stdlib.h>

#include "string.h"
#include "engine.h"
#include "evaluation.h"
#include "legal-moves.h"
#include "pgn-variant.h"
#include "utils.h"

using namespace std;

static const char *VERSION = "2014.06.02";

// The length of algebraic moves expected by a UCI engine.
#define ALGEBRAIC_MOVELEN 4

bool extractInfo(const vector<string>& tokens, bool engineStopped, bool& sawMultipleVariations);
struct Game {
    vector<string> moves;
    string fen;
    int bookDepth;
    pgn::Variant variant;
    string variantName;
};

enum class AnalysisResult { Complete, Rejected, EngineFailure };

bool readGame(istream& movestream, Game& game, string& nextTag);
AnalysisResult sendGame(const Game& game);
void tokenise(string &text, vector<string> &tokens);

void escapeForXML(string& str, const string& pattern, const string& escape_str);
void obtainEvaluations();
bool processMovesFile(const string& movesFile);
bool processGames(istream& movestream);
bool runEngine(vector<string> files);
void outputTag(const pgn::Tag& tag);
void saveEvaluation(Evaluation evaluation);
bool haveEvaluationForMove(const string &move);
bool showEvaluationsForMove(const string &move, bool white, int legalMoves);
bool annotateMove(const string &playedMove);
void showUsage(const char *programName);
bool isResult(const string& move);

// Evaluations of the current move.
static vector<Evaluation> evaluations;

// Settable by arguments.
static int defaultBookDepth = 8;
static unsigned numVariations = 5;
//the next three are related: we search for searchMinTime ms or until we reach searchDepth, whichever is longer, but always stop when we reach searchMaxTime
static int searchDepth = 20;
static int searchMaxTime = 5000;
static int searchMinTime = 1000;
static string engineName = "stockfish";
static map<string, string> engineOptions;
static bool defaultChess960 = false;
// Which colours we wish to analyse.
static bool analyseWhite = true;
static bool analyseBlack = true;

// A pseudo PGN tag giving the depth, in plies, of
// previous known play at the point this game was played.
static string BOOK_DEPTH_TAG = "BookDepth";

// Whether to output the game with annotations.
static bool annotate = false;

// The evaluation engine.
static Engine *engine;

#ifdef __unix__
int main(int argc, char *argv[]) {
#else
int main(int argc, char *argv[]) {
#endif

//    Sleep(30000); //to allow attaching the debugger
    bool ok = true;
    int argnum = 1;
    if (argc > 1 && strncmp(argv[argnum], "--", 2) != 0)
       argnum = 0; //depending on how the process is launched, sometimes the exe path comes in argv[0]


    // Process --arguments.
    for (; argnum < argc && strncmp(argv[argnum], "--", 2) == 0;) {
        string arg(argv[argnum]);
        argnum++;

        if (arg == "--annotate") {
            annotate = true;
        } else if (arg == "--blackonly") {
            if (analyseBlack) {
                analyseWhite = false;
                analyseBlack = true;
            } else {
                cerr << arg << " << conflicts with --whiteonly" << endl;
                ok = false;
            }
        } else if (arg == "--bookdepth") {
            if (argnum < argc) {
                string depth(argv[argnum]);
                argnum++;
                defaultBookDepth = strToInt(depth);
            } else {
                cerr << "Missing value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--searchdepth") {
            if (argnum < argc) {
                string depth(argv[argnum]);
                argnum++;
                searchDepth = strToInt(depth);
            } else {
                cerr << "Missing value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--searchmaxtime") {
            if (argnum < argc) {
                string time(argv[argnum]);
                argnum++;
                searchMaxTime= strToInt(time);
            } else {
                cerr << "Missing value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--searchmintime") {
            if (argnum < argc) {
                string time(argv[argnum]);
                argnum++;
                searchMinTime = strToInt(time);
            } else {
                cerr << "Missing value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--engine") {
            if (argnum < argc) {
                engineName = argv[argnum];
                argnum++;
            } else {
                cerr << "Missing engine name argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--help") {
            showUsage(argv[0]);
        } else if (arg == "--setoption") {
            if (argnum + 1 < argc) {
                string name(argv[argnum]);
                string value(argv[argnum + 1]);
                argnum += 2;

                string optionKey = name;
                for (char& ch : optionKey) {
                    ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
                }
                if (optionKey == "uci_chess960") {
                    // Keep the existing command-line option as a fallback for untagged games.
                    defaultChess960 = value == "true";
                } else {
                    engineOptions[name] = value;
                }
            } else {
                cerr << "Missing name and/or value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--variations") {
            if (argnum < argc) {
                string vars(argv[argnum]);
                argnum++;
                numVariations = strToInt(vars);
            } else {
                cerr << "Missing value argument to " << arg << endl;
                ok = false;
            }
        } else if (arg == "--version") {
	    cout << "Version: " << VERSION << endl;
        } else if (arg == "--whiteonly") {
            if (analyseWhite) {
                analyseWhite = true;
                analyseBlack = false;
            } else {
                cerr << arg << " << conflicts with --blackonly" << endl;
                ok = false;
            }
        } else {
            cerr << "Unknown argument: " << arg << endl;
            ok = false;
        }
    }

    if (ok) {
        vector<string> files;
        for (; argnum < argc; argnum++) {
            files.push_back(argv[argnum]);
        }
        ok = runEngine(files);
        return ok ? 0 : -1;
    } else {
        showUsage(argv[0]);
        return -2;
    }
}

void showUsage(const char *programName) {
    cerr << "Usage: " << programName << "\n" <<
            "    [--annotate]\n" <<
            "        output the game with evaluation annotations\n" <<
            "    [--blackonly]\n" <<
            "        only analyse black's moves\n" <<
            "    [--bookdepth depth]\n" <<
            "        depth in ply to skip at start of game\n" <<
            "    [--searchdepth depth]\n" <<
            "        search depth in ply\n" <<
            "    [--searchmaxtime depth]\n" <<
            "        search max time in milliseconds\n" <<
            "    [--searchmintime depth]\n" <<
            "        search min time in milliseconds\n" <<
            "    [--engine program]\n" <<
            "        program to use as the UCI engine\n" <<
            "    [--help]\n" <<
            "        show this usage message\n" <<
            "    [--setoption optionName optionValue]\n " << 
            "        set a UCI option\n" <<
            "    [--variations vars]\n" << 
            "        number of variations to analyse per move\n" <<
	    "    [--version]\n" <<
	    "        show the current version\n" <<
            "    [--whiteonly]\n" << 
            "        only analyse white's moves\n" <<
            "    file [...]\n" <<
            "        file(s) to be analysed." <<
            endl;
    exit(-2);
}

/*
 * Run the engine on the given files.
 * Return true if everything was ok.
 */
bool runEngine(vector<string> files) {
    bool ok = true;
    try {
        engine = new Engine(engineName);
        if (engine->initEngine(numVariations, engineOptions)) {
	    cout << "<gamelist>" << endl;
            if (files.size() > 0) {
                // Process each file of moves.
                for (unsigned i = 0; i < files.size(); i++) {
                    const string& movesFile = files[i];
                    if (!annotate) {
                        cout << "<!-- Processing " << movesFile << "-->" << endl;
                    }
                    if (!processMovesFile(movesFile)) {
                        cerr << "Failed to process " << movesFile << endl;
                        ok = false;
                    }
                    evaluations.clear();
                }
            } else {
                if (!processGames(cin)) {
                    ok = false;
                }
                evaluations.clear();
            }
        } else {
            cerr << "Failed to initialise the chess engine." << endl;
            ok = false;
        }
		cout << "</gamelist>" << endl;

        engine->quitEngine();
        delete engine;
        engine = NULL;
    }    catch (int e) {
        e; //squelch compiler warning
        cerr << "Failed to start " << engineName << endl;
        ok = false;
    }

    return ok;
}

/*
 * Process the long-algebraic moves in movesFile.
 */
bool processMovesFile(const string& movesFile) {
    ifstream movestream(movesFile);
    if (!movestream) {
        cerr << "Unable to open " << movesFile << endl;
        return false;
    }
    return processGames(movestream);
}

bool processGames(istream& movestream) {
    bool ok = true;
    Game game;
    string nextTag;
    int gameNumber = 0;
    while (readGame(movestream, game, nextTag)) {
        ++gameNumber;
        const auto result = sendGame(game);
        cout << "</game>" << endl;
        if (result == AnalysisResult::EngineFailure) {
            return false;
        }
        if (result == AnalysisResult::Rejected) {
            cerr << "Skipped game " << gameNumber << "." << endl;
            ok = false;
        }
    }
    return ok;
}

/*
 * Read the tags and long-algebraic moves for one converted PGN game.
 * A result marker ends the movetext. Keep the next header if that marker is missing.
 */
bool readGame(istream& movestream, Game& game, string& nextTag) {
    string line;
    line.swap(nextTag);
    bool endOfGame = false;
    game = {{}, {}, defaultBookDepth,
            defaultChess960 ? pgn::Variant::Chess960 : pgn::Variant::Standard, {}};

    // Skip to the tags (if any).
    while (line.empty() || line[0] != '[') {
        if (!getline(movestream, line)) {
            return false;
        }
        if (!line.empty() && line[0] != '[') {
            cerr << "Unknown text before game: " << line << endl;
        }
    }
    cout << "<game>" << endl;
    cout << "<tags>" << endl;

    while (line.size() > 0 && line[0] == '[' && !endOfGame) {
        const auto tag = pgn::parseTag(line);
        if (tag.name == BOOK_DEPTH_TAG) {
            // Set the bookdepth from this tag.
            if (!tag.value.empty()) {
                int depth = atoi(tag.value.c_str());
                if (depth >= 0 && depth < 100) {
                    game.bookDepth = depth;
                } else {
                    cerr << "Unrealistic book depth: " << depth << endl;
                }
            }
        } else if (tag.name == "FEN") {
            game.fen = tag.value;
        } else if (tag.name == "Variant") {
            game.variantName = tag.value;
            game.variant = pgn::parseVariant(tag.value);
        }
        if (!tag.name.empty()) {
            outputTag(tag);
        }
        if (!getline(movestream, line)) {
            endOfGame = true;
        }
    }

    cout << "</tags>" << endl;

    if (!annotate) {
        cout << "<moves>" << endl;
    }

    while (!endOfGame) {
        if (!line.empty() && line[0] == '[') {
            nextTag = line;
            break;
        }
        if (!annotate && line.size() > 0) {
            cout << line << endl;
        }
        if (line.size() > 0) {
            stringstream moves(line);
            string move;
            while (moves >> move) {
                // Drop any suffixes, such as + and #
                // but retain promotions.
                if (isResult(move)) {
                    game.moves.push_back(move);
                    endOfGame = true;
                    break;
                } else {
                    if (move.length() > ALGEBRAIC_MOVELEN) {
                        char ch = move[ALGEBRAIC_MOVELEN];
                        if (ch == '+' || ch == '#') {
                            move.resize(ALGEBRAIC_MOVELEN);
                        } else {
                            // Enforce lowercase.
                            ch = tolower(ch);
                            move[ALGEBRAIC_MOVELEN] = ch;
                            move.resize(ALGEBRAIC_MOVELEN + 1);
                        }
                    }
                    game.moves.push_back(move);
                }
            }
        }
        if (!endOfGame && !getline(movestream, line)) {
            endOfGame = true;
        }
    }

    if (!annotate) {
        cout << "</moves>" << endl;
    }
    return true;
}

static bool validChess960Fen(const string& fen) {
    istringstream fields(fen);
    string board, side, castling, enPassant, extra;
    int halfMove, fullMove;
    if (!(fields >> board >> side >> castling >> enPassant >> halfMove >> fullMove) ||
        (fields >> extra) || (side != "w" && side != "b") || halfMove < 0 || fullMove < 1 ||
        (castling != "-" && castling.find_first_not_of("KQkqABCDEFGHabcdefgh") != string::npos) ||
        (enPassant != "-" && (enPassant.size() != 2 || enPassant[0] < 'a' ||
                             enPassant[0] > 'h' || (enPassant[1] != '3' && enPassant[1] != '6')))) {
        return false;
    }

    int ranks = 1;
    int files = 0;
    int whiteKings = 0;
    int blackKings = 0;
    for (char ch : board) {
        if (ch == '/' && files == 8) {
            ++ranks;
            files = 0;
        } else if (ch >= '1' && ch <= '8') {
            files += ch - '0';
        } else if (string("PNBRQKpnbrqk").find(ch) != string::npos) {
            ++files;
            whiteKings += ch == 'K';
            blackKings += ch == 'k';
        } else {
            return false;
        }
        if (files > 8) {
            return false;
        }
    }
    return ranks == 8 && files == 8 && whiteKings == 1 && blackKings == 1;
}

/*
 * Send the moves of a game, one by one, to the engine.
 */
AnalysisResult sendGame(const Game& game) {
    const auto& movelist = game.moves;
    const auto& fenstring = game.fen;
    const int bookDepth = game.bookDepth;
    const bool chess960 = game.variant == pgn::Variant::Chess960;
    if (game.variant == pgn::Variant::Unsupported) {
        cerr << "Unsupported PGN variant: " << game.variantName << "." << endl;
        return AnalysisResult::Rejected;
    }
    if (chess960 && !validChess960Fen(fenstring)) {
        cerr << "Chess960 requires a valid starting FEN tag." << endl;
        return AnalysisResult::Rejected;
    }
    if (movelist.empty() || !isResult(movelist.back())) {
        cerr << "The game has no PGN result marker." << endl;
        return AnalysisResult::Rejected;
    }
    // The converter encodes Chess960 castling as king-to-rook moves.
    // Set the option before ucinewgame/isready and restore standard mode for the next game.
    if (!engine->setChess960(chess960)) {
        cerr << "This engine does not advertise UCI_Chess960. Select a Chess960-capable engine." << endl;
        return AnalysisResult::Rejected;
    }
    if (!engine->startNewGame()) {
        return AnalysisResult::EngineFailure;
    }

    if (annotate) {
        cout << "<annotation>" << endl;
    } else {
        cout << "<analysis " <<
                "bookDepth = \"" << bookDepth << "\" " <<
                "searchDepth = \"" << searchDepth << "\" " <<
                "searchMaxTime = \"" << searchMaxTime << "\" " <<
                "searchMinTime = \"" << searchMinTime << "\" " <<
                "variations = \"" << numVariations << "\" " <<
                ">" << endl;
    }
    // Don't include the result.
    int numMoves = movelist.size() - 1;
    const auto legalMoveCounts = annotate ? vector<int>{} : countLegalMoves(movelist, fenstring, chess960);
    // The string of moves that is gradually built up.
    string moves = "";
    bool white = true;
    // Index into moves from the list.
    int moveCount = 0;

    int movesToSkip = 0;
    // Beware of very short games.
    if (bookDepth > numMoves) {
        movesToSkip = numMoves;
    }
    else {
        movesToSkip = bookDepth;
    }
    // bookDepth does not really apply if a non-starting-position
    // FEN string has been included.
    // NB: Strictly speaking, we should look at the move number of
    // the FEN string and adjust book depth appropriately if the
    // starting position is still considered to be within book,
    // but this is complex to do and would apply in very few cases.
    // So be pragmatic.
    if(fenstring.length() > 0) {
        movesToSkip = 0;

        istringstream fields(fenstring);
        string board, side;
        fields >> board >> side;
        white = side != "b" && side != "B";
    }
    // Skip over the portion considered to be book.
    while (moveCount < movesToSkip) {
        if (annotate) {
            cout << movelist[moveCount] << " ";
        }
        moves.append(movelist[moveCount]);
        moves.append(" ");
        moveCount++;
        white = !white;
    }

    AnalysisResult result = AnalysisResult::Complete;
    for (; moveCount < numMoves; moveCount++) {
        const string& playedMove = movelist[moveCount];
        // Only analyse a move for a particular colour if required.
        if ((white && analyseWhite) || (!white && analyseBlack)) {
            // Ask the engine to analyse the current position.
            engine->clearHash();
            engine->setPosition(moves, fenstring);
            engine->go();

            // Start with a fresh set of evaluations.
            evaluations.clear();
            obtainEvaluations();

            // Make sure we have an analysis for the played move.
            if (!haveEvaluationForMove(playedMove)) {
                // The played move wasn't analysed, so force it to be.
                engine->clearHash();
                engine->setPosition(moves, fenstring);
                engine->searchMoves(playedMove);
                // Add it to the current ones.
                obtainEvaluations();
            }

	    bool playedMoveEvaluated;
            if (annotate) {
                playedMoveEvaluated = annotateMove(playedMove);
            } else {
                playedMoveEvaluated = showEvaluationsForMove(playedMove, white, legalMoveCounts[moveCount]);
            }
	    if(!playedMoveEvaluated) {
		cerr << "Internal error: " << playedMove <<
			" was not evaluated." << endl;
                if (chess960) {
                    result = AnalysisResult::Rejected;
                    break;
                }
	    }
        }
        moves.append(playedMove);
        moves.append(" ");
        white = !white;
    }
    if (annotate) {
        // Output the result.
        cout << movelist[movelist.size() - 1] << endl;
        cout << "</annotation>" << endl;
    } else {
        cout << "</analysis>" << endl;
    }
    return result;
}

/*
 * Save a complete UCI evaluation when it meets the search limits.
 * Engines can omit multipv when reporting a single principal variation.
 */
bool extractInfo(const vector<string>& tokens, bool engineStopped, bool& sawMultipleVariations) {
    if (tokens.size() < 2 || tokens[1] == "string") {
        return false;
    }

    const auto fields = tokens.begin() + 1;
    const auto pv = find(fields, tokens.end(), "pv");
    if (pv == tokens.end() || pv + 1 == tokens.end()) {
        return false;
    }

    // Only search the fields before pv, which is followed by the move list.
    const auto depthField = find(fields, pv, "depth");
    const auto timeField = find(fields, pv, "time");
    const auto score = find(fields, pv, "score");
    if (pv - depthField < 2 || pv - timeField < 2 || pv - score < 3) {
        return false;
    }

    const bool isMateScore = score[1] == "mate";
    if (!isMateScore && score[1] != "cp") {
        return false;
    }
    // A bound on the mate score does not establish a forced mate.
    if (isMateScore && (score[3] == "upperbound" || score[3] == "lowerbound")) {
        return false;
    }

    const auto variation = find(fields, pv, "multipv");
    const int variationNumber = pv - variation >= 2 ? strToInt(variation[1]) : 1;
    if (variationNumber != 1) {
        sawMultipleVariations = true;
    }
    const bool beingMated = variationNumber == 1 && isMateScore && strToInt(score[2]) < 0;

    const int depth = strToInt(depthField[1]);
    const int time = strToInt(timeField[1]);
    const bool reachedSearchLimit = time >= searchMinTime &&
        (depth >= searchDepth || time > searchMaxTime);

    // In forced positions an engine can reach great depths without reporting alternatives.
    const bool likelyForcedLine = (!sawMultipleVariations && depth > 50) ||
        (depth > 30 && time < 1000);
    if (!engineStopped && !beingMated && !likelyForcedLine && !reachedSearchLimit) {
        return false;
    }

    saveEvaluation(Evaluation(tokens));
    return true;
}

static auto findEvaluationForMove(const string& move) {
    return find_if(evaluations.begin(), evaluations.end(), [&move](const Evaluation& evaluation) {
        return evaluation.getFirstMove() == move;
    });
}

bool haveEvaluationForMove(const string& move) {
    return findEvaluationForMove(move) != evaluations.end();
}

/*
 * Show the evaluations for the position before the
 * given played move.
 * Return whether the played move was evaluated.
 */
bool showEvaluationsForMove(const string &playedMove, bool white, int legalMoves) {
    cout << "<move";
    if (legalMoves > 0) {
        cout << " legalMoves=\"" << legalMoves << "\"";
    }
    cout << ">" << endl;
    cout << "<played>" << playedMove << "</played>" << endl;

    cout << "<white>";
    cout << (white ? '1' : '0');
    cout << "</white>" << endl;

    // Whether the playedMove was one of those evaluated.
    bool playedMoveEvaluated = false;

    for (const Evaluation& evaluation : evaluations) {
        const string& firstMove = evaluation.getFirstMove();
        if (!annotate) {
            cout << "<evaluation move = " << '"' << firstMove << '"';
            cout << " depth = " << '"' << evaluation.getDepth() << '"';
            cout << " time = " << '"' << evaluation.getTime() << '"';
            cout << " value = " << '"';
            if (evaluation.isForcedMate()) {
                cout << "mate " << evaluation.getNumMateMoves();
            } else {
                cout << evaluation.getValue();
                if (evaluation.isLowerBound()) {
                    cout << " L";
                } else if (evaluation.isUpperBound()) {
                    cout << " U";
                }
            }
            cout << "\" />" << endl;
        }
        if (firstMove == playedMove) {
            playedMoveEvaluated = true;
        }
    }
    cout << "</move>" << endl;
    return playedMoveEvaluated;
}

/*
 * Show the evaluation for the played move and the best alternative.
 * Return whether the played move was evaluated.
 */
bool annotateMove(const string &playedMove) {
    const auto played = findEvaluationForMove(playedMove);
    if (played == evaluations.end()) {
        cout << endl;
        return false;
    }

    cout << playedMove << " { " << played->getValue() << " } ";

    // Print the leading alternatives whose score is at least the first line's score.
    const int bestValue = evaluations.front().getValue();
    for (const Evaluation& evaluation : evaluations) {
        if (evaluation.getValue() < bestValue) {
            break;
        }
        if (evaluation.getFirstMove() != playedMove) {
            cout << "( " << evaluation.getFirstMove() << " { " << evaluation.getValue() << " }) ";
        }
    }
    cout << endl;
    return true;
}

/**
 * Output the name and value of a tag.
 * Ensure that special characters are escaped to fit with
 * XML.
 */
void outputTag(const pgn::Tag& tag)
{
    string value = tag.value;
    escapeForXML(value, "&", "&amp;");
    escapeForXML(value, "<", "&lt;");
    escapeForXML(value, "\"", "&quot;");
    cout << "<tag name = \"" << tag.name << "\" value = \"" << value << "\" />" << endl;
}

/*
 * Escape occurrences of pattern in str with escape_str.
 */
void escapeForXML(string& str, const string& pattern, const string& escape_str)
{
    size_t pattern_length = pattern.length();
    size_t escape_str_length = escape_str.length();
    size_t qindex = str.find_first_of(pattern);
    while(qindex != string::npos) {
        str.replace(qindex, pattern_length, escape_str);
	qindex = str.find_first_of(pattern, qindex + escape_str_length);
    }
}

/*
 * Insert forced wins ahead of centipawn scores and forced losses behind them.
 * Within each type of mate, prefer the fastest win or the slowest loss.
 */
static bool shouldInsertBefore(const Evaluation& candidate, const Evaluation& current) {
    if (!candidate.isForcedMate() && !current.isForcedMate()) {
        return candidate.getValue() > current.getValue();
    }
    if (!candidate.isForcedMate()) {
        return current.getNumMateMoves() < 0;
    }
    if (!current.isForcedMate()) {
        return candidate.getNumMateMoves() >= 0;
    }

    const int candidateMate = candidate.getNumMateMoves();
    const int currentMate = current.getNumMateMoves();
    const bool candidateWins = candidateMate >= 0;
    const bool currentWins = currentMate >= 0;
    if (candidateWins != currentWins) {
        return candidateWins;
    }
    // With equal mate scores, the newly reported line goes first.
    return candidateMate <= currentMate;
}

void saveEvaluation(Evaluation evaluation) {
    const auto previous = findEvaluationForMove(evaluation.getFirstMove());
    if (previous != evaluations.end()) {
        evaluations.erase(previous);
    }

    const auto insertionPoint = find_if(evaluations.begin(), evaluations.end(),
        [&evaluation](const Evaluation& current) {
            return shouldInsertBefore(evaluation, current);
        });
    evaluations.insert(insertionPoint, std::move(evaluation));
}

/*
 * Collect evaluations until bestmove confirms the search has ended.
 * Keep reading after stop because the engine can still report evaluations.
 */
void obtainEvaluations() {
    vector<string> tokens;
    bool sawMultipleVariations = false;
    bool engineStopped = false;

    for (;;) {
        bool eof = false;
        string reply = engine->getResponse(eof);
        if (eof) {
            return;
        }

        tokens.clear();
        tokenise(reply, tokens);
        if (tokens.empty()) {
            continue;
        }
        if (tokens[0] == "bestmove") {
            return;
        }
        if (tokens[0] == "info" &&
            extractInfo(tokens, engineStopped, sawMultipleVariations) &&
            !engineStopped) {
            engine->stop();
            engineStopped = true;
        }
    }
}

/*
 * Tokenise text into tokens.
 * tokens is not cleared by this function.
 */
void tokenise(string &text, vector<string> &tokens) {
    stringstream ss(text);
    string token;
    while (ss >> token) {
        tokens.push_back(token);
    }
}

bool isResult(const string& move) {
    return move == "1-0" ||
            move == "0-1" ||
            move == "1/2-1/2" ||
            move == "*";
}
