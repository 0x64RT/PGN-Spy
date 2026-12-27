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

#include "evaluation.h"
#include "utils.h"

using namespace std;

/*
 * Extract the evaluation details from an "info"
 * output from the engine.
 */
void Evaluation::extractInfo(const vector<string>& tokens) {
    for (size_t t = 1; t < tokens.size();) {
        const string& token = tokens[t++];
        if (token == "depth") {
            depth = strToInt(tokens[t++]);
        } else if (token == "seldepth" || token == "nps") {
            t++;
        } else if (token == "score") {
            const string& scoreType = tokens[t++];
            if (scoreType == "cp") {
                cpValue = strToInt(tokens[t++]);
            } else if (scoreType == "mate") {
                forcedMate = true;
                mateInMoves = strToInt(tokens[t++]);
            }
            const string& nextToken = tokens[t];
            if (nextToken == "lowerbound") {
                lowerBound = true;
                t++;
            } else if (nextToken == "upperbound") {
                upperBound = true;
                t++;
            }
        } else if (token == "multipv") {
            variation = strToInt(tokens[t++]);
        } else if (token == "nodes") {
            nodes = strToInt(tokens[t++]);
        } else if (token == "pv") {
            // The remaining tokens are the moves in the principal variation.
            moves.assign(tokens.begin() + t, tokens.end());
            break;
        } else if (token == "time") {
            time = tokens[t++];
        }
    }
}
