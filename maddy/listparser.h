/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <functional>
#include <string>

#include "maddy/blockparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * ListParser
 *
 * What ordered and unordered lists have in common. The parser joins the lines of a text before, so each line here starts
 * an item or a block, or is a part of code.
 *
 * @class
 */
class ListParser : public BlockParser
{
public:
  ListParser(
    const std::string& tag,
    std::function<void(std::string&)> parseLineCallback,
    std::function<std::shared_ptr<BlockParser>(const std::string& line)> getBlockParserForLineCallback
  )
    : BlockParser(parseLineCallback, getBlockParserForLineCallback)
    , tag(tag)
  {}

  bool
  IsFinished() const override
  {
    return this->isFinished;
  }

protected:
  // The length of the start of the item, such as "- " or "12. ", without the spaces before it. 0 if there is none.
  virtual size_t markerLength(const std::string& text) const = 0;

  bool
  isInlineBlockAllowed() const override
  {
    return true;
  }

  bool
  isLineParserAllowed() const override
  {
    return true;
  }

  void
  parseBlock(std::string& line) override
  {
    const uint32_t width = getIndentationWidth(line);
    const std::string itemEnd = "</li>";
    const std::string listEnd = itemEnd + "</" + this->tag + ">";

    if (!this->isStarted)
    {
      // A list goes on with its number after an empty line
      const std::string text = line.substr(width);
      const int number = std::atoi(text.c_str());
      const bool isNumber = markerLength(text) > 2 && std::isdigit(static_cast<unsigned char>(text[0]));
      line = "<" + this->tag + (isNumber && number != 1 ? " start=\"" + std::to_string(number) + "\"" : "") + "><li>" +
          text.substr(markerLength(text));
      this->indentation = width;
      this->isStarted = true;
      return;
    }

    if (this->IsInCode() || (width >= this->indentation + 2 && width < line.size()))
    {
      // As much as the first line of the block in this item has
      if (!this->childParser)
      {
        this->childIndentation = width;
      }
      line = line.substr(std::min(width, this->childIndentation));
      return;
    }

    // The list that this one is in goes on or ends
    if (line.compare(0, itemEnd.size(), itemEnd) == 0)
    {
      line = listEnd + line;
      this->isFinished = true;
      return;
    }

    const std::string text = line.substr(width);
    const size_t length = markerLength(text);
    if (length > 0)
    {
      line = itemEnd + "<li>" + text.substr(length);
      return;
    }

    this->reparseLine = text.empty() ? "" : line;
    line = listEnd;
    this->isFinished = true;
  }

private:
  std::string tag;
  bool isStarted = false;
  bool isFinished = false;
  uint32_t indentation = 0;
  uint32_t childIndentation = 0;
}; // class ListParser

// -----------------------------------------------------------------------------

} // namespace maddy
