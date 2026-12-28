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

#ifndef ENGINE_H
#define ENGINE_H


#include <iostream>
#ifdef __unix__
#include <stdio.h>
#include <unistd.h>
#else
#include "stdafx.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <chrono>
#include <string>
#include <map>

using namespace std;

class Engine {
    using Clock = std::chrono::steady_clock;

public:

    Engine(const string& engineName) {
        if (!startEngine(engineName)) {
            throw -1;
        }
    }

    virtual ~Engine() {
    }

    string getResponse(bool& eof);
    void clearHash(void);
    void go(void);
    void stop(void);
    bool initEngine(int variations, const map<string, string>& options);
    void quitEngine(void);
    void searchMoves(const string& moves);
    void setPosition(const string& moves, const string& fenstring);
    bool setChess960(bool enabled);
    bool startNewGame(void);

private:
    bool startEngine(const string& engineName);
    void send(const string& command);
    void setOption(const string& name, const string& value);
    void readOption(std::istream& response);
    bool waitForResponse(const char *expected, bool collectOptions = false);
    string getResponse(bool& eof, Clock::time_point deadline);
    int readResponseChunk(char *chunk, int capacity, Clock::time_point deadline);

    // Keep the advertised spelling when matching option names case-insensitively.
    map<string, string> supportedOptions;
    bool chess960Enabled = false;
    string responseBuffer;
#ifdef __unix__
    // The PID of the engine process.
    pid_t enginePID;
    // Communication to and from the engine.
    FILE *toEngine, *fromEngine;
#else
    HANDLE writeToEngine;
    HANDLE readFromEngine;
    HANDLE hEngineMonitor;
#endif

};

#endif

