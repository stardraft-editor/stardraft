#include "parser.h"
#include "preprocessor.h"
#include "template_instantiator.h"

namespace LangUMS
{

    std::unique_ptr<IASTNode> Parser::Parse(const std::string& input)
    {
        m_Buffer = input;
        m_CurrentChar = 0;

        auto unit = Unit();
        TemplateInstantiator templateInstantiator;
        templateInstantiator.Process(unit);
        return unit;
    }

    // StarDraft: afterValue: the token before is a value, so a '-' subtracts; else a '-' before a digit is the number's sign.
    ExpressionToken Parser::Token(bool afterValue)
    {
        auto c = Peek();

        if (c == '(')
        {
            Next();
            Whitespace();
            ExpressionToken token;
            token.m_Type = TokenType::LeftParenthesis;
            return token;
        }

        if (c == ')')
        {
            Next();
            Whitespace();
            ExpressionToken token;
            token.m_Type = TokenType::RightParenthesis;
            return token;
        }

        if (c == '[')
        {
            Next();
            Whitespace();
            ExpressionToken token;
            token.m_Type = TokenType::LeftSquareBracket;
            return token;
        }

        if (c == ']')
        {
            Next();
            Whitespace();
            ExpressionToken token;
            token.m_Type = TokenType::RightSquareBracket;
            return token;
        }

        if (IsDigit(c) || (!afterValue && c == '-' && IsDigit(Peek(1))) || PeekKeyword("0x"))
        {
            ExpressionToken token;
            token.m_Type = TokenType::NumberLiteral;
            token.m_NumberValue = NumberLiteral();
            return token;
        }

        if (c == '"')
        {
            ExpressionToken token;
            token.m_Type = TokenType::StringLiteral;
            token.m_Value = StringLiteral();
            return token;
        }

        if (IsOperator(c))
        {
            ExpressionToken token;
            token.m_Type = TokenType::Operator;
            token.m_OperatorType = Operator();
            return token;
        }

        if (c == ',')
        {
            ExpressionToken token;
            token.m_Type = TokenType::FunctionArgumentSeparator;
            Next();
            return token;
        }

        ExpressionToken token;
        token.m_Type = TokenType::Identifier;
        token.m_Value = Identifier();

        if (Peek() == '(')
        {
            token.m_Type = TokenType::FunctionName;
        }

        if (token.m_Value == "true" || token.m_Value == "false")
        {
            token.m_Type = TokenType::BooleanLiteral;
        }

        return token;
    }

    std::unique_ptr<IASTNode> Parser::Unit()
    {
        auto unit = std::make_unique<IASTNode>(m_CurrentChar, ASTNodeType::Unit);

        while (!EndOfStream())
        {
            Whitespace();

            if (EndOfStream())
            {
                break;
            }

            if (PeekKeyword("fn"))
            {
                auto i = 0;
                auto c = Peek(i);
                while (c != '(' && c != '<')
                {
                    i++;
                    c = Peek(i);
                }

                if (c == '(')
                {
                    unit->AddChild(FunctionDeclaration());
                }
                else if(c == '<')
                {
                    unit->AddChild(TemplateFunction());
                }
                else
                {
                    throw ParserException(m_CurrentChar, "Unexpected input");
                }
            }
            else if (PeekKeyword("global"))
            {
                unit->AddChild(GlobalVariableDeclaration());
            }
            else if (PeekKeyword("unit"))
            {
                unit->AddChild(UnitProperties());
            }
            else if (PeekKeyword("for"))
            {
                unit->AddChild(UnitScopeRepeatTemplate());
            }
            else
            {
                unit->AddChild(EventDeclaration());
            }
        }

        return unit;
    }

    OperatorType Parser::Operator()
    {
        auto next = Next();

        auto c = Peek();

        if (next == '=' && c == '=')
        {
            Next();
            return OperatorType::Equals;
        }

        if (next == '!' && c == '=')
        {
            Next();
            return OperatorType::NotEquals;
        }
        else if (next == '!')
        {
            return OperatorType::Not;
        }

        if (next == '<' && c == '=')
        {
            Next();
            return OperatorType::LessThanOrEquals;
        }
        else if (next == '<')
        {
            return OperatorType::LessThan;
        }

        if (next == '>' && c == '=')
        {
            Next();
            return OperatorType::GreaterThanOrEquals;
        }
        else if (next == '>')
        {
            return OperatorType::GreaterThan;
        }

        if (next == '|' && c == '|')
        {
            Next();
            return OperatorType::Or;
        }

        if (next == '&' && c == '&')
        {
            Next();
            return OperatorType::And;
        }

        if (next == '+' && c == '+')
        {
            Next();
            return OperatorType::PostfixIncrement;
        }

        if (next == '-' && c == '-')
        {
            Next();
            return OperatorType::PostfixDecrement;
        }

        switch (next)
        {
        case '+': return OperatorType::Add;
        case '-': return OperatorType::Subtract;
        case '*': return OperatorType::Multiply;
        case '/': return OperatorType::Divide;
        }

        throw ParserException(m_CurrentChar, "Invalid operator");
    }

    std::unique_ptr<IASTNode> Parser::Expression()
    {
        std::vector<ExpressionToken> stack;
        std::vector<ExpressionToken> output;

        int insideFunctionCall = 0;
        bool afterValue = false;  // StarDraft: the last token ended a value (Token)

        while (true)
        {
            auto c = Peek();
            if (c == ';' || c == '{')
            {
                break;
            }

            auto token = Token(afterValue);
            afterValue = token.m_Type == TokenType::BooleanLiteral || token.m_Type == TokenType::StringLiteral ||
                         token.m_Type == TokenType::NumberLiteral || token.m_Type == TokenType::Identifier ||
                         token.m_Type == TokenType::RightParenthesis ||
                         token.m_Type == TokenType::LeftSquareBracket ||  // (read below up to its ']')
                         (token.m_Type == TokenType::Operator && (token.m_OperatorType == OperatorType::PostfixIncrement ||
                                                                  token.m_OperatorType == OperatorType::PostfixDecrement));

            switch (token.m_Type)
            {
            case TokenType::BooleanLiteral:
            case TokenType::StringLiteral:
            case TokenType::NumberLiteral:
            case TokenType::Identifier:
                output.push_back(token);
                continue;
            }

            if (token.m_Type == TokenType::FunctionName)
            {
                stack.push_back(token);
            }
            if (token.m_Type == TokenType::FunctionArgumentSeparator)
            {
                auto fnIndex = (int)stack.size() - 1;
                while (stack[fnIndex].m_Type != TokenType::FunctionName)
                {
                    fnIndex--;
                    if (fnIndex < 0)
                    {
                        throw ParserException(m_CurrentChar, "Syntax error");
                    }
                }

                stack[fnIndex].m_NumberValue++;

                while (stack.back().m_Type != TokenType::LeftParenthesis)
                {
                    output.push_back(stack.back());
                    stack.pop_back();

                    if (stack.size() == 0)
                    {
                        throw ParserException(m_CurrentChar, "Mismatched parenthesis");
                    }
                }
            }
            else if (token.m_Type == TokenType::Operator)
            {
                auto o1 = token.m_OperatorType;

                // StarDraft: + and - go from left to right, as * and / do; LangUMS read a - b + c as a - (b + c).
                auto precedence = [](OperatorType op)
                {
                    if (op == OperatorType::Subtract)
                    {
                        return (int)OperatorType::Add;
                    }

                    if (op == OperatorType::Multiply)
                    {
                        return (int)OperatorType::Divide;
                    }

                    return (int)op;
                };


                // StarDraft: a "!" comes before its value: in "!!x", the first one waits for the second.
                while (o1 != OperatorType::Not && stack.size() > 0 && stack.back().m_Type == TokenType::Operator)
                {
                    auto o2 = stack.back().m_OperatorType;
                    if (precedence(o1) <= precedence(o2))
                    {
                        output.push_back(stack.back());
                        stack.pop_back();
                    }
                    else
                    {
                        break;
                    }
                }

                while (stack.size() > 0 && stack.back().m_Type == TokenType::FunctionName)
                {
                    output.push_back(stack.back());
                    stack.pop_back();
                }

                stack.push_back(token);
            }
            else if (token.m_Type == TokenType::LeftParenthesis)
            {
                if (stack.size() > 0 && stack.back().m_Type == TokenType::FunctionName || insideFunctionCall > 0)
                {
                    insideFunctionCall++;

                    if (Peek() != ')')
                    {
                        stack.back().m_NumberValue++;
                    }
                }

                stack.push_back(token);
            }
            else if (token.m_Type == TokenType::RightParenthesis)
            {
                if (insideFunctionCall > 0)
                {
                    insideFunctionCall--;
                }

                while (stack.size() > 0 && stack.back().m_Type != TokenType::LeftParenthesis)
                {
                    output.push_back(stack.back());
                    stack.pop_back();
                }

                if (stack.size() < 1)
                {
                    throw ParserException(m_CurrentChar, "Mismatched parenthesis");
                }

                auto& back = stack.back();

                if (back.m_Type == TokenType::Identifier || back.m_Type == TokenType::FunctionName)
                {
                    output.push_back(stack.back());
                }

                stack.pop_back();
            }
            else if (token.m_Type == TokenType::LeftSquareBracket)
            {
                if (output.size() == 0)
                {
                    throw ParserException(m_CurrentChar, "Syntax error. Unexpected \"[\"");
                }

                if (output.back().m_Type != TokenType::Identifier)
                {
                    throw ParserException(m_CurrentChar, "Syntax error. Unexpected \"[\"");
                }

                auto identifier = output.back();
                output.pop_back();

                if (IsDigit(Peek()))
                {
                    auto arrayIndex = NumberLiteral();
                    if (arrayIndex < 0)
                    {
                        throw ParserException(m_CurrentChar, SafePrintf("Invalid array index %", arrayIndex));
                    }

                    token.m_NumberValue = arrayIndex;
                }
                else
                {
                    token.m_NumberValue = -1;
                    token.m_Value = Identifier();
                }

                token.m_ArrayIdentifier = identifier.m_Value;
                token.m_Type = TokenType::ArrayOperator;
                output.push_back(token);

                Symbol(']');
            }
            else if (token.m_Type == TokenType::RightSquareBracket)
            {
                throw ParserException(m_CurrentChar, "Syntax error. Unexpected \"]\"");
            }
        }

        while (stack.size() > 0)
        {
            auto token = stack.back();
            stack.pop_back();

            if (token.m_Type == TokenType::LeftParenthesis || token.m_Type == TokenType::RightParenthesis)
            {
                throw ParserException(m_CurrentChar, "Mismatched parenthesis");
            }

            output.push_back(token);
        }

        if (output.size() == 0)
        {
            throw ParserException(m_CurrentChar, "Empty expression");
        }

        auto token = output.back();
        output.pop_back();
        auto node = ExpressionTokenToNode(token, output);
        if (!output.empty())  // StarDraft: LangUMS ignored the values before
        {
            throw ParserException(m_CurrentChar, "Syntax error. Two values have no operator between them");
        }

        return node;
    }

    std::unique_ptr<IASTNode> Parser::ExpressionTokenToNode(const ExpressionToken& token, std::vector<ExpressionToken>& next)
    {
        std::unique_ptr<IASTNode> node = nullptr;

        if (token.m_Type == TokenType::Operator)
        {
            if (token.m_OperatorType == OperatorType::Not ||
                token.m_OperatorType == OperatorType::PostfixIncrement ||
                token.m_OperatorType == OperatorType::PostfixDecrement)
            {
                if (next.size() == 0)
                {
                    throw ParserException(m_CurrentChar, "Missing value in unary expression");
                }

                auto nxt = next.back();
                next.pop_back();

                auto unaryExpression = new ASTUnaryExpression(token.m_OperatorType, m_CurrentChar);
                unaryExpression->AddChild(ExpressionTokenToNode(nxt, next));
                node = std::unique_ptr<IASTNode>(unaryExpression);
            }
            else
            {
                if (next.size() < 2)
                {
                    throw ParserException(m_CurrentChar, "Missing value in binary expression");
                }

                auto nxt = next.back();
                next.pop_back();

                auto binaryExpression = new ASTBinaryExpression(token.m_OperatorType, m_CurrentChar);
                binaryExpression->AddChild(ExpressionTokenToNode(nxt, next));

                nxt = next.back();
                next.pop_back();
                binaryExpression->AddChild(ExpressionTokenToNode(nxt, next));
                node = std::unique_ptr<IASTNode>(binaryExpression);
            }
        }
        else if (token.m_Type == TokenType::Identifier)
        {
            node = std::unique_ptr<IASTNode>(new ASTIdentifier(token.m_Value, m_CurrentChar));
        }
        else if (token.m_Type == TokenType::FunctionName)
        {
            auto argCount = token.m_NumberValue;

            auto functionCall = new ASTFunctionCall(token.m_Value, m_CurrentChar);
            node = std::unique_ptr<IASTNode>(functionCall);

            for (auto i = 0; i < argCount; i++)
            {
                auto nxt = next.back();
                next.pop_back();

                node->AddChild(ExpressionTokenToNode(nxt, next));
            }
        }
        else if (token.m_Type == TokenType::BooleanLiteral)
        {
            node = std::unique_ptr<IASTNode>(new ASTNumberLiteral(token.m_Value == "true" ? 1 : 0, m_CurrentChar));
        }
        else if (token.m_Type == TokenType::NumberLiteral)
        {
            node = std::unique_ptr<IASTNode>(new ASTNumberLiteral(token.m_NumberValue, m_CurrentChar));
        }
        else if (token.m_Type == TokenType::StringLiteral)
        {
            node = std::unique_ptr<IASTNode>(new ASTStringLiteral(token.m_Value, m_CurrentChar));
        }
        else if (token.m_Type == TokenType::ArrayOperator)
        {
            if (token.m_NumberValue != -1)
            {
                auto arrayExpression = new ASTArrayExpression(token.m_ArrayIdentifier, m_CurrentChar);
                arrayExpression->AddChild(std::unique_ptr<IASTNode>(new ASTNumberLiteral(token.m_NumberValue, m_CurrentChar)));
                node = std::unique_ptr<IASTNode>(arrayExpression);
            }
            else
            {
                auto arrayExpression = new ASTArrayExpression(token.m_ArrayIdentifier, m_CurrentChar);
                arrayExpression->AddChild(std::unique_ptr<IASTNode>(new ASTIdentifier(token.m_Value, m_CurrentChar)));
                node = std::unique_ptr<IASTNode>(arrayExpression);
            }
        }
        else
        {
            throw ParserException(m_CurrentChar, "Invalid token type in expression");
        }

        return node;
    }

    std::unique_ptr<IASTNode> Parser::ExpressionStatement()
    {
        auto identifier = Identifier();

        std::unique_ptr<IASTNode> arrayIndex = nullptr;
        if (Peek() == '[')
        {
            Symbol('[');

            if (IsDigit(Peek()))
            {
                arrayIndex = std::unique_ptr<IASTNode>(new ASTNumberLiteral(NumberLiteral(), m_CurrentChar));
            }
            else
            {
                arrayIndex = std::unique_ptr<IASTNode>(new ASTIdentifier(Identifier(), m_CurrentChar));
            }

            Symbol(']');
        }

        OperatorType op;

        if (PeekKeyword("++"))
        {
            Keyword("++");
            op = OperatorType::PostfixIncrement;
        }
        else if (PeekKeyword("--"))
        {
            Keyword("--");
            op = OperatorType::PostfixDecrement;
        }
        else
        {
            throw ParserException(m_CurrentChar, "Invalid expression statement");
        }

        auto unaryExpression = new ASTUnaryExpression(op, m_CurrentChar);

        if (arrayIndex == nullptr)
        {
            unaryExpression->AddChild(std::shared_ptr<IASTNode>(new ASTIdentifier(identifier, m_CurrentChar)));
        }
        else
        {
            auto arrayExpression = new ASTArrayExpression(identifier, m_CurrentChar);
            arrayExpression->AddChild(std::move(arrayIndex));
            unaryExpression->AddChild(std::shared_ptr<IASTNode>(arrayExpression));
        }

        return std::unique_ptr<IASTNode>(unaryExpression);
    }

    std::unique_ptr<IASTNode> Parser::AssignmentExpression()
    {
        auto assignmentExpression = new ASTAssignmentExpression(m_CurrentChar);

        auto i = 0;
        while (Peek(i) != '=' && Peek(i) != '[')
        {
            i++;
        }

        auto c = Peek(i);
        if (c == '[')
        {
            auto identifier = Identifier();
            Symbol('[');

            auto arrayExpression = new ASTArrayExpression(identifier, m_CurrentChar);

            if (IsDigit(Peek()))
            {
                arrayExpression->AddChild(std::unique_ptr<IASTNode>(new ASTNumberLiteral(NumberLiteral(), m_CurrentChar)));
            }
            else
            {
                arrayExpression->AddChild(std::unique_ptr<IASTNode>(new ASTIdentifier(Identifier(), m_CurrentChar)));
            }

            Symbol(']');

            assignmentExpression->AddChild(std::unique_ptr<IASTNode>(arrayExpression));
        }
        else
        {
            assignmentExpression->AddChild(std::unique_ptr<IASTNode>(new ASTIdentifier(Identifier(), m_CurrentChar)));
        }

        Symbol('=');
        assignmentExpression->AddChild(Expression());

        return std::unique_ptr<IASTNode>(assignmentExpression);
    }

    std::unique_ptr<IASTNode> Parser::VariableDeclaration()
    {
        Keyword("var");

        auto name = Identifier();

        auto arraySize = 1;
        std::unique_ptr<IASTNode> assignmentExpression;

        if (Peek() == '=')
        {
            Symbol('=');
            assignmentExpression = Expression();
        }
        else if (Peek() == '[')
        {
            Symbol('[');

            arraySize = NumberLiteral();
            if (arraySize <= 0)
            {
                throw ParserException(m_CurrentChar, SafePrintf("Invalid array size %", arraySize));
            }

            Symbol(']');
        }

        auto variableDeclaration = new ASTVariableDeclaration(name, arraySize, m_CurrentChar);

        if (assignmentExpression != nullptr)
        {
            variableDeclaration->AddChild(std::move(assignmentExpression));
        }

        return std::unique_ptr<IASTNode>(variableDeclaration);
    }

    std::unique_ptr<IASTNode> Parser::ReturnStatement()
    {
        Keyword("return");
        auto returnStatement = new ASTReturnStatement(m_CurrentChar);

        if (Peek() != ';')
        {
            returnStatement->AddChild(Expression());
        }

        return std::unique_ptr<IASTNode>(returnStatement);
    }

    std::unique_ptr<IASTNode> Parser::Statement()
    {
        std::unique_ptr<IASTNode> statement = nullptr;

        if (PeekKeyword("for"))
        {
            return RepeatTemplate();
        }

        if (PeekKeyword("var"))
        {
            statement = VariableDeclaration();
            Symbol(';');
            return statement;
        }

        if (PeekKeyword("return"))
        {
            statement = ReturnStatement();
            Symbol(';');
            return statement;
        }

        int i = 0;
        auto c = Peek(0);
        while (c != '(' && c != '=' && c != '+' && c != '-')
        {
            i++;
            c = Peek(i);
        }

        bool requiresSemicolon = true;

        if (c == '(')
        {
            if (PeekKeyword("if"))
            {
                statement = IfStatement();
                requiresSemicolon = false;
            }
            else if (PeekKeyword("while"))
            {
                statement = WhileStatement();
                requiresSemicolon = false;
            }
            else
            {
                statement = Expression();
            }
        }
        else if (c == '=')
        {
            statement = AssignmentExpression();
        }
        else if ((c == '+' && Peek(i + 1) == '+') || (c == '-' && Peek(i + 1) == '-'))
        {
            statement = ExpressionStatement();
        }
        else
        {
            throw ParserException(m_CurrentChar, "Invalid statement");
        }

        if (requiresSemicolon)
        {
            Symbol(';');
        }

        return statement;
    }

    std::unique_ptr<IASTNode> Parser::BlockStatement()
    {
        Symbol('{');

        auto blockStatement = new ASTBlockStatement(m_CurrentChar);
        
        while (true)
        {
            auto c = Peek();
            if (c == '}')
            {
                break;
            }

            blockStatement->AddChild(Statement());
        }

        Symbol('}');

        return std::unique_ptr<IASTNode>(blockStatement);
    }
    
    std::unique_ptr<IASTNode> Parser::IfStatement()
    {
        Keyword("if");

        auto ifStatement = new ASTIfStatement(m_CurrentChar);
        ifStatement->AddChild(Expression());
        ifStatement->AddChild(BlockStatement());

        if (PeekKeyword("else"))
        {
            Keyword("else");
            ifStatement->AddChild(BlockStatement());
        }

        return std::unique_ptr<IASTNode>(ifStatement);
    }

    std::unique_ptr<IASTNode> Parser::WhileStatement()
    {
        Keyword("while");

        auto whileStatement = new ASTWhileStatement(m_CurrentChar);
        whileStatement->AddChild(Expression());
        whileStatement->AddChild(BlockStatement());

        return std::unique_ptr<IASTNode>(whileStatement);
    }

    std::unique_ptr<IASTNode> Parser::TemplateFunction()
    {
        Keyword("fn");

        auto functionName = Identifier();

        Symbol('<');

        std::vector<std::string> templateArgs;

        while (true)
        {
            auto c = Peek();
            if (c == '>')
            {
                break;
            }

            templateArgs.push_back(Identifier());

            c = Peek();
            if (c == ',')
            {
                Next();
            }
        }

        Symbol('>');
        Symbol('(');

        std::vector<std::string> args;

        while (true)
        {
            auto c = Peek();
            if (c == ')')
            {
                break;
            }

            args.push_back(Identifier());

            c = Peek();
            if (c == ',')
            {
                Next();
            }
        }

        Symbol(')');

        auto templateDeclaration = new ASTTemplateFunction(functionName, args, templateArgs, m_CurrentChar);
        templateDeclaration->AddChild(BlockStatement());

        return std::unique_ptr<IASTNode>(templateDeclaration);
    }

    std::unique_ptr<IASTNode> Parser::FunctionDeclaration()
    {
        Keyword("fn");

        auto functionName = Identifier();

        Symbol('(');

        std::vector<std::string> args;

        while (true)
        {
            auto c = Peek();
            if (c == ')')
            {
                break;
            }

            args.push_back(Identifier());

            c = Peek();
            if (c == ',')
            {
                Next();
            }
        }

        Symbol(')');

        auto functionDeclaration = new ASTFunctionDeclaration(functionName, args, m_CurrentChar);
        functionDeclaration->AddChild(BlockStatement());

        return std::unique_ptr<IASTNode>(functionDeclaration);
    }

    std::unique_ptr<IASTNode> Parser::GlobalVariableDeclaration()
    {
        Keyword("global");

        auto name = Identifier();

        auto arraySize = 1;
        std::unique_ptr<IASTNode> assignmentExpression;

        if (Peek() == '=')
        {
            Symbol('=');
            assignmentExpression = Expression();
        }
        else if (Peek() == '[')
        {
            Symbol('[');

            arraySize = NumberLiteral();
            if (arraySize <= 0)
            {
                throw ParserException(m_CurrentChar, SafePrintf("Invalid array size %", arraySize));
            }

            Symbol(']');
        }

        auto variableDeclaration = new ASTVariableDeclaration(name, arraySize, m_CurrentChar);

        if (assignmentExpression != nullptr)
        {
            variableDeclaration->AddChild(std::move(assignmentExpression));
        }

        Symbol(';');

        return std::unique_ptr<IASTNode>(variableDeclaration);
    }

    std::unique_ptr<IASTNode> Parser::EventCondition()
    {
        auto conditionName = Identifier();
        auto condition = new ASTEventCondition(conditionName, m_CurrentChar);

        Symbol('(');

        auto c = Peek();
        while (c != ')')
        {
            if (c == '"')
            {
                condition->AddChild(std::shared_ptr<IASTNode>(new ASTStringLiteral(StringLiteral(), m_CurrentChar)));
            }
            else
            {
                // StarDraft: a number, a name or a constant expression of them (ConditionValue).
                condition->AddChild(ConditionValue());
            }

            c = Peek();
            if (c == ')')
            {
                break;
            }

            Symbol(',');
            c = Peek();
        }

        Symbol(')');

        return std::unique_ptr<IASTNode>(condition);
    }

    // StarDraft: an event condition's value: a number, a name (with an [index]), or an expression of them with + - * /
    // and parentheses. Names of a repeat template become numbers and the AST optimizer folds the expression
    // (20 + 5 * N); a condition takes only the folded number.
    std::shared_ptr<IASTNode> Parser::ConditionValue()
    {
        auto node = ConditionTerm();
        while (Peek() == '+' || Peek() == '-')
        {
            auto at = m_CurrentChar;
            auto op = Next() == '+' ? OperatorType::Add : OperatorType::Subtract;
            Whitespace();
            auto expression = std::make_shared<ASTBinaryExpression>(op, at);
            auto right = ConditionTerm();
            expression->AddChild(right);  // (the right operand first, as in ExpressionTokenToNode)
            expression->AddChild(node);
            node = expression;
        }

        return node;
    }

    std::shared_ptr<IASTNode> Parser::ConditionTerm()
    {
        auto node = ConditionAtom();
        while (Peek() == '*' || Peek() == '/')
        {
            auto at = m_CurrentChar;
            auto op = Next() == '*' ? OperatorType::Multiply : OperatorType::Divide;
            Whitespace();
            auto expression = std::make_shared<ASTBinaryExpression>(op, at);
            auto right = ConditionAtom();
            expression->AddChild(right);
            expression->AddChild(node);
            node = expression;
        }

        return node;
    }

    std::shared_ptr<IASTNode> Parser::ConditionAtom()
    {
        auto at = m_CurrentChar;
        auto c = Peek();
        if (c == '(')
        {
            Symbol('(');
            auto node = ConditionValue();
            Symbol(')');
            return node;
        }

        if (IsDigit(c))
        {
            if (PeekKeyword("0x"))
            {
                return std::make_shared<ASTNumberLiteral>(NumberLiteral(), at);
            }

            // (digits only: NumberLiteral reads a '-' after spaces as part of the number)
            Whitespace();
            std::string digits;
            while (!EndOfStream() && IsDigit(Peek(0, false)))
            {
                digits.push_back(Next(false));
            }

            Whitespace();
            return std::make_shared<ASTNumberLiteral>(std::stoi(digits), at);
        }

        auto identifier = Identifier();
        if (Peek() == '[')
        {
            Symbol('[');
            auto arrayIndex = NumberLiteral();
            Symbol(']');

            auto arrayExpression = std::make_shared<ASTArrayExpression>(identifier, at);
            arrayExpression->AddChild(std::shared_ptr<IASTNode>(new ASTNumberLiteral(arrayIndex, at)));
            return arrayExpression;
        }

        return std::make_shared<ASTIdentifier>(identifier, at);
    }

    std::unique_ptr<IASTNode> Parser::EventDeclaration()
    {
        auto eventDeclaration = new ASTEventDeclaration(m_CurrentChar);

        eventDeclaration->AddChild(EventCondition());

        auto c = Peek();
        while (c == ',')
        {
            Next();
            eventDeclaration->AddChild(EventCondition());
            c = Peek();
        }

        Keyword("=>");

        eventDeclaration->AddChild(BlockStatement());
        return std::unique_ptr<IASTNode>(eventDeclaration);
    }
    
    std::unique_ptr<IASTNode> Parser::UnitScopeRepeatTemplate()
    {
        Keyword("for");
        Symbol('<');

        std::vector<std::string> iterators;

        while (true)
        {
            iterators.push_back(Identifier());

            if (Peek() == '>')
            {
                break;
            }

            Symbol(',');
        }

        Symbol('>');

        Keyword("in");

        auto repeatTemplate = new ASTRepeatTemplate(iterators, m_CurrentChar);

        for (auto i = 0u; i < iterators.size(); i++)
        {
            Symbol('(');

            auto c = Peek();
            while (c != ')')
            {
                if (IsDigit(c))
                {
                    RepeatListNumber(repeatTemplate, iterators[i]);
                }
                else if (c == '"')
                {
                    repeatTemplate->AddListItem(iterators[i], std::shared_ptr<IASTNode>(new ASTStringLiteral(StringLiteral(), m_CurrentChar)));
                }
                else
                {
                    repeatTemplate->AddListItem(iterators[i], std::shared_ptr<IASTNode>(new ASTIdentifier(Identifier(), m_CurrentChar)));
                }

                c = Peek();
                if (c == ',')
                {
                    Symbol(',');
                    c = Peek();
                }
            }

            Symbol(')');

            if (i != iterators.size() - 1)
            {
                Symbol(',');
                c = Peek();
            }
        }

        Symbol('{');

        while (Peek() != '}')
        {
            repeatTemplate->AddChild(EventDeclaration());

            if (Peek() == '}')
            {
                break;
            }
        }

        Symbol('}');

        return std::unique_ptr<IASTNode>(repeatTemplate);
    }

    std::unique_ptr<IASTNode> Parser::RepeatTemplate()
    {
        Keyword("for");
        Symbol('<');

        std::vector<std::string> iterators;

        while (true)
        {
            iterators.push_back(Identifier());
            
            if (Peek() == '>')
            {
                break;
            }
            
            Symbol(',');
        }

        Symbol('>');
        Keyword("in");

        auto repeatTemplate = new ASTRepeatTemplate(iterators, m_CurrentChar);

        for (auto i = 0u; i < iterators.size(); i++)
        {
            Symbol('(');

            auto c = Peek();
            while (c != ')')
            {
                if (IsDigit(c))
                {
                    RepeatListNumber(repeatTemplate, iterators[i]);
                }
                else if (c == '"')
                {
                    repeatTemplate->AddListItem(iterators[i], std::shared_ptr<IASTNode>(new ASTStringLiteral(StringLiteral(), m_CurrentChar)));
                }
                else
                {
                    repeatTemplate->AddListItem(iterators[i], std::shared_ptr<IASTNode>(new ASTIdentifier(Identifier(), m_CurrentChar)));
                }

                c = Peek();
                if (c == ',')
                {
                    Symbol(',');
                    c = Peek();
                }
            }
            
            Symbol(')');

            if (i != iterators.size() - 1)
            {
                Symbol(',');
            }
        }

        repeatTemplate->AddChild(BlockStatement());
        
        return std::unique_ptr<IASTNode>(repeatTemplate);
    }

    // StarDraft: a number of a repeat template's list, or a range "a..b": the numbers from a to b, both included (down
    // when b is smaller).
    void Parser::RepeatListNumber(ASTRepeatTemplate* repeatTemplate, const std::string& iterator)
    {
        auto at = m_CurrentChar;
        auto first = NumberLiteral();
        if (Peek() != '.')
        {
            repeatTemplate->AddListItem(iterator, std::shared_ptr<IASTNode>(new ASTNumberLiteral(first, at)));
            return;
        }

        Keyword("..");
        auto last = NumberLiteral();
        auto step = first <= last ? 1 : -1;
        if ((long long)(last - first) * step >= 4096)
        {
            throw ParserException(at, "A range has at most 4096 numbers");
        }

        for (auto n = first; ; n += step)
        {
            repeatTemplate->AddListItem(iterator, std::shared_ptr<IASTNode>(new ASTNumberLiteral(n, at)));
            if (n == last)
            {
                break;
            }
        }
    }

    std::unique_ptr<IASTNode> Parser::UnitProperties()
    {
        Keyword("unit");

        auto name = Identifier();

        Symbol('{');

        auto unitProperties = new ASTUnitProperties(name, m_CurrentChar);

        unitProperties->AddChild(UnitProperty());

        auto c = Peek();
        while (c == ',')
        {
            Next();
            unitProperties->AddChild(UnitProperty());
            c = Peek();
        }

        Symbol('}');

        return std::unique_ptr<IASTNode>(unitProperties);
    }

    std::unique_ptr<IASTNode> Parser::UnitProperty()
    {
        auto name = Identifier();
        Symbol('=');

        auto c = Peek();

        if (PeekKeyword("true"))
        {
            Keyword("true");
            return std::unique_ptr<IASTNode>(new ASTUnitProperty(name, 1, m_CurrentChar));
        }

        if (PeekKeyword("false"))
        {
            Keyword("false");
            return std::unique_ptr<IASTNode>(new ASTUnitProperty(name, 0, m_CurrentChar));
        }

        return std::unique_ptr<IASTNode>(new ASTUnitProperty(name, NumberLiteral(), m_CurrentChar));
    }

    std::string Parser::Identifier()
    {
        std::string identifier;
        static std::string validIdentifierChars = "abcdefghijklmnopqrstuvwxyzABCEDFGHIJKLMNOPQRSTUVWXYZ0123456789_";

        auto c = Peek();
        while (validIdentifierChars.find(c) != std::string::npos)
        {
            identifier.push_back(Next());

            if (EndOfStream())
            {
                break;
            }

            c = Peek();
        }

        if (identifier.length() == 0)
        {
            throw ParserException(m_CurrentChar, "Syntax error");
        }

        if (IsDigit(identifier[0]))
        {
            throw ParserException(m_CurrentChar, SafePrintf("Invalid identifier \"%\"", identifier));
        }

        Whitespace();

        return identifier;
    }

    int Parser::NumberLiteral()
    {
        std::string s;

        auto isHex = false;
        if (PeekKeyword("0x"))
        {
            Keyword("0x");
            isHex = true;
        }

        // StarDraft: a '-' only before the digits, and no spaces between them ("20 - 15" was read as "20-15": 20).
        Whitespace();
        if (!isHex && Peek() == '-')
        {
            s.push_back(Next());
            Whitespace();
        }

        while (!EndOfStream())
        {
            auto c = Peek(0, false);
            if (isHex ? !IsXDigit(c) : !IsDigit(c))
            {
                break;
            }

            s.push_back(Next(false));
        }

        Whitespace();

        if (!isHex)
        {
            return std::atoi(s.c_str());
        }
        else
        {
            std::stringstream toHex;
            toHex << std::hex << s;
            unsigned int value;
            toHex >> value;
            return value;
        }
    }

    std::string Parser::StringLiteral()
    {
        auto next = Next();
        if (next != '"')
        {
            throw ParserException(m_CurrentChar, "Invalid string value, expected '\"'");
        }

        std::string value;

        auto c = Peek();
        if (c == '"' && Peek(1) == '"')
        {
            Next();
            Next();

            // multi-line string

            while (!PeekKeyword("\"\"\""))
            {
                value.push_back(Next(false));
            }

            Keyword("\"\"\"");
        }
        else
        {
            while (c != '"')
            {
                value.push_back(Next(false));
                c = Peek(0, false);
                if (c == '\n')
                {
                    throw ParserException(m_CurrentChar, "Invalid string value, expected '\"'");
                }
            }

            Next(false);
        }

        std::string processed;

        auto inHexValue = false;
        std::string hexValue;

        for (auto i = 0u; i < value.length(); i++)
        {
            auto c = value[i];
            if (inHexValue && c != '>' && !IsXDigit(c))
            {
                // StarDraft: a '<' that does not start a code (<3 , <b>) is text, as is what came after it.
                processed.push_back('<');
                processed.append(hexValue);
                inHexValue = false;
            }

            if (c == '<')
            {
                inHexValue = true;
                hexValue.clear();  // StarDraft: each code on its own (the second of two codes read both)
            }
            else if (inHexValue && c == '>')
            {
                unsigned int x;
                std::stringstream ss;
                ss << std::hex << hexValue;
                ss >> x;

                if (x == 0)
                {
                    throw ParserException(m_CurrentChar, SafePrintf("Invalid hexadecimal value \"%\" in string \"%\"", hexValue, value));
                }
                else
                {
                    processed.push_back((char)x);
                }

                inHexValue = false;
            }
            else if (inHexValue)
            {
                hexValue.push_back(c);
            }
            else
            {
                processed.push_back(c);
            }
        }

        if (inHexValue)  // StarDraft: a '<' with no '>' at the end is text
        {
            processed.push_back('<');
            processed.append(hexValue);
        }

        Whitespace();

        return processed;
    }

}
