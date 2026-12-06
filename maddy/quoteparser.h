/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <algorithm>
#include <functional>
#include <regex>
#include <string>

#include "maddy/blockparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * QuoteParser
 *
 * @class
 */
class QuoteParser : public BlockParser
{
public:
  /**
   * ctor
   *
   * @method
   * @param {std::function<void(std::string&)>} parseLineCallback
   * @param {std::function<std::shared_ptr<BlockParser>(const std::string& line)>} getBlockParserForLineCallback
   */
   QuoteParser(
    std::function<void(std::string&)> parseLineCallback,
    std::function<std::shared_ptr<BlockParser>(const std::string& line)> getBlockParserForLineCallback
  )
    : BlockParser(parseLineCallback, getBlockParserForLineCallback)
    , isStarted(false)
    , isFinished(false)
  {}

  /**
   * IsStartingLine
   *
   * A quote starts with `> `.
   *
   * @method
   * @param {const std::string&} line
   * @return {bool}
   */
  static bool
  IsStartingLine(const std::string& line)
  {
    static std::regex re(R"(^\>.*)");
    return std::regex_match(line, re);
  }

  /**
   * AddLine
   *
   * Adding a line which has to be parsed.
   *
   * @method
   * @param {std::string&} line
   * @return {void}
   */
  void
  AddLine(std::string& line) override
  {
    // Qt only draws borders on table cells, so quotes are a cell with a left border, like on GitHub.
    // A first line such as "> [!NOTE]" makes it a colored callout with a title.
    if (!this->isStarted)
    {
      static std::regex calloutRegex(R"(^>\s*\[!(NOTE|TIP|IMPORTANT|WARNING|CAUTION)\]\s*$)", std::regex::icase);
      std::smatch match;
      std::string type;
      if (std::regex_match(line, match, calloutRegex))
      {
        type = match[1].str();
        std::transform(type.begin(), type.end(), type.begin(), ::tolower);
        line = "<p><b>" + std::string(1, ::toupper(type[0])) + type.substr(1) + "</b></p>";
      }

      this->result << "<table width=\"100%\"><tr><td class=\"quote " << type << "\">";
      this->isStarted = true;

      if (!type.empty())
      {
        this->result << line;
        return;
      }
    }

    bool finish = false;
    if (line.empty())
    {
      finish = true;
    }

    this->parseBlock(line);

    if (this->isInlineBlockAllowed() && !this->childParser)
    {
      this->childParser = this->getBlockParserForLine(line);
    }

    if (this->childParser)
    {
      // A child that ends on a line it does not own hands it back for the next child
      std::string childLine = line;
      while (this->childParser)
      {
        this->childParser->AddLine(childLine);

        if (!this->childParser->IsFinished())
        {
          break;
        }

        this->result << this->childParser->GetResult().str();
        childLine = this->childParser->GetReparseLine();
        this->childParser = childLine.empty() ? nullptr : this->getBlockParserForLine(childLine);
      }

      if (finish)
      {
        this->result << "</td></tr></table>";
        this->isFinished = true;
      }

      return;
    }

    if (this->isLineParserAllowed())
    {
      this->parseLine(line);
    }

    if (finish)
    {
      this->result << "</td></tr></table>";
      this->isFinished = true;
    }

    this->result << line;
  }

  /**
   * IsFinished
   *
   * @method
   * @return {bool}
   */
  bool
  IsFinished() const override
  {
    return this->isFinished;
  }

protected:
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
    static std::regex lineRegexWithSpace(R"(^\> )");
    line = std::regex_replace(line, lineRegexWithSpace, "");
    static std::regex lineRegexWithoutSpace(R"(^\>)");
    line = std::regex_replace(line, lineRegexWithoutSpace, "");

    if (!line.empty())
    {
      line += " ";
    }
  }

private:
  bool isStarted;
  bool isFinished;
}; // class QuoteParser

// -----------------------------------------------------------------------------

} // namespace maddy
