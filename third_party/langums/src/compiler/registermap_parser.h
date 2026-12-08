#ifndef __LANGUMS_REGISTERMAP_PARSER
#define __LANGUMS_REGISTERMAP_PARSER

#include <vector>
#include "triggerbuilder.h"

namespace LangUMS
{

    class RegistermapParserException : public std::runtime_error
    {
        public:
        RegistermapParserException(const char* error) : std::runtime_error(error) {}
        RegistermapParserException(const std::string& error) : std::runtime_error(error) {}
    };

    class RegistermapParser
    {
        public:
        std::vector<RegisterDef> Parse(const std::string& input);

        private:
        void ProcessLine(const std::string& line, std::vector<RegisterDef>& output, int lineNumber);
    };

}

#endif
