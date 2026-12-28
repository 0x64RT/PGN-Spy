"""Exercise PGN preparation, pgn-extract and the analyser with a Chess960-capable engine."""

import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
from pathlib import Path


def game(event, movetext, *, variant=None, fen=None):
    headers = [f'[Event "{event}"]', '[White "White"]', '[Black "Black"]', '[Result "*"]']
    if variant:
        headers.append(f'[Variant "{variant}"]')
    if fen:
        headers.extend(['[SetUp "1"]', f'[FEN "{fen}"]'])
    return "\n".join(headers) + f"\n\n{movetext} *\n"


def run(command):
    return subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, timeout=30)


def parsed_results(analysis):
    return [
        [(move.findtext("played"), move.findtext("white")) for move in game.findall("analysis/move")]
        for game in ET.fromstring(analysis.stdout).findall("game")
    ]


def legal_move_counts(analysis):
    return [int(move.attrib["legalMoves"]) for move in ET.fromstring(analysis.stdout).findall("./game/analysis/move")]


def main(prepare, converter, analyser, engine):
    standard_fen = "4k3/8/8/8/8/8/8/4K2R w K - 0 1"
    stationary_king_fen = "4k3/8/8/8/8/8/8/6KR w H - 0 1"
    standard = game("Standard setup from FEN", "1. O-O", fen=standard_fen)
    mixed = "\n".join([
        standard,
        game("King stays on g1", "1. O-O", variant="Fischer Random", fen=stationary_king_fen),
        game("Rook stays on f1", "1. O-O", variant="Fischerandom", fen="4k3/8/8/8/8/8/8/4KR2 w F - 0 1"),
        game("Black king stays on c8", "21... O-O-O", variant="Chess 960", fen="r1k5/8/8/8/8/8/8/4K3 b q - 0 21"),
        game("King and rook swap", "1. O-O", variant="Freestyle Chess", fen="4k3/8/8/8/8/8/8/5KR1 w G - 0 1"),
        game("Live Chess - Chess960", "1. O-O", fen=stationary_king_fen),
        game("Unambiguous file-letter right", "1. O-O", fen="4k3/8/8/8/8/8/8/4KR2 w F - 0 1"),
        game("Explicit standard", "1. O-O", variant="Standard", fen=standard_fen),
    ])

    with tempfile.TemporaryDirectory() as temp_dir:
        folder = Path(temp_dir)
        source, prepared, converted = (folder / f"{name}.pgn" for name in ("source", "prepared", "converted"))

        def convert(content, *flags):
            source.write_bytes(content.encode("utf-8-sig"))
            preparation = run([prepare, source, prepared, *flags])
            assert preparation.returncode == 0, preparation.stderr
            conversion = run([converter, "-Wuci", "--quiet", f"-o{converted}", prepared])
            assert conversion.returncode == 0 and not conversion.stderr, conversion.stderr

        def analyse(*flags):
            return run([analyser, "--engine", engine, "--bookdepth", "0", "--searchdepth", "2",
                        "--searchmintime", "1", "--searchmaxtime", "10", "--variations", "2",
                        "--setoption", "Hash", "16", *flags, converted])

        convert(mixed.replace("1. O-O *", '1. O-O { [Variant "Atomic"] } *'))
        result = analyse()
        assert result.returncode == 0 and not result.stderr, result.stderr
        expected = ["e1g1", "g1h1", "e1f1", "c8a8", "f1g1", "g1h1", "e1f1", "e1g1"]
        sides = ["1", "1", "1", "0", "1", "1", "1", "1"]
        assert parsed_results(result) == [[(move, side)] for move, side in zip(expected, sides)]
        assert all(count > 1 for count in legal_move_counts(result))

        one_reply = game("One legal reply", "1... Kg8 2. Kf6", fen="7k/8/6K1/8/8/8/8/7R b - - 0 1")
        convert(one_reply)
        result = analyse("--variations", "1")
        assert result.returncode == 0, result.stderr
        assert legal_move_counts(result) == [1, 19]
        result = analyse("--variations", "1", "--whiteonly")
        assert result.returncode == 0 and legal_move_counts(result) == [19], result.stderr

        untagged = game("Untagged Chess960 setup", "1. O-O", fen=stationary_king_fen)
        convert(untagged, "--untagged-chess960")
        result = analyse()
        assert result.returncode == 0 and parsed_results(result) == [[("g1h1", "1")]], result.stderr

        convert("\n".join([standard, game("Missing FEN", "1. e4", variant="Chess960"),
                          game("Unknown variant", "1. e4", variant="Atomic"), standard]))
        result = analyse()
        assert result.returncode != 0
        assert b"valid starting FEN" in result.stderr and b"Unsupported PGN variant" in result.stderr
        assert parsed_results(result) == [[("e1g1", "1")], [], [], [("e1g1", "1")]]

        converted.write_text(game("Invalid FEN", "e2e4", variant="Chess960", fen="invalid"), encoding="ascii")
        result = analyse()
        assert result.returncode != 0 and b"valid starting FEN" in result.stderr

        converted.write_text(game("Legacy CLI override", "g1h1", fen=stationary_king_fen).rstrip(),
                             encoding="ascii")
        result = analyse("--setoption", "UCI_Chess960", "true")
        assert result.returncode == 0 and parsed_results(result) == [[("g1h1", "1")]], result.stderr

    print("Chess960 integration tests passed.")


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit("Usage: python tests/chess960.py PREPARE_PGN PGN_EXTRACT UCI_ANALYSER ENGINE")
    main(*(str(Path(path).resolve()) for path in sys.argv[1:]))
