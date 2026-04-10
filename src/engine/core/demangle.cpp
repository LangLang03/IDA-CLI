#include "engine/demangle.h"

#include <cctype>
#include <string>
#include <vector>

namespace engine::demangle {

namespace {

struct NameInfo {
    std::string text;
    bool omit_return_type = false;
};

struct Cursor {
    const std::string& text;
    std::size_t pos = 0;

    char peek() const {
        if (pos >= text.size()) {
            return '\0';
        }
        return text[pos];
    }

    char peek_next() const {
        if (pos + 1 >= text.size()) {
            return '\0';
        }
        return text[pos + 1];
    }

    bool consume(char c) {
        if (peek() != c) {
            return false;
        }
        ++pos;
        return true;
    }

    bool eof() const {
        return pos >= text.size();
    }
};

class ItaniumDemangler {
public:
    explicit ItaniumDemangler(const std::string& input) : cur_{input, 0} {}

    bool demangle(std::string& out) {
        if (!cur_.consume('_') || !cur_.consume('Z')) {
            return false;
        }
        if (!parse_encoding(out)) {
            return false;
        }
        return cur_.eof();
    }

private:
    bool parse_encoding(std::string& out) {
        if (parse_special_name(out)) {
            return true;
        }
        NameInfo name;
        if (!parse_name(name)) {
            return false;
        }
        if (cur_.eof()) {
            out = name.text;
            return true;
        }
        std::vector<std::string> types;
        while (!cur_.eof()) {
            std::string type;
            if (!parse_type(type)) {
                return false;
            }
            types.push_back(std::move(type));
        }
        std::string ret;
        std::vector<std::string> params;
        if (name.omit_return_type) {
            params = std::move(types);
        } else if (!types.empty()) {
            ret = types.front();
            params.assign(types.begin() + 1, types.end());
        }
        if (params.size() == 1 && params[0] == "void") {
            params.clear();
        }
        std::string signature;
        signature.reserve(name.text.size() + 4);
        if (!ret.empty()) {
            signature.append(ret);
            signature.push_back(' ');
        }
        signature.append(name.text);
        signature.push_back('(');
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (i != 0) {
                signature.append(", ");
            }
            signature.append(params[i]);
        }
        signature.push_back(')');
        out = std::move(signature);
        return true;
    }

    bool parse_special_name(std::string& out) {
        if (cur_.consume('T')) {
            if (cur_.consume('V')) {
                std::string type;
                if (!parse_type(type)) {
                    return false;
                }
                out = "vtable for " + type;
                return true;
            }
            if (cur_.consume('T')) {
                std::string type;
                if (!parse_type(type)) {
                    return false;
                }
                out = "VTT for " + type;
                return true;
            }
            if (cur_.consume('I')) {
                std::string type;
                if (!parse_type(type)) {
                    return false;
                }
                out = "typeinfo for " + type;
                return true;
            }
            if (cur_.consume('S')) {
                std::string type;
                if (!parse_type(type)) {
                    return false;
                }
                out = "typeinfo name for " + type;
                return true;
            }
            if (cur_.consume('c') || cur_.consume('v') || cur_.consume('h')) {
                if (!parse_call_offset()) {
                    return false;
                }
                std::string target;
                if (!parse_encoding(target)) {
                    return false;
                }
                out = "thunk for " + target;
                return true;
            }
        }
        if (cur_.consume('G')) {
            if (cur_.consume('V')) {
                NameInfo name;
                if (!parse_name(name)) {
                    return false;
                }
                out = "guard variable for " + name.text;
                return true;
            }
        }
        return false;
    }

    bool parse_call_offset() {
        if (cur_.consume('h')) {
            std::string offset;
            if (!parse_signed_number(offset)) {
                return false;
            }
            return cur_.consume('_');
        }
        if (cur_.consume('v')) {
            std::string offset;
            if (!parse_signed_number(offset)) {
                return false;
            }
            if (!cur_.consume('_')) {
                return false;
            }
            std::string vcall;
            if (!parse_signed_number(vcall)) {
                return false;
            }
            return cur_.consume('_');
        }
        return false;
    }

    bool parse_name(NameInfo& out) {
        if (parse_local_name(out)) {
            add_substitution(out.text);
            return true;
        }
        std::string substitution;
        if (parse_substitution(substitution)) {
            out.text = substitution;
            out.omit_return_type = false;
            return true;
        }
        if (parse_nested_name(out)) {
            add_substitution(out.text);
            return true;
        }
        if (parse_unscoped_name(out)) {
            add_substitution(out.text);
            return true;
        }
        return false;
    }

    bool parse_unscoped_name(NameInfo& out) {
        if (cur_.peek() == 'S' && cur_.peek_next() == 't') {
            cur_.pos += 2;
            NameInfo inner;
            if (!parse_unqualified_name(inner, {})) {
                return false;
            }
            out.text = "std::" + inner.text;
            out.omit_return_type = inner.omit_return_type;
            return true;
        }
        return parse_unqualified_name(out, {});
    }

    bool parse_nested_name(NameInfo& out) {
        if (!cur_.consume('N')) {
            return false;
        }
        while (cur_.peek() == 'K' || cur_.peek() == 'V' || cur_.peek() == 'r') {
            ++cur_.pos;
        }
        if (cur_.peek() == 'R' || cur_.peek() == 'O') {
            ++cur_.pos;
        }

        std::vector<std::string> parts;
        bool omit_return_type = false;
        std::string current_prefix;

        while (!cur_.eof() && cur_.peek() != 'E') {
            NameInfo part;
            if (cur_.peek() == 'S') {
                std::string substitution;
                if (!parse_substitution(substitution)) {
                    return false;
                }
                part.text = substitution;
            } else if (cur_.peek() == 'T') {
                std::string param;
                if (!parse_template_param(param)) {
                    return false;
                }
                part.text = param;
            } else {
                const std::string class_name = parts.empty() ? std::string() : parts.back();
                if (!parse_unqualified_name(part, class_name)) {
                    return false;
                }
            }

            if (cur_.peek() == 'I') {
                std::string args;
                if (!parse_template_args(args)) {
                    return false;
                }
                part.text += args;
            }

            if (parts.empty()) {
                current_prefix = part.text;
            } else {
                current_prefix.append("::").append(part.text);
            }
            add_substitution(current_prefix);

            omit_return_type = part.omit_return_type;
            parts.push_back(std::move(part.text));
        }

        if (!cur_.consume('E')) {
            return false;
        }
        if (parts.empty()) {
            return false;
        }
        out.text.clear();
        for (std::size_t i = 0; i < parts.size(); ++i) {
            if (i != 0) {
                out.text.append("::");
            }
            out.text.append(parts[i]);
        }
        out.omit_return_type = omit_return_type;
        return true;
    }

    bool parse_local_name(NameInfo& out) {
        if (!cur_.consume('Z')) {
            return false;
        }
        std::string scope;
        if (!parse_encoding(scope)) {
            return false;
        }
        if (!cur_.consume('E')) {
            return false;
        }
        NameInfo name;
        if (!parse_name(name)) {
            return false;
        }
        while (cur_.peek() == '_') {
            ++cur_.pos;
            while (std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
                ++cur_.pos;
            }
        }
        out.text = name.text + " [local to " + scope + "]";
        out.omit_return_type = name.omit_return_type;
        return true;
    }

    bool parse_unqualified_name(NameInfo& out, const std::string& class_name) {
        if (parse_ctor_dtor_name(out, class_name)) {
            return true;
        }
        if (parse_operator_name(out)) {
            return true;
        }
        std::string ident;
        if (!parse_source_name(ident)) {
            return false;
        }
        out.text = ident;
        out.omit_return_type = false;
        return true;
    }

    bool parse_ctor_dtor_name(NameInfo& out, const std::string& class_name) {
        if (class_name.empty()) {
            return false;
        }
        if (cur_.peek() == 'C' && (cur_.peek_next() == '1' || cur_.peek_next() == '2' || cur_.peek_next() == '3')) {
            cur_.pos += 2;
            out.text = class_name;
            out.omit_return_type = true;
            return true;
        }
        if (cur_.peek() == 'D' && (cur_.peek_next() == '0' || cur_.peek_next() == '1' || cur_.peek_next() == '2')) {
            cur_.pos += 2;
            out.text = "~" + class_name;
            out.omit_return_type = true;
            return true;
        }
        return false;
    }

    bool parse_operator_name(NameInfo& out) {
        if (cur_.peek() == 'c' && cur_.peek_next() == 'v') {
            cur_.pos += 2;
            std::string type;
            if (!parse_type(type)) {
                return false;
            }
            out.text = "operator " + type;
            out.omit_return_type = true;
            return true;
        }

        static const struct {
            const char* code;
            const char* op;
        } kOps[] = {
            {"nw", "new"},   {"na", "new[]"},  {"dl", "delete"}, {"da", "delete[]"},
            {"ps", "+"},     {"ng", "-"},      {"ad", "&"},      {"de", "*"},
            {"co", "~"},     {"pl", "+"},      {"mi", "-"},      {"ml", "*"},
            {"dv", "/"},     {"rm", "%"},      {"an", "&"},      {"or", "|"},
            {"eo", "^"},     {"aS", "="},      {"pL", "+="},     {"mI", "-="},
            {"mL", "*="},    {"dV", "/="},     {"rM", "%="},     {"aN", "&="},
            {"oR", "|="},    {"eO", "^="},     {"ls", "<<"},     {"rs", ">>"},
            {"lS", "<<="},   {"rS", ">>="},    {"eq", "=="},     {"ne", "!="},
            {"lt", "<"},     {"gt", ">"},      {"le", "<="},     {"ge", ">="},
            {"ss", "<=>"},   {"nt", "!"},      {"aa", "&&"},     {"oo", "||"},
            {"pp", "++"},    {"mm", "--"},     {"cm", ","},      {"pm", "->*"},
            {"pt", "->"},    {"cl", "()"},     {"ix", "[]"},     {"qu", "?:"},
        };

        if (cur_.pos + 1 >= cur_.text.size()) {
            return false;
        }
        const std::string code = cur_.text.substr(cur_.pos, 2);
        for (const auto& entry : kOps) {
            if (code == entry.code) {
                cur_.pos += 2;
                out.text = std::string("operator ") + entry.op;
                out.omit_return_type = false;
                return true;
            }
        }
        return false;
    }

    bool parse_source_name(std::string& out) {
        std::size_t len = 0;
        if (!parse_number(len)) {
            return false;
        }
        if (len == 0 || cur_.pos + len > cur_.text.size()) {
            return false;
        }
        out = cur_.text.substr(cur_.pos, len);
        cur_.pos += len;
        return true;
    }

    bool parse_template_args(std::string& out) {
        if (!cur_.consume('I')) {
            return false;
        }
        std::vector<std::string> args;
        while (!cur_.eof() && cur_.peek() != 'E') {
            std::string arg;
            if (!parse_template_arg(arg)) {
                return false;
            }
            args.push_back(std::move(arg));
        }
        if (!cur_.consume('E')) {
            return false;
        }
        out.clear();
        out.push_back('<');
        for (std::size_t i = 0; i < args.size(); ++i) {
            if (i != 0) {
                out.append(", ");
            }
            out.append(args[i]);
        }
        out.push_back('>');
        return true;
    }

    bool parse_template_arg(std::string& out) {
        if (cur_.peek() == 'L') {
            return parse_expr_primary(out);
        }
        if (cur_.peek() == 'X') {
            cur_.consume('X');
            if (!parse_expression(out)) {
                return false;
            }
            return cur_.consume('E');
        }
        if (parse_type(out)) {
            return true;
        }
        return parse_expression(out);
    }

    bool parse_template_param(std::string& out) {
        if (!cur_.consume('T')) {
            return false;
        }
        if (cur_.consume('_')) {
            out = "T0";
            return true;
        }
        std::size_t index = 0;
        if (!parse_number(index)) {
            return false;
        }
        if (!cur_.consume('_')) {
            return false;
        }
        out = "T" + std::to_string(index + 1);
        return true;
    }

    bool parse_substitution(std::string& out) {
        if (!cur_.consume('S')) {
            return false;
        }
        if (cur_.consume('t')) {
            out = "std";
            add_substitution(out);
            return true;
        }
        std::size_t index = 0;
        if (cur_.consume('_')) {
            return get_substitution(0, out);
        }
        if (!parse_seq_id(index)) {
            return false;
        }
        if (!cur_.consume('_')) {
            return false;
        }
        return get_substitution(index + 1, out);
    }

    bool parse_seq_id(std::size_t& value) {
        std::size_t result = 0;
        bool saw_digit = false;
        while (!cur_.eof()) {
            char c = cur_.peek();
            std::size_t digit = 0;
            if (c >= '0' && c <= '9') {
                digit = static_cast<std::size_t>(c - '0');
            } else if (c >= 'A' && c <= 'Z') {
                digit = static_cast<std::size_t>(c - 'A') + 10;
            } else {
                break;
            }
            saw_digit = true;
            result = result * 36 + digit;
            ++cur_.pos;
        }
        if (!saw_digit) {
            return false;
        }
        value = result;
        return true;
    }

    bool parse_type(std::string& out) {
        if (cur_.eof()) {
            return false;
        }
        const char c = cur_.peek();
        if (c == 'K' || c == 'V' || c == 'r') {
            return parse_type_with_qualifiers(out);
        }
        if (c == 'P' || c == 'R' || c == 'O') {
            ++cur_.pos;
            std::string base;
            if (!parse_type(base)) {
                return false;
            }
            if (c == 'P') {
                out = base + "*";
            } else if (c == 'R') {
                out = base + "&";
            } else {
                out = base + "&&";
            }
            add_substitution(out);
            return true;
        }
        if (c == 'F') {
            return parse_function_type(out);
        }
        if (c == 'A') {
            return parse_array_type(out);
        }
        if (c == 'M') {
            return parse_pointer_to_member(out);
        }
        if (c == 'T') {
            return parse_template_param(out);
        }
        if (c == 'S') {
            if (!parse_substitution(out)) {
                return false;
            }
            add_substitution(out);
            return true;
        }
        if (c == 'D' && cur_.peek_next() == 'p') {
            cur_.pos += 2;
            std::string base;
            if (!parse_type(base)) {
                return false;
            }
            out = base + "...";
            add_substitution(out);
            return true;
        }
        if (c == 'C' || c == 'G') {
            ++cur_.pos;
            std::string base;
            if (!parse_type(base)) {
                return false;
            }
            out = (c == 'C') ? ("complex " + base) : ("imag " + base);
            add_substitution(out);
            return true;
        }
        if (c == 'U') {
            ++cur_.pos;
            std::string qualifier;
            if (!parse_source_name(qualifier)) {
                return false;
            }
            std::string base;
            if (!parse_type(base)) {
                return false;
            }
            out = qualifier + " " + base;
            add_substitution(out);
            return true;
        }
        switch (c) {
            case 'v':
                ++cur_.pos;
                out = "void";
                return true;
            case 'b':
                ++cur_.pos;
                out = "bool";
                return true;
            case 'c':
                ++cur_.pos;
                out = "char";
                return true;
            case 'a':
                ++cur_.pos;
                out = "signed char";
                return true;
            case 'h':
                ++cur_.pos;
                out = "unsigned char";
                return true;
            case 's':
                ++cur_.pos;
                out = "short";
                return true;
            case 't':
                ++cur_.pos;
                out = "unsigned short";
                return true;
            case 'i':
                ++cur_.pos;
                out = "int";
                return true;
            case 'j':
                ++cur_.pos;
                out = "unsigned int";
                return true;
            case 'l':
                ++cur_.pos;
                out = "long";
                return true;
            case 'm':
                ++cur_.pos;
                out = "unsigned long";
                return true;
            case 'x':
                ++cur_.pos;
                out = "long long";
                return true;
            case 'y':
                ++cur_.pos;
                out = "unsigned long long";
                return true;
            case 'n':
                ++cur_.pos;
                out = "__int128";
                return true;
            case 'o':
                ++cur_.pos;
                out = "unsigned __int128";
                return true;
            case 'f':
                ++cur_.pos;
                out = "float";
                return true;
            case 'd':
                ++cur_.pos;
                out = "double";
                return true;
            case 'e':
                ++cur_.pos;
                out = "long double";
                return true;
            case 'g':
                ++cur_.pos;
                out = "__float128";
                return true;
            case 'w':
                ++cur_.pos;
                out = "wchar_t";
                return true;
            case 'z':
                ++cur_.pos;
                out = "...";
                return true;
            case 'u': {
                ++cur_.pos;
                std::string ident;
                if (!parse_source_name(ident)) {
                    return false;
                }
                out = std::move(ident);
                add_substitution(out);
                return true;
            }
            case 'D': {
                if (cur_.peek_next() == 'd' || cur_.peek_next() == 'e' || cur_.peek_next() == 'f' ||
                    cur_.peek_next() == 'h') {
                    const char code = cur_.peek_next();
                    cur_.pos += 2;
                    if (code == 'd') {
                        out = "decimal64";
                    } else if (code == 'e') {
                        out = "decimal128";
                    } else if (code == 'f') {
                        out = "decimal32";
                    } else {
                        out = "decimal16";
                    }
                    return true;
                }
                break;
            }
            default:
                break;
        }

        NameInfo name;
        if (parse_name(name)) {
            out = name.text;
            add_substitution(out);
            return true;
        }

        if (!cur_.eof()) {
            out = "?";
            ++cur_.pos;
            return true;
        }
        return false;
    }

    bool parse_type_with_qualifiers(std::string& out) {
        bool is_const = false;
        bool is_volatile = false;
        bool is_restrict = false;
        while (cur_.peek() == 'K' || cur_.peek() == 'V' || cur_.peek() == 'r') {
            if (cur_.peek() == 'K') {
                is_const = true;
            } else if (cur_.peek() == 'V') {
                is_volatile = true;
            } else {
                is_restrict = true;
            }
            ++cur_.pos;
        }
        std::string base;
        if (!parse_type(base)) {
            return false;
        }
        if (is_const) {
            base = "const " + base;
        }
        if (is_volatile) {
            base = "volatile " + base;
        }
        if (is_restrict) {
            base = "restrict " + base;
        }
        out = std::move(base);
        add_substitution(out);
        return true;
    }

    bool parse_function_type(std::string& out) {
        if (!cur_.consume('F')) {
            return false;
        }
        bool extern_c = cur_.consume('Y');
        std::string ret;
        if (!parse_type(ret)) {
            return false;
        }
        std::vector<std::string> params;
        while (!cur_.eof() && cur_.peek() != 'E') {
            std::string param;
            if (!parse_type(param)) {
                return false;
            }
            params.push_back(std::move(param));
        }
        if (!cur_.consume('E')) {
            return false;
        }
        if (params.size() == 1 && params[0] == "void") {
            params.clear();
        }
        std::string result;
        result.reserve(ret.size() + 4);
        if (extern_c) {
            result.append("extern \"C\" ");
        }
        result.append(ret);
        result.append(" (");
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (i != 0) {
                result.append(", ");
            }
            result.append(params[i]);
        }
        result.push_back(')');
        out = std::move(result);
        add_substitution(out);
        return true;
    }

    bool parse_array_type(std::string& out) {
        if (!cur_.consume('A')) {
            return false;
        }
        std::string count;
        while (std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            count.push_back(cur_.peek());
            ++cur_.pos;
        }
        if (!cur_.consume('_')) {
            return false;
        }
        std::string elem;
        if (!parse_type(elem)) {
            return false;
        }
        if (count.empty()) {
            out = elem + "[]";
        } else {
            out = elem + "[" + count + "]";
        }
        add_substitution(out);
        return true;
    }

    bool parse_pointer_to_member(std::string& out) {
        if (!cur_.consume('M')) {
            return false;
        }
        std::string cls;
        if (!parse_type(cls)) {
            return false;
        }
        std::string member;
        if (!parse_type(member)) {
            return false;
        }
        out = member + " " + cls + "::*";
        add_substitution(out);
        return true;
    }

    bool parse_expression(std::string& out) {
        if (cur_.eof()) {
            return false;
        }
        if (cur_.peek() == 'L') {
            return parse_expr_primary(out);
        }
        if (cur_.peek() == 'T') {
            return parse_template_param(out);
        }
        if (cur_.peek() == 'S' || cur_.peek() == 'N' || std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            NameInfo name;
            if (parse_name(name)) {
                out = name.text;
                return true;
            }
        }
        if (cur_.peek() == 'X') {
            cur_.consume('X');
            if (!parse_expression(out)) {
                return false;
            }
            return cur_.consume('E');
        }
        if (cur_.pos + 1 >= cur_.text.size()) {
            return false;
        }
        const std::string code = cur_.text.substr(cur_.pos, 2);
        if (code == "cv") {
            cur_.pos += 2;
            std::string type;
            if (!parse_type(type)) {
                return false;
            }
            std::string expr;
            if (!parse_expression(expr)) {
                return false;
            }
            out = "(" + type + ")" + expr;
            return true;
        }
        if (code == "cl") {
            cur_.pos += 2;
            std::string callee;
            if (!parse_expression(callee)) {
                return false;
            }
            std::vector<std::string> args;
            while (!cur_.eof() && cur_.peek() != 'E') {
                std::string arg;
                if (!parse_expression(arg)) {
                    return false;
                }
                args.push_back(std::move(arg));
            }
            if (!cur_.consume('E')) {
                return false;
            }
            out = callee + "(";
            for (std::size_t i = 0; i < args.size(); ++i) {
                if (i != 0) {
                    out.append(", ");
                }
                out.append(args[i]);
            }
            out.push_back(')');
            return true;
        }
        if (code == "ix") {
            cur_.pos += 2;
            std::string base;
            if (!parse_expression(base)) {
                return false;
            }
            std::string idx;
            if (!parse_expression(idx)) {
                return false;
            }
            out = base + "[" + idx + "]";
            return true;
        }
        if (code == "qu") {
            cur_.pos += 2;
            std::string cond;
            std::string then_expr;
            std::string else_expr;
            if (!parse_expression(cond) || !parse_expression(then_expr) || !parse_expression(else_expr)) {
                return false;
            }
            out = cond + " ? " + then_expr + " : " + else_expr;
            return true;
        }

        static const struct {
            const char* code;
            const char* op;
            int arity;
            bool prefix;
        } kExprOps[] = {
            {"pl", "+", 2, false}, {"mi", "-", 2, false}, {"ml", "*", 2, false}, {"dv", "/", 2, false},
            {"rm", "%", 2, false}, {"an", "&", 2, false}, {"or", "|", 2, false}, {"eo", "^", 2, false},
            {"ls", "<<", 2, false}, {"rs", ">>", 2, false}, {"eq", "==", 2, false}, {"ne", "!=", 2, false},
            {"lt", "<", 2, false}, {"gt", ">", 2, false}, {"le", "<=", 2, false}, {"ge", ">=", 2, false},
            {"ss", "<=>", 2, false}, {"aa", "&&", 2, false}, {"oo", "||", 2, false}, {"cm", ",", 2, false},
            {"ps", "+", 1, true},   {"ng", "-", 1, true}, {"ad", "&", 1, true},  {"de", "*", 1, true},
            {"co", "~", 1, true},   {"nt", "!", 1, true}, {"pp", "++", 1, true}, {"mm", "--", 1, true},
        };

        for (const auto& op : kExprOps) {
            if (code == op.code) {
                cur_.pos += 2;
                if (op.arity == 1) {
                    std::string expr;
                    if (!parse_expression(expr)) {
                        return false;
                    }
                    if (op.prefix) {
                        out = std::string(op.op) + expr;
                    } else {
                        out = expr + op.op;
                    }
                    return true;
                }
                if (op.arity == 2) {
                    std::string lhs;
                    std::string rhs;
                    if (!parse_expression(lhs) || !parse_expression(rhs)) {
                        return false;
                    }
                    out = "(" + lhs + " " + op.op + " " + rhs + ")";
                    return true;
                }
            }
        }
        return false;
    }

    bool parse_expr_primary(std::string& out) {
        if (!cur_.consume('L')) {
            return false;
        }
        std::string type;
        if (!parse_type(type)) {
            return false;
        }
        std::string value;
        while (!cur_.eof() && cur_.peek() != 'E') {
            value.push_back(cur_.peek());
            ++cur_.pos;
        }
        if (!cur_.consume('E')) {
            return false;
        }
        if (type == "char" && !value.empty()) {
            out = "'" + value + "'";
        } else if (type == "bool" && (value == "0" || value == "1")) {
            out = (value == "1") ? "true" : "false";
        } else if (type == "void") {
            out = "{}";
        } else {
            out = value;
        }
        return true;
    }

    bool parse_number(std::size_t& value) {
        if (!std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            return false;
        }
        std::size_t result = 0;
        while (!cur_.eof() && std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            result = result * 10 + static_cast<std::size_t>(cur_.peek() - '0');
            ++cur_.pos;
        }
        value = result;
        return true;
    }

    bool parse_number(std::string& out) {
        if (!std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            return false;
        }
        std::string value;
        while (!cur_.eof() && std::isdigit(static_cast<unsigned char>(cur_.peek()))) {
            value.push_back(cur_.peek());
            ++cur_.pos;
        }
        out = std::move(value);
        return true;
    }

    bool parse_signed_number(std::string& out) {
        bool negative = false;
        if (cur_.peek() == 'n') {
            negative = true;
            ++cur_.pos;
        }
        std::string value;
        if (!parse_number(value)) {
            return false;
        }
        if (negative) {
            out = "-" + value;
        } else {
            out = std::move(value);
        }
        return true;
    }

    void add_substitution(const std::string& text) {
        if (text.empty()) {
            return;
        }
        substitutions_.push_back(text);
    }

    bool get_substitution(std::size_t index_from_last, std::string& out) const {
        if (index_from_last >= substitutions_.size()) {
            return false;
        }
        out = substitutions_[substitutions_.size() - 1 - index_from_last];
        return true;
    }

    Cursor cur_;
    std::vector<std::string> substitutions_;
};

}  // namespace

std::string symbol(const std::string& name) {
    if (name.empty()) {
        return name;
    }
    std::string out;
    ItaniumDemangler demangler(name);
    if (demangler.demangle(out)) {
        return out;
    }
    return name;
}

}  // namespace engine::demangle
