/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <cctype>
#include <functional>
#include <string>

#include "maddy/listparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * OrderedListParser
 *
 * @class
 */
class OrderedListParser : public ListParser
{
public:
  OrderedListParser(
    std::function<void(std::string&)> parseLineCallback,
    std::function<std::shared_ptr<BlockParser>(const std::string& line)> getBlockParserForLineCallback
  )
    : ListParser("ol", parseLineCallback, getBlockParserForLineCallback)
  {}

  // An ordered list starts with a number and a point. There can be spaces before it.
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
    size_t digits = 0;
    while (digits < text.size() && std::isdigit(static_cast<unsigned char>(text[digits])))
    {
      digits++;
    }
    const size_t end = text.find_first_not_of(" \t", digits + 1);
    return digits > 0 && digits < 10 && text.compare(digits, 2, ". ") == 0 && end != std::string::npos ? end : 0;
  }
}; // class OrderedListParser

// -----------------------------------------------------------------------------

} // namespace maddy
