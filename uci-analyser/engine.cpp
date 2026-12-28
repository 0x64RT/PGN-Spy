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

#include "engine.h"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <sstream>

#include "utils.h"

#ifdef __unix__
#include <poll.h>
#else
#include <atomic>

static DWORD WINAPI monitorEngine(LPVOID engineProcess);
static std::atomic<bool> engineClosing(false);
static std::atomic<unsigned> responseCount(0);
static std::atomic<bool> waitingForResponse(false);

/*
 * Only the engine's end of each pipe should survive CreateProcess.
 */
static bool createEnginePipe(HANDLE& reader, HANDLE& writer, bool parentReads) {
    SECURITY_ATTRIBUTES security = { sizeof(SECURITY_ATTRIBUTES), NULL, TRUE };
    if (!CreatePipe(&reader, &writer, &security, 0)) {
        return false;
    }
    const HANDLE parentEnd = parentReads ? reader : writer;
    if (!SetHandleInformation(parentEnd, HANDLE_FLAG_INHERIT, 0)) {
        CloseHandle(reader);
        CloseHandle(writer);
        return false;
    }
    return true;
}
#endif

static string optionKey(string name) {
    for (char& ch : name) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return name;
}

void Engine::clearHash(void) {
    const auto option = supportedOptions.find("clear hash");
    if (option != supportedOptions.end()) {
        // Clear Hash is a UCI button and takes no value.
        send("setoption name " + option->second);
    }
}

void Engine::go(void) {
    send("go infinite");
}

void Engine::stop(void) {
    send("stop");
}

void Engine::setPosition(const string& moves, const string& fenstring) {
    string command = fenstring.empty() ? "position startpos" : "position fen " + fenstring;
    if (!moves.empty()) {
        command += " moves " + moves;
    }
    send(command);
}

void Engine::setOption(const string& name, const string& value) {
    const auto option = supportedOptions.find(optionKey(name));
    if (option != supportedOptions.end()) {
        send("setoption name " + option->second + " value " + value);
    }
}

bool Engine::setChess960(bool enabled) {
    if (chess960Enabled == enabled) {
        return true;
    }

    const auto option = supportedOptions.find("uci_chess960");
    if (option == supportedOptions.end()) {
        return false;
    }

    send("setoption name " + option->second + " value " + (enabled ? "true" : "false"));
    chess960Enabled = enabled;
    return true;
}

void Engine::searchMoves(const string& moves) {
    send("go infinite searchmoves " + moves);
}

/*
 * Collect the options the engine advertises before sending settings.
 */
bool Engine::initEngine(int variations, const map<string, string>& options) {
    send("uci");
    if (!waitForResponse("uciok", true)) {
        cerr << "The engine did not respond with uciok." << endl;
        return false;
    }

    setOption("UCI_AnalyseMode", "true");
    setOption("MultiPV", std::to_string(variations));
    for (const auto& option : options) {
        setOption(option.first, option.second);
    }
    return startNewGame();
}

/*
 * Synchronize after ucinewgame so the engine has finished resetting its state.
 */
bool Engine::startNewGame(void) {
    send("ucinewgame");
    send("isready");
    if (!waitForResponse("readyok")) {
        cerr << "The engine did not respond with readyok." << endl;
        return false;
    }
    return true;
}

void Engine::quitEngine(void) {
#ifndef __unix__
    engineClosing = true;
#endif
    send("quit");
#ifdef __unix__
    fclose(toEngine);
    fclose(fromEngine);
#else
    CloseHandle(writeToEngine);
    CloseHandle(readFromEngine);
    CloseHandle(hEngineMonitor);
#endif
}

void Engine::send(const string& command) {
#ifdef __unix__
    fprintf(toEngine, "%s\n", command.c_str());
    fflush(toEngine);
#else
    const string line = command + '\n';
    DWORD bytesWritten;
    WriteFile(writeToEngine, line.data(), static_cast<DWORD>(line.size()), &bytesWritten, NULL);
#endif
}

/*
 * Read the name from an "option name ... type ..." response.
 * Option names such as Clear Hash can contain spaces.
 */
void Engine::readOption(std::istream& response) {
    string token;
    if (!(response >> token) || token != "name") {
        return;
    }

    string name;
    while (response >> token && token != "type") {
        if (!name.empty()) {
            name += ' ';
        }
        name += token;
    }
    if (!name.empty() && token == "type") {
        supportedOptions[optionKey(name)] = name;
    }
}

/*
 * Ignore diagnostics while waiting for uciok or readyok. Use one deadline for
 * the complete exchange so repeated diagnostics cannot prolong the wait.
 */
bool Engine::waitForResponse(const char *expected, bool collectOptions) {
    const auto deadline = Clock::now() + std::chrono::seconds(30);
    bool eof = false;
    while (Clock::now() < deadline) {
        istringstream response(getResponse(eof, deadline));
        if (eof) {
            break;
        }

        string token;
        response >> token;
        if (token == expected) {
            return true;
        }
        if (collectOptions && token == "option") {
            readOption(response);
        }
    }
    return false;
}

string Engine::getResponse(bool& eof) {
    return getResponse(eof, Clock::time_point::max());
}

/*
 * A pipe read can return part of a line or several lines at once. Keep unread
 * bytes for the next call and accept both Unix and Windows line endings.
 */
string Engine::getResponse(bool& eof, Clock::time_point deadline) {
    eof = false;
    while (Clock::now() < deadline) {
        const auto lineEnd = responseBuffer.find_first_of("\r\n");
        if (lineEnd != string::npos) {
            string line = responseBuffer.substr(0, lineEnd);
            responseBuffer.erase(0, lineEnd + 1);
            if (!line.empty()) {
                return line;
            }
            continue;
        }

        char chunk[4096];
        const int bytesRead = readResponseChunk(chunk, sizeof(chunk), deadline);
        if (bytesRead <= 0) {
            break;
        }
        responseBuffer.append(chunk, bytesRead);
    }
    eof = true;
    return "";
}

/*
 * Read from the engine's pipe. Only handshake reads have a deadline.
 */
int Engine::readResponseChunk(char *chunk, int capacity, Clock::time_point deadline) {
#ifdef __unix__
    const int engineOutput = fileno(fromEngine);
    if (deadline != Clock::time_point::max()) {
        const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
            deadline - Clock::now()).count();
        pollfd pipe = { engineOutput, POLLIN, 0 };
        if (remaining <= 0 || poll(&pipe, 1, static_cast<int>(remaining)) <= 0) {
            return 0;
        }
    }
    return static_cast<int>(read(engineOutput, chunk, capacity));
#else
    if (deadline != Clock::time_point::max()) {
        // Anonymous pipes are blocking. Check for input before calling ReadFile.
        DWORD available = 0;
        while (Clock::now() < deadline &&
               PeekNamedPipe(readFromEngine, NULL, 0, NULL, &available, NULL) &&
               available == 0) {
            Sleep(10);
        }
        if (available == 0) {
            return 0;
        }
    }

    DWORD bytesRead = 0;
    waitingForResponse = true;
    const BOOL success = ReadFile(readFromEngine, chunk, capacity, &bytesRead, NULL);
    ++responseCount;
    waitingForResponse = false;
    return success ? static_cast<int>(bytesRead) : 0;
#endif
}

#ifdef __unix__
// The unix part of startEngine method is a version of the following:
// http://stackoverflow.com/questions/478898/how-to-execute-a-command-and-get-output-of-command-within-c

// The low-level file descriptor numbers.
#define READFD 0
#define WRITEFD 1
#endif

/*
 * Start the given engine.
 */
bool Engine::startEngine(const string& engineName) {
#if __unix__
    int parentToChild[2];
    int childToParent[2];
    string dataReadFromChild;

    ASSERT_IS(0, pipe(parentToChild));
    ASSERT_IS(0, pipe(childToParent));

    switch (enginePID = fork()) {
        case -1:
            FAIL("Fork failed");
            return false;

        case 0: /* Child */
            ASSERT_NOT(-1, dup2(parentToChild[ READFD ], STDIN_FILENO));
            ASSERT_NOT(-1, dup2(childToParent[ WRITEFD ], STDOUT_FILENO));
            //ASSERT_NOT(-1, dup2( childToParent[ WRITEFD ], STDERR_FILENO ) );
            ASSERT_IS(0, close(parentToChild [ WRITEFD ]));
            ASSERT_IS(0, close(childToParent [ READFD ]));

            execlp(engineName.c_str(), engineName.c_str(), (char *) NULL);

            cerr << "Failed to start the engine: " << engineName << endl;
            close(parentToChild[READFD]);
            close(childToParent[WRITEFD]);
            exit(-1);
            return false;

        default: /* Parent */
            ASSERT_IS(0, close(parentToChild [ READFD ]));
            ASSERT_IS(0, close(childToParent [ WRITEFD ]));

            // Set up FILE * wrappers for the file descriptors.
            fromEngine = fdopen(childToParent[READFD], "r");
            toEngine = fdopen(parentToChild[WRITEFD], "w");

            ASSERT_NOT(NULL, fromEngine);
            ASSERT_NOT(NULL, toEngine);
            return true;
    }
#else
    HANDLE childOutput;
    HANDLE childInput;
    if (!createEnginePipe(readFromEngine, childOutput, true)) {
        cerr << "Failed to create the pipe for reading from the engine." << endl;
        return false;
    }
    if (!createEnginePipe(childInput, writeToEngine, false)) {
        CloseHandle(readFromEngine);
        CloseHandle(childOutput);
        cerr << "Failed to create the pipe for writing to the engine." << endl;
        return false;
    }

    STARTUPINFOA startup = {};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = childInput;
    startup.hStdOutput = childOutput;
    startup.hStdError = childOutput;

    // Quote the executable path so engines can be installed in paths with spaces.
    string commandLine = "\"" + engineName + "\"";
    PROCESS_INFORMATION process = {};
    const BOOL started = CreateProcessA(NULL, &commandLine[0], NULL, NULL, TRUE, 0,
        NULL, NULL, &startup, &process);
    const DWORD launchError = started ? ERROR_SUCCESS : GetLastError();

    // The parent must release both child handles so a stopped engine produces EOF.
    CloseHandle(childInput);
    CloseHandle(childOutput);

    if (!started) {
        CloseHandle(readFromEngine);
        CloseHandle(writeToEngine);
        cerr << "Failed to create the process: " << engineName
             << " (Windows error " << launchError << ")." << endl;
        return false;
    }

    CloseHandle(process.hThread);
    hEngineMonitor = CreateThread(NULL, 0, monitorEngine, process.hProcess, 0, NULL);
    if (!hEngineMonitor) {
        TerminateProcess(process.hProcess, 1);
        CloseHandle(process.hProcess);
        CloseHandle(readFromEngine);
        CloseHandle(writeToEngine);
        cerr << "Failed to start the engine monitor." << endl;
        return false;
    }
    return true;
#endif
}

#ifndef __unix__
/*
 * Watch for engine exits and stalled reads. The GUI sends "cancel" on stdin.
 */
static DWORD WINAPI monitorEngine(LPVOID engineProcess) {
    const DWORD pollIntervalMs = 5000;
    const int maxIdlePolls = 20;
    unsigned previousCount = 0;
    int idlePolls = 0;
    const HANDLE analyserInput = GetStdHandle(STD_INPUT_HANDLE);

    while (!engineClosing) {
        if (WaitForSingleObject(engineProcess, pollIntervalMs) == WAIT_OBJECT_0) {
            // Give the analyser time to handle EOF and close normally.
            Sleep(2000);
            break;
        }
        if (engineClosing) {
            break;
        }

        const unsigned currentCount = responseCount.load();
        if (waitingForResponse && currentCount == previousCount) {
            if (++idlePolls > maxIdlePolls) {
                TerminateProcess(engineProcess, 1);
                break;
            }
        } else {
            idlePolls = 0;
        }
        previousCount = currentCount;

        DWORD available = 0;
        if (PeekNamedPipe(analyserInput, NULL, 0, NULL, &available, NULL) && available > 0) {
            char command[501] = {};
            const DWORD capacity = sizeof(command) - 1;
            const DWORD toRead = available < capacity ? available : capacity;
            DWORD bytesRead = 0;
            if (ReadFile(analyserInput, command, toRead, &bytesRead, NULL) &&
                strstr(command, "cancel") != NULL) {
                TerminateProcess(engineProcess, 0);
                ExitProcess(0);
            }
        }
    }

    CloseHandle(engineProcess);
    if (!engineClosing) {
        ExitProcess(1);
    }
    return 0;
}
#endif
