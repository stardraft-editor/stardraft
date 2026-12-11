#include <sstream>

#include "../stringutil.h"

#include "preprocessor.h"

namespace LangUMS
{

    std::string Preprocessor::Process(const std::string& input)
    {
        std::istringstream iss(input);
        std::string output;

        for (std::string line; std::getline(iss, line); )
        {
            line = ProcessLine(line);
            output.append(line);
            output.append("\n");
        }

        return output;
    }

    std::string Preprocessor::ProcessLine(const std::string& line)
    {
        auto trimmed = trim(line);
        if (trimmed[0] == '#')
        {
            auto space = trimmed.find_first_of(' ');
            auto cmd = trimmed.substr(0, space);
            if (cmd == "#define")
            {
                trimmed = trim(trimmed.substr(space));
                space = trimmed.find_first_of(' ');
                auto key = trimmed.substr(0, space);
                auto value = trim(trimmed.substr(space));

                m_Defines.erase(key);
                m_Defines.insert(std::make_pair(key, value));
                return "";
            }
            else if (cmd == "#undef")
            {
                trimmed = trim(trimmed.substr(space));
                space = trimmed.find_first_of(' ');
                auto key = trimmed.substr(0, space);
                m_Defines.erase(key);
                return "";
            }
            else if (cmd == "#src" || cmd == "#dst")
            {
                // StarDraft: the map is the one being edited; the line is ignored.
                return "";
            }
            else if (cmd == "#include")
            {
                // StarDraft: a map's program never reads files from the disk.
                throw PreprocessorException("#include is not available in StarDraft");
            }
        }

        auto outLine = line;

        for (auto& pair : m_Defines)
        {
            auto& search = pair.first;
            auto& replace = pair.second;

            // StarDraft: whole words only, and not in a string ("..."): a #define of P does not change Player1.
            auto wordChar = [](char c) { return std::isalnum((unsigned char)c) != 0 || c == '_'; };
            std::string::size_type pos = 0;
            while ((pos = outLine.find(search, pos)) != std::string::npos)
            {
                auto quotes = 0;
                for (std::string::size_type k = 0; k < pos; k++)
                {
                    if (outLine[k] == '"')
                    {
                        quotes++;
                    }
                }

                auto end = pos + search.length();
                if ((pos > 0 && wordChar(outLine[pos - 1])) || (end < outLine.length() && wordChar(outLine[end])) || quotes % 2 == 1)
                {
                    pos = end;
                    continue;
                }

                outLine.replace(pos, search.length(), replace);
                pos += replace.length();
            }
        }

        auto commentStart = outLine.find("//");
        if (commentStart == std::string::npos)
        {
            return outLine;
        }

        return outLine.substr(0, commentStart);
    }

}
