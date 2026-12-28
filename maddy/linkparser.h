/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <string>
#include <regex>

#include "maddy/lineparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * LinkParser
 *
 * Has to be used after the `ImageParser`.
 *
 * @class
 */
class LinkParser : public LineParser
{
public:
  /**
   * Parse
   *
   * From Markdown: `[text](http://example.com)`
   *
   * To HTML: `<a href="http://example.com">text</a>`
   *
   * @method
   * @param {std::string&} line The line to interpret
   * @return {void}
   */
  void
  Parse(std::string& line) override
  {
    // The address can have pairs of parentheses, but ends at the one that closes it
    static std::regex re(R"(\[([^\]]*)\]\(([^()]*(?:\([^()]*\)[^()]*)*)\))");
    static std::string replacement = "<a href=\"$2\">$1</a>";

    line = std::regex_replace(line, re, replacement);
  }
}; // class LinkParser

// -----------------------------------------------------------------------------

} // namespace maddy
