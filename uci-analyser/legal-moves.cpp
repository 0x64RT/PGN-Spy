#include "legal-moves.h"
#include "third-party/chess-library/chess.hpp"

#include <algorithm>
#include <sstream>

static bool setStartingPosition(chess::Board& board, const std::string& fen, bool chess960) {
    if (fen.empty()) {
        return !chess960;
    }

    std::istringstream fields(fen);
    std::string placement, side, castling, enPassant;
    if (!(fields >> placement >> side >> castling >> enPassant)) {
        return false;
    }

    if (!chess960) {
        // Standard setups may also spell their castling rights with rook files.
        for (char& right : castling) {
            switch (right) {
                case 'A': right = 'Q'; break;
                case 'H': right = 'K'; break;
                case 'a': right = 'q'; break;
                case 'h': right = 'k'; break;
            }
        }
        if (castling.find_first_not_of("KQkq-") != std::string::npos) {
            return false;
        }
    }

    const std::string position = placement + " " + side + " " + castling + " " + enPassant;
    if (!(chess960 ? board.setXfen(position) : board.setFen(position))) {
        return false;
    }
    for (auto color : {chess::Color::WHITE, chess::Color::BLACK}) {
        if (board.pieces(chess::PieceType::KING, color).count() != 1 ||
            board.pieces(chess::PieceType::PAWN, color).count() > 8 ||
            board.us(color).count() > 16) {
            return false;
        }
    }
    return !board.isAttacked(board.kingSq(~board.sideToMove()), board.sideToMove());
}

std::vector<int> countLegalMoves(const std::vector<std::string>& moves,
                                const std::string& fen, bool chess960) {
    // The final token is the PGN result and does not describe a position.
    std::vector<int> counts(moves.empty() ? 0 : moves.size() - 1);
    chess::Board board;
    if (!setStartingPosition(board, fen, chess960)) {
        return counts;
    }

    chess::Movelist legalMoves;
    for (std::size_t ply = 0; ply < counts.size(); ++ply) {
        chess::movegen::legalmoves(legalMoves, board);
        const auto played = chess::uci::uciToMove(board, moves[ply]);
        if (std::find(legalMoves.begin(), legalMoves.end(), played) == legalMoves.end()) {
            // The later positions cannot be reconstructed if a move is invalid.
            break;
        }
        counts[ply] = legalMoves.size();
        board.makeMove(played);
    }
    return counts;
}
