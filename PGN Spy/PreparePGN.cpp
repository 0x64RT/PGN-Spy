#ifdef _MSC_VER
#include "stdafx.h"
#endif
#include "PreparePGN.h"
#include "../uci-analyser/pgn-variant.h"

#include <istream>
#include <ostream>
#include <sstream>

namespace {

// Read the entire tag, including any escaped quotes or brackets in its value.
std::string ReadTag(std::istream& input)
{
   std::string text = "[";
   bool quoted = false;
   char ch;
   while (input.get(ch))
   {
      text += ch;
      if (quoted && ch == '\\' && input.get(ch))
         text += ch;
      else if (ch == '"')
         quoted = !quoted;
      else if (!quoted && ch == ']')
         break;
      else if (quoted && (ch == '\n' || ch == '\r'))
         break;
   }
   return text;
}

bool HasNonstandardCastlingFiles(const std::string& fen)
{
   std::istringstream fields(fen);
   std::string board, side, rights;
   fields >> board >> side >> rights;
   return rights.find_first_of("BCDEFGbcdefg") != std::string::npos;
}

struct Header
{
   std::string text;
   std::string event;
   std::string fen;
   bool hasVariant = false;

   void AddTag(const std::string& raw)
   {
      const auto tag = pgn::parseTag(raw);
      if (tag.name == "Variant")
      {
         hasVariant = true;
         if (pgn::parseVariant(tag.value) == pgn::Variant::Chess960)
         {
            // pgn-extract requires a spelling it recognises to emit UCI castling.
            text += "[Variant \"Chess960\"]";
            return;
         }
      }
      else if (tag.name == "FEN")
         fen = tag.value;
      else if (tag.name == "Event")
         event = tag.value;
      text += raw;
   }

   void Write(std::ostream& output, bool untaggedChess960) const
   {
      // Some Chess.com exports also identify Chess960 in the event.
      if (!hasVariant &&
          (event == "Live Chess - Chess960" || event == "Daily Chess - Chess960" ||
           HasNonstandardCastlingFiles(fen) || (untaggedChess960 && !fen.empty())))
      {
         output << "[Variant \"Chess960\"]\n";
      }
      output << text;
   }
};

}

bool PreparePGN(std::istream& input, std::ostream& output, bool untaggedChess960)
{
   // Strip an optional UTF-8 BOM before the first PGN token.
   if (input.peek() == 0xef)
   {
      char prefix[3];
      input.read(prefix, sizeof(prefix));
      const std::string bytes(prefix, static_cast<size_t>(input.gcount()));
      if (bytes != "\xef\xbb\xbf")
         output << bytes;
   }

   Header header;
   bool inBraceComment = false;
   bool inLineComment = false;
   bool atLineStart = true;
   char ch;
   while (input.get(ch) && output)
   {
      if (!inBraceComment && !inLineComment && ch == '[')
      {
         header.AddTag(ReadTag(input));
      }
      else
      {
         if (!inBraceComment && !inLineComment && ch == '{')
            inBraceComment = true;
         if (!inBraceComment && (ch == ';' || (ch == '%' && atLineStart)))
            inLineComment = true;

         if (!header.text.empty() &&
             (inBraceComment || inLineComment || std::isspace(static_cast<unsigned char>(ch))))
         {
            header.text += ch;
         }
         else
         {
            if (!header.text.empty())
            {
               header.Write(output, untaggedChess960);
               header = {};
            }
            output.put(ch);
         }

         if (ch == '}' && !inLineComment)
            inBraceComment = false;
         if (ch == '\n' || ch == '\r')
            inLineComment = false;
      }
      atLineStart = ch == '\n' || ch == '\r';
   }
   if (!header.text.empty())
      header.Write(output, untaggedChess960);
   return input.eof() && !input.bad() && static_cast<bool>(output.flush());
}
