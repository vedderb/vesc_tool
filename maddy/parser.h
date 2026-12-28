/*
 * This project is licensed under the MIT license. For more information see the
 * LICENSE file.
 */
#pragma once

// -----------------------------------------------------------------------------

#include <memory>
#include <functional>
#include <string>
#include <vector>
#include <QDebug>

#include "maddy/parserconfig.h"

// BlockParser
#include "maddy/checklistparser.h"
#include "maddy/codeblockparser.h"
#include "maddy/headlineparser.h"
#include "maddy/horizontallineparser.h"
#include "maddy/htmlparser.h"
#include "maddy/latexblockparser.h"
#include "maddy/orderedlistparser.h"
#include "maddy/paragraphparser.h"
#include "maddy/quoteparser.h"
#include "maddy/tableparser.h"
#include "maddy/unorderedlistparser.h"

// LineParser
#include "maddy/breaklineparser.h"
#include "maddy/emphasizedparser.h"
#include "maddy/imageparser.h"
#include "maddy/inlinecodeparser.h"
#include "maddy/italicparser.h"
#include "maddy/linkparser.h"
#include "maddy/strikethroughparser.h"
#include "maddy/strongparser.h"

// -----------------------------------------------------------------------------

namespace maddy {

// -----------------------------------------------------------------------------

/**
 * Parser
 *
 * Transforms Markdown to HTML
 *
 * @class
 */
class Parser
{
public:
  /**
   * Version info
   *
   * Check https://github.com/progsource/maddy/blob/master/CHANGELOG.md
   * for the changelog.
  */
  static const std::string& version() { static const std::string v = "1.3.0"; return v; }

  /**
   * ctor
   *
   * Initializes all `LineParser`
   *
   * @method
   */
  Parser(std::shared_ptr<ParserConfig> config = nullptr)
    : config(config)
  {
    // deprecated backward compatibility
    // will be removed in 1.4.0 latest including the booleans
    if (this->config && !this->config->isEmphasizedParserEnabled)
    {
      this->config->enabledParsers &= ~maddy::types::EMPHASIZED_PARSER;
    }
    if (this->config && !this->config->isHTMLWrappedInParagraph)
    {
      this->config->enabledParsers |= maddy::types::HTML_PARSER;
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::BREAKLINE_PARSER) != 0
    )
    {
      this->breakLineParser = std::make_shared<BreakLineParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::EMPHASIZED_PARSER) != 0
    )
    {
      this->emphasizedParser = std::make_shared<EmphasizedParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::IMAGE_PARSER) != 0
    )
    {
      this->imageParser = std::make_shared<ImageParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::INLINE_CODE_PARSER) != 0
    )
    {
      this->inlineCodeParser = std::make_shared<InlineCodeParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::ITALIC_PARSER) != 0
    )
    {
      this->italicParser = std::make_shared<ItalicParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::LINK_PARSER) != 0
    )
    {
      this->linkParser = std::make_shared<LinkParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::STRIKETHROUGH_PARSER) != 0
    )
    {
      this->strikeThroughParser = std::make_shared<StrikeThroughParser>();
    }

    if (
      !this->config ||
      (this->config->enabledParsers & maddy::types::STRONG_PARSER) != 0
    )
    {
      this->strongParser = std::make_shared<StrongParser>();
    }
  }

  /**
   * Parse
   *
   * @method
   * @param {const std::istream&} markdown
   * @return {std::string} HTML
   */
  std::string
  Parse(std::istream& markdown) const
  {
    std::string result = "";
    std::shared_ptr<BlockParser> currentBlockParser = nullptr;

    for (std::string line: joinLines(markdown)) {
        bool reparse = true;

        while (reparse) {
            reparse = false;

            if (!currentBlockParser)
            {
                currentBlockParser = getBlockParserForLine(line);
            }

            if (currentBlockParser)
            {
                currentBlockParser->AddLine(line);

                if (currentBlockParser->IsFinished())
                {
                    result += currentBlockParser->GetResult().str();

                    if (!currentBlockParser->GetReparseLine().empty()) {
                        reparse = true;
                        line = currentBlockParser->GetReparseLine();
                    }

                    currentBlockParser = nullptr;
                }
            }
        }
    }

    // make sure, that all parsers are finished
    if (currentBlockParser)
    {
      std::string emptyLine = "";
      currentBlockParser->AddLine(emptyLine);
      if (currentBlockParser->IsFinished())
      {
        result += currentBlockParser->GetResult().str();
        currentBlockParser = nullptr;
      }
    }

    return result;
  }

private:
  std::shared_ptr<ParserConfig> config;
  std::shared_ptr<BreakLineParser> breakLineParser;
  std::shared_ptr<EmphasizedParser> emphasizedParser;
  std::shared_ptr<ImageParser> imageParser;
  std::shared_ptr<InlineCodeParser> inlineCodeParser;
  std::shared_ptr<ItalicParser> italicParser;
  std::shared_ptr<LinkParser> linkParser;
  std::shared_ptr<StrikeThroughParser> strikeThroughParser;
  std::shared_ptr<StrongParser> strongParser;

  // The text of a paragraph or of an item in a list can go on in the next lines. They become one line, as bold text or a
  // link can start in one and end in the next.
  std::vector<std::string>
  joinLines(std::istream& markdown) const
  {
    std::vector<std::string> res;
    bool isInCode = false;
    bool isText = false;
    bool isInBlock = false;

    for (std::string line; std::getline(markdown, line);)
    {
      if (!line.empty() && line.back() == '\r')
      {
        line.pop_back();
      }
      const size_t start = line.find_first_not_of(" \t");
      const std::string text = start == std::string::npos ? "" : line.substr(start);

      if (isInCode || maddy::CodeBlockParser::IsStartingLine(line))
      {
        isInCode = !isInCode || text.substr(0, text.find_last_not_of(" \t") + 1) != "```";
        isText = isInBlock = false;
      }
      else if (text.empty())
      {
        line = "";
        isText = isInBlock = false;
      }
      else if (maddy::OrderedListParser::IsStartingLine(text) || maddy::UnorderedListParser::IsStartingLine(text))
      {
        isText = true;
        isInBlock = false;
      }
      else if (maddy::HeadlineParser::IsStartingLine(text) || maddy::HorizontalLineParser::IsStartingLine(text))
      {
        isText = isInBlock = false;
      }
      else if (maddy::QuoteParser::IsStartingLine(text) || maddy::TableParser::IsStartingLine(text) ||
               maddy::HtmlParser::IsStartingLine(text))
      {
        // They go on until the next empty line
        isText = false;
        isInBlock = true;
      }
      else if (isText)
      {
        // Two spaces at the end are a line break
        std::string& last = res.back();
        const size_t end = last.find_last_not_of(" \t") + 1;
        last = last.substr(0, end) + (last.size() >= end + 2 ? "<br>" : " ") + text;
        continue;
      }
      else
      {
        isText = !isInBlock;
      }
      res.push_back(line);
    }
    return res;
  }

  // block parser have to run before
  void
  runLineParser(std::string& line) const
  {
    // Code, the tags with their links and characters after a backslash are not markup. They are replaced by a number
    // between two characters that are not in text while the rest is parsed.
    std::vector<std::string> kept;
    auto keep = [&kept](const std::string& html)
    {
      kept.push_back(html);
      return "\x01" + std::to_string(kept.size() - 1) + "\x02";
    };

    std::string text;
    for (size_t i = 0;i < line.size();i++)
    {
      const size_t codeEnd = line[i] == '`' && this->inlineCodeParser ? line.find('`', i + 1) : std::string::npos;
      if (codeEnd != std::string::npos)
      {
        std::string code = line.substr(i, codeEnd + 1 - i);
        static std::regex lessThan("<");
        code = std::regex_replace(code, lessThan, "&lt;");
        this->inlineCodeParser->Parse(code);
        text += keep(code);
        i = codeEnd;
      }
      else if (line[i] == '\\' && i + 1 < line.size() &&
               std::string("\\`*_{}[]()<>#+-.!|~&").find(line[i + 1]) != std::string::npos)
      {
        i++;
        text += keep(line[i] == '<' ? "&lt;" : line[i] == '&' ? "&amp;" : std::string(1, line[i]));
      }
      else
      {
        text += line[i];
      }
    }
    line = text;

    // A < that does not start a tag is text, as in (<= a b), and would otherwise swallow the markup after it
    static std::regex bareLessThan(R"(<(?![A-Za-z/!]))");
    line = std::regex_replace(line, bareLessThan, "&lt;");

    // Attention! ImageParser has to be before LinkParser
    if (this->imageParser)
    {
      this->imageParser->Parse(line);
    }

    if (this->linkParser)
    {
      this->linkParser->Parse(line);
    }

    text.clear();
    for (size_t i = 0;i < line.size();i++)
    {
      const size_t tagEnd = line[i] == '<' ? line.find('>', i) : std::string::npos;
      if (tagEnd != std::string::npos)
      {
        text += keep(line.substr(i, tagEnd + 1 - i));
        i = tagEnd;
      }
      else
      {
        text += line[i];
      }
    }
    line = text;

    // Attention! StrongParser has to be before EmphasizedParser
    if (this->strongParser)
    {
      this->strongParser->Parse(line);
    }

    if (this->emphasizedParser)
    {
      this->emphasizedParser->Parse(line);
    }

    if (this->strikeThroughParser)
    {
      this->strikeThroughParser->Parse(line);
    }

    if (this->italicParser)
    {
      this->italicParser->Parse(line);
    }

    if (this->breakLineParser)
    {
      this->breakLineParser->Parse(line);
    }

    // The last ones first, as a link can have code in it
    for (size_t i = kept.size();i-- > 0;)
    {
      const std::string id = "\x01" + std::to_string(i) + "\x02";
      const size_t pos = line.find(id);
      if (pos != std::string::npos)
      {
        line.replace(pos, id.size(), kept[i]);
      }
    }
  }

  std::shared_ptr<BlockParser>
  getBlockParserForLine(const std::string& line) const
  {
    std::shared_ptr<BlockParser> parser;

    if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::CODE_BLOCK_PARSER) != 0
      ) &&
      maddy::CodeBlockParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::CodeBlockParser>(
        nullptr,
        nullptr
      );
    }
    else if (
      this->config &&
      (this->config->enabledParsers & maddy::types::LATEX_BLOCK_PARSER) != 0 &&
      maddy::LatexBlockParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<LatexBlockParser>(
        nullptr,
        nullptr
      );
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::HEADLINE_PARSER) != 0
      ) &&
      maddy::HeadlineParser::IsStartingLine(line)
    )
    {
      if (!this->config || this->config->isHeadlineInlineParsingEnabled)
      {
        parser = std::make_shared<maddy::HeadlineParser>(
          [this](std::string& line){ this->runLineParser(line); },
          nullptr,
          true
        );
      }
      else
      {
        parser = std::make_shared<maddy::HeadlineParser>(
          nullptr,
          nullptr,
          false
        );
      }
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::HORIZONTAL_LINE_PARSER) != 0
      ) &&
      maddy::HorizontalLineParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::HorizontalLineParser>(
        nullptr,
        nullptr
      );
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::QUOTE_PARSER) != 0
      ) &&
      maddy::QuoteParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::QuoteParser>(
        [this](std::string& line){ this->runLineParser(line); },
        [this](const std::string& line){ return this->getBlockParserForLine(line); }
      );
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::TABLE_PARSER) != 0
      ) &&
      maddy::TableParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::TableParser>(
        [this](std::string& line){ this->runLineParser(line); },
        nullptr
      );
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::CHECKLIST_PARSER) != 0
      ) &&
      maddy::ChecklistParser::IsStartingLine(line)
    )
    {
      parser = this->createChecklistParser();
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::ORDERED_LIST_PARSER) != 0
      ) &&
      maddy::OrderedListParser::IsStartingLine(line)
    )
    {
      parser = this->createOrderedListParser();
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::UNORDERED_LIST_PARSER) != 0
      ) &&
      maddy::UnorderedListParser::IsStartingLine(line)
    )
    {
      parser = this->createUnorderedListParser();
    }
    else if (
      this->config &&
      (this->config->enabledParsers & maddy::types::HTML_PARSER) != 0 &&
      maddy::HtmlParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::HtmlParser>(nullptr, nullptr);
    }
    else if (
      maddy::ParagraphParser::IsStartingLine(line)
    )
    {
      parser = std::make_shared<maddy::ParagraphParser>(
        [this](std::string& line){ this->runLineParser(line); },
        nullptr,
        (!this->config || (this->config->enabledParsers & maddy::types::PARAGRAPH_PARSER) != 0)
      );
    }

    return parser;
  }

  std::shared_ptr<BlockParser>
  createChecklistParser() const
  {
    return std::make_shared<maddy::ChecklistParser>(
      [this](std::string& line){ this->runLineParser(line); },
      [this](const std::string& line)
      {
        std::shared_ptr<BlockParser> parser;

        if (
          (
            !this->config ||
            (this->config->enabledParsers & maddy::types::CHECKLIST_PARSER) != 0
          ) &&
          maddy::ChecklistParser::IsStartingLine(line)
        )
        {
          parser = this->createChecklistParser();
        }

        return parser;
      }
    );
  }

  std::shared_ptr<BlockParser>
  createOrderedListParser() const
  {
    return std::make_shared<maddy::OrderedListParser>(
      [this](std::string& line){ this->runLineParser(line); },
      [this](const std::string& line){ return this->getBlockParserInList(line); }
    );
  }

  std::shared_ptr<BlockParser>
  createUnorderedListParser() const
  {
    return std::make_shared<maddy::UnorderedListParser>(
      [this](std::string& line){ this->runLineParser(line); },
      [this](const std::string& line){ return this->getBlockParserInList(line); }
    );
  }

  std::shared_ptr<BlockParser>
  getBlockParserInList(const std::string& line) const
  {
    if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::ORDERED_LIST_PARSER) != 0
      ) &&
      maddy::OrderedListParser::IsStartingLine(line)
    )
    {
      return this->createOrderedListParser();
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::UNORDERED_LIST_PARSER) != 0
      ) &&
      maddy::UnorderedListParser::IsStartingLine(line)
    )
    {
      return this->createUnorderedListParser();
    }
    else if (
      (
        !this->config ||
        (this->config->enabledParsers & maddy::types::CODE_BLOCK_PARSER) != 0
      ) &&
      maddy::CodeBlockParser::IsStartingLine(line)
    )
    {
      return std::make_shared<maddy::CodeBlockParser>(nullptr, nullptr);
    }

    return nullptr;
  }
}; // class Parser

// -----------------------------------------------------------------------------

} // namespace maddy
