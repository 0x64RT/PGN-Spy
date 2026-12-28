# Makefile for a UCI-based analyser.
# Copyright (C) David J. Barnes 2013-2014
# d.j.barnes@kent.ac.uk
# http://www.cs.kent.ac.uk/~djb/
# Available from: http://www.cs.kent.ac.uk/~djb/chessplag/

CC=g++
CFLAGS=-c -g -Wall -O3 -D__unix__ -std=c++17
OBJS=analyse.o evaluation.o engine.o legal-moves.o utils.o
TARGET=analyse

.cpp.o:
	$(CC) $(CFLAGS) $< -o $@

$(TARGET) : $(OBJS)
	$(CC) -o $@ $(OBJS)

clean:
	rm -f $(OBJS) $(TARGET)

engine.o : engine.cpp engine.h
evaluation.o : evaluation.cpp evaluation.h utils.h
analyse.o : analyse.cpp engine.h evaluation.h legal-moves.h pgn-variant.h utils.h
legal-moves.o : legal-moves.cpp legal-moves.h third-party/chess-library/chess.hpp
utils.o : utils.cpp utils.h
