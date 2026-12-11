#ifndef __LANGUMS_IR_EXCEPTIONS_H
#define __LANGUMS_IR_EXCEPTIONS_H

namespace LangUMS
{

    class IRCompilerException : public std::runtime_error
    {
        public:
        IRCompilerException(const char* error, IASTNode* node) : m_Node(node), std::runtime_error(error) {}

        IRCompilerException(const std::string& error, IASTNode* node) : m_Node(node), std::runtime_error(error) {}

        IASTNode* GetASTNode() const
        {
            return m_Node;
        }

        private:
        IASTNode* m_Node;
    };

}

#endif
