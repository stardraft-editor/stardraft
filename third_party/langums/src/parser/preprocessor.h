#ifndef __LANGUMS_PREPROCESSOR_H
#define __LANGUMS_PREPROCESSOR_H

#include <stdexcept>
#include <string>
#include <unordered_map>

namespace LangUMS
{

    class PreprocessorException : public std::runtime_error
    {
        public:
        PreprocessorException(const char* error) : std::runtime_error(error) {}
        PreprocessorException(const std::string& error) : std::runtime_error(error) {}
    };

    class Preprocessor
    {
        public:
        Preprocessor(const std::string& rootFolder) : m_RootFolder(rootFolder) {}

        const std::string& GetMapName() const
        {
            return m_MapName;
        }

        bool HasMapName() const
        {
            return m_HasMapName;
        }

        const std::string& GetOutMapName() const
        {
            return m_OutMapName;
        }

        bool HasOutMapName() const
        {
            return m_HasOutMapName;
        }

        std::string Process(const std::string& input);

        private:
        std::string ProcessLine(const std::string& line);

        std::unordered_map<std::string, std::string> m_Defines;
        std::string m_RootFolder;

        std::string m_MapName;
        bool m_HasMapName = false;

        std::string m_OutMapName;
        bool m_HasOutMapName = false;
    };

}

#endif
