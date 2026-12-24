/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <cctype>
#include <string>

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * LineParser
 *
 * @class
 */
class LineParser
{
public:
  /**
   * dtor
   *
   * @method
   */
  virtual ~LineParser() {}

  /**
   * Parse
   *
   * From Markdown to HTML
   *
   * @method
   * @param {std::string&} line The line to interpret
   * @return {void}
   */
  virtual void Parse(std::string& line) = 0;

protected:
  // Puts what is between two of the pattern in a tag. As on GitHub, there is no space on the inside of the pattern, so
  // that 2 * 3 * 4 stays, and an underscore in a word, such as SET_DUTY_REL, is a part of the word.
  static void
  wrap(std::string& line, const std::string& pattern, const std::string& tag)
  {
    const size_t len = pattern.size();
    auto isSpace = [&line](size_t i) { return i >= line.size() || line[i] == ' ' || line[i] == '\t'; };
    auto isWord = [&line](size_t i) { return i < line.size() && std::isalnum(static_cast<unsigned char>(line[i])); };
    const bool isUnderscore = pattern[0] == '_';

    size_t start = 0;
    while ((start = line.find(pattern, start)) != std::string::npos)
    {
      if (isSpace(start + len) || (isUnderscore && start > 0 && isWord(start - 1)))
      {
        start += len;
        continue;
      }

      size_t end = start + len;
      while ((end = line.find(pattern, end)) != std::string::npos &&
             (end == start + len || isSpace(end - 1) || (isUnderscore && isWord(end + len))))
      {
        end += len;
      }
      if (end == std::string::npos)
      {
        start += len;
        continue;
      }

      const std::string text = "<" + tag + ">" + line.substr(start + len, end - start - len) + "</" + tag + ">";
      line.replace(start, end + len - start, text);
      start += tag.size() + 2;
    }
  }
}; // class LineParser

// -----------------------------------------------------------------------------

} // namespace maddy
