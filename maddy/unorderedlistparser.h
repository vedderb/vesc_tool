/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <functional>
#include <string>

#include "maddy/listparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * UnorderedListParser
 *
 * @class
 */
class UnorderedListParser : public ListParser
{
public:
  UnorderedListParser(
    std::function<void(std::string&)> parseLineCallback,
    std::function<std::shared_ptr<BlockParser>(const std::string& line)> getBlockParserForLineCallback
  )
    : ListParser("ul", parseLineCallback, getBlockParserForLineCallback)
  {}

  // An unordered list starts with `* `, `- ` or `+ `. There can be spaces before it.
  static bool
  IsStartingLine(const std::string& line)
  {
    const size_t start = line.find_first_not_of(" \t");
    return start != std::string::npos && marker(line.substr(start)) > 0;
  }

protected:
  size_t
  markerLength(const std::string& text) const override
  {
    return marker(text);
  }

private:
  static size_t
  marker(const std::string& text)
  {
    const size_t end = text.find_first_not_of(" \t", 1);
    return text.find_first_of("+*-") == 0 && end != std::string::npos && end > 1 ? end : 0;
  }
}; // class UnorderedListParser

// -----------------------------------------------------------------------------

} // namespace maddy
