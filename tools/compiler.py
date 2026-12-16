from __future__ import annotations

import argparse
import json
import re
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Union


KEYWORDS = set("fn main let if else while return read print i64 bool true false".split())
TOKEN_PATTERN = re.compile(
    r"(?P<newline>\n)|(?P<space>[ \t]+)|(?P<comment>//[^\n]*)"
    r"|(?P<integer>[0-9]+)|(?P<name>[a-zA-Z_][a-zA-Z_0-9]*)"
    r"|(?P<symbol>->|==|!=|<=|>=|&&|\|\||[-{}():;,=+*/<>!])|(?P<invalid>.)"
)
PRECEDENCE = {
    "||": 1,
    "&&": 2,
    "==": 3, "!=": 3,
    "<": 4, "<=": 4, ">": 4, ">=": 4,
    "+": 5, "-": 5,
    "*": 6, "/": 6,
}
ARITHMETIC = {"+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV"}


@dataclass(frozen=True)
class Token:
    kind: str
    text: str
    line: int
    column: int


class SourceError(Exception):
    def __init__(self, token: Token, message: str):
        super().__init__(message)
        self.token = token


def lex(source: str) -> list[Token]:
    tokens = []
    line = 1
    line_start = 0
    for match in TOKEN_PATTERN.finditer(source):
        kind = match.lastgroup
        text = match.group()
        if kind == "newline":
            line += 1
            line_start = match.end()
            continue
        if kind in {"space", "comment"}:
            continue
        if kind == "symbol" or text in KEYWORDS:
            kind = text
        token = Token(kind, text, line, match.start() - line_start + 1)
        if kind == "invalid":
            raise SourceError(token, f"unexpected character {text!r}")
        tokens.append(token)
    tokens.append(Token("end", "", line, len(source) - line_start + 1))
    return tokens


@dataclass
class Expr:
    token: Token


@dataclass
class Literal(Expr):
    value: int | bool


class Name(Expr):
    pass


@dataclass
class Call(Expr):
    args: list[Expr]


@dataclass
class Unary(Expr):
    operand: Expr


@dataclass
class Binary(Expr):
    left: Expr
    right: Expr


@dataclass
class Block:
    statements: list[Statement]
    end: Token


@dataclass
class Let:
    name: Token
    type: str
    value: Expr


@dataclass
class Assign:
    name: Token
    value: Expr


@dataclass
class Print:
    token: Token
    value: Expr


@dataclass
class Return:
    token: Token
    value: Expr


@dataclass
class If:
    token: Token
    condition: Expr
    then: Block
    otherwise: Block | None


@dataclass
class While:
    token: Token
    condition: Expr
    body: Block


Statement = Union[Block, Let, Assign, Print, Return, If, While]


@dataclass
class Parameter:
    name: Token
    type: str


@dataclass
class Function:
    name: Token
    params: list[Parameter]
    result: str
    body: Block


class Parser:
    def __init__(self, tokens: list[Token]):
        self.tokens = tokens
        self.pos = 0

    def peek(self) -> Token:
        return self.tokens[self.pos]

    def take(self) -> Token:
        token = self.peek()
        self.pos += 1
        return token

    def accept(self, kind: str) -> Token | None:
        if self.peek().kind == kind:
            return self.take()
        return None

    def expect(self, kind: str) -> Token:
        token = self.accept(kind)
        if token is not None:
            return token
        actual = self.peek()
        expected = "an identifier" if kind == "name" else repr(kind)
        found = repr(actual.text) if actual.text else "end of file"
        raise SourceError(actual, f"expected {expected}, found {found}")

    def parse_type(self) -> str:
        if self.peek().kind not in {"i64", "bool"}:
            raise SourceError(self.peek(), "expected type 'i64' or 'bool'")
        return self.take().kind

    def parse_program(self) -> list[Function]:
        main = None
        functions = []
        while self.peek().kind != "end":
            if self.peek().kind == "main":
                token = self.take()
                if main is not None:
                    raise SourceError(token, "duplicate main block")
                main = Function(token, [], "void", self.parse_block())
            else:
                functions.append(self.parse_function())
        if main is None:
            raise SourceError(self.peek(), "missing main block")
        return [main, *functions]

    def parse_function(self) -> Function:
        self.expect("fn")
        name = self.expect("name")
        self.expect("(")
        params = []
        if self.peek().kind != ")":
            while True:
                param = self.expect("name")
                self.expect(":")
                params.append(Parameter(param, self.parse_type()))
                if self.accept(",") is None:
                    break
        self.expect(")")
        self.expect("->")
        result = self.parse_type()
        return Function(name, params, result, self.parse_block())

    def parse_block(self) -> Block:
        self.expect("{")
        statements = []
        while self.peek().kind not in {"}", "end"}:
            statements.append(self.parse_statement())
        return Block(statements, self.expect("}"))

    def parse_statement(self) -> Statement:
        token = self.peek()
        if token.kind == "{":
            return self.parse_block()
        self.take()
        if token.kind == "if":
            condition = self.parse_group()
            then = self.parse_block()
            otherwise = self.parse_block() if self.accept("else") else None
            return If(token, condition, then, otherwise)
        if token.kind == "while":
            return While(token, self.parse_group(), self.parse_block())
        if token.kind == "let":
            name = self.expect("name")
            self.expect(":")
            type_ = self.parse_type()
            self.expect("=")
            statement = Let(name, type_, self.parse_expr())
        elif token.kind == "name":
            self.expect("=")
            statement = Assign(token, self.parse_expr())
        elif token.kind == "print":
            statement = Print(token, self.parse_group())
        elif token.kind == "return":
            statement = Return(token, self.parse_expr())
        else:
            raise SourceError(token, f"expected a statement, found {token.text!r}")
        self.expect(";")
        return statement

    def parse_group(self) -> Expr:
        self.expect("(")
        expr = self.parse_expr()
        self.expect(")")
        return expr

    def parse_expr(self, minimum_precedence: int = 1) -> Expr:
        left = self.parse_operand()
        while PRECEDENCE.get(self.peek().kind, 0) >= minimum_precedence:
            operator = self.take()
            right = self.parse_expr(PRECEDENCE[operator.kind] + 1)
            left = Binary(operator, left, right)
        return left

    def parse_operand(self) -> Expr:
        token = self.peek()
        if token.kind == "(":
            return self.parse_group()
        self.take()
        if token.kind == "integer":
            return Literal(token, integer(token))
        if token.kind in {"true", "false"}:
            return Literal(token, token.kind == "true")
        if token.kind == "-" and self.peek().kind == "integer":
            return Literal(token, integer(self.take(), negative=True))
        if token.kind in {"-", "+", "!"}:
            return Unary(token, self.parse_operand())
        if token.kind in {"name", "read"}:
            if token.kind == "name" and self.peek().kind != "(":
                return Name(token)
            self.expect("(")
            args = []
            if self.peek().kind != ")":
                while True:
                    args.append(self.parse_expr())
                    if self.accept(",") is None:
                        break
            self.expect(")")
            return Call(token, args)
        found = repr(token.text) if token.text else "end of file"
        raise SourceError(token, f"expected an expression, found {found}")


def integer(token: Token, negative: bool = False) -> int:
    limit = "9223372036854775808" if negative else "9223372036854775807"
    digits = token.text.lstrip("0") or "0"
    if len(digits) > len(limit) or (len(digits) == len(limit) and digits > limit):
        raise SourceError(token, "integer literal is outside the i64 range")
    return -int(digits) if negative else int(digits)


def require_type(actual: str, expected: str, token: Token) -> None:
    if actual != expected:
        raise SourceError(token, f"expected {expected}, found {actual}")


class Emitter:
    def __init__(self, function: Function, functions: dict[str, tuple[int, Function]],
                 debug_source: str | None = None):
        self.function = function
        self.functions = functions
        self.scopes = [{}]
        self.locals = []
        self.code = []
        self.debug_source = debug_source
        self.positions = []
        self.names = {}
        self.comparison_slots = None
        for slot, param in enumerate(function.params):
            self.declare(param.name, param.type, slot)

    def compile(self) -> dict:
        self.current_token = self.function.name
        try:
            falls_through = self.emit_block(self.function.body, nested=False)
        except RecursionError:
            raise SourceError(self.current_token, "source nesting is too deep") from None
        if self.function.result == "void":
            self.emit(self.function.body.end, "HALT")
        elif falls_through:
            raise SourceError(self.function.name, "missing return on some paths")
        result = {
            "name": self.function.name.text,
            "params": [param.type for param in self.function.params],
            "result": self.function.result,
            "locals": self.locals,
            "code": self.code,
        }
        if self.debug_source:
            size = len(self.code)
            result["debug"] = {
                "source": self.debug_source,
                "positions": self.positions,
                "locals": [dict(item, end=min(size, item.get("end", size)))
                           for item in self.names.values() if item["start"] < size],
            }
        return result

    def emit(self, token: Token, opcode: str, *operands: int | bool) -> int:
        index = len(self.code)
        self.code.append([opcode, *operands])
        if self.debug_source:
            self.positions.append([token.line, token.column])
        return index

    def patch_jump(self, jump: int) -> None:
        self.code[jump][1] = len(self.code)

    def allocate_local(self, type_: str) -> int:
        slot = len(self.function.params) + len(self.locals)
        self.locals.append(type_)
        return slot

    def declare(self, name: Token, type_: str, slot: int) -> None:
        if name.text in self.scopes[-1]:
            raise SourceError(name, f"duplicate declaration of {name.text!r}")
        self.scopes[-1][name.text] = (slot, type_)
        if self.debug_source:
            self.names[slot] = {"slot": slot, "name": name.text, "start": len(self.code)}

    def variable(self, name: Token) -> tuple[int, str]:
        for scope in reversed(self.scopes):
            if name.text in scope:
                return scope[name.text]
        raise SourceError(name, f"unknown variable {name.text!r}")

    def emit_block(self, block: Block, nested: bool = True) -> bool:
        if nested:
            self.scopes.append({})
        terminal_end = None
        for statement in block.statements:
            falls_through = self.emit_statement(statement)
            if not falls_through and terminal_end is None:
                terminal_end = len(self.code)
                terminal_slots = len(self.function.params) + len(self.locals)
        # Check unreachable source statements but omit their bytecode.
        if terminal_end is not None:
            del self.code[terminal_end:]
            del self.positions[terminal_end:]
            # A later branch may reuse these PCs. Drop names from discarded code.
            if self.debug_source:
                for slot in range(terminal_slots, len(self.function.params) + len(self.locals)):
                    self.names.pop(slot, None)
        if nested:
            scope = self.scopes.pop()
            if self.debug_source:
                for slot, _ in scope.values():
                    if slot in self.names:
                        self.names[slot]["end"] = len(self.code)
        return terminal_end is None

    def emit_statement(self, statement: Statement) -> bool:
        if isinstance(statement, Block):
            return self.emit_block(statement)
        if isinstance(statement, Let):
            self.emit_typed(statement.value, statement.type)
            slot = self.allocate_local(statement.type)
            self.declare(statement.name, statement.type, slot)
            self.emit(statement.name, "STORE", slot)
        elif isinstance(statement, Assign):
            slot, type_ = self.variable(statement.name)
            self.emit_typed(statement.value, type_)
            self.emit(statement.name, "STORE", slot)
        elif isinstance(statement, Print):
            self.emit_expr(statement.value)
            self.emit(statement.token, "PRINT")
        elif isinstance(statement, Return):
            if self.function.result == "void":
                raise SourceError(statement.token, "return is only allowed in a function")
            self.emit_typed(statement.value, self.function.result)
            self.emit(statement.token, "RET")
            return False
        elif isinstance(statement, If):
            return self.emit_if(statement)
        elif isinstance(statement, While):
            repeat = len(self.code)
            self.emit_typed(statement.condition, "bool")
            exit_jump = self.emit(statement.token, "JMP_IF_FALSE", 0)
            if self.emit_block(statement.body):
                self.emit(statement.body.end, "JMP", repeat)
            self.patch_jump(exit_jump)
        else:
            raise AssertionError("unknown statement")
        return True

    def emit_if(self, statement: If) -> bool:
        self.emit_typed(statement.condition, "bool")
        alternate = self.emit(statement.token, "JMP_IF_FALSE", 0)
        then_falls_through = self.emit_block(statement.then)
        if statement.otherwise is None:
            self.patch_jump(alternate)
            return True
        end_jump = self.emit(statement.then.end, "JMP", 0) if then_falls_through else None
        self.patch_jump(alternate)
        else_falls_through = self.emit_block(statement.otherwise)
        if end_jump is not None:
            self.patch_jump(end_jump)
        return then_falls_through or else_falls_through

    def emit_typed(self, expression: Expr, expected: str) -> None:
        require_type(self.emit_expr(expression), expected, expression.token)

    def emit_expr(self, expression: Expr) -> str:
        self.current_token = expression.token
        if isinstance(expression, Literal):
            if isinstance(expression.value, bool):
                self.emit(expression.token, "PUSH_BOOL", expression.value)
                return "bool"
            self.emit(expression.token, "PUSH_I64", expression.value)
            return "i64"
        if isinstance(expression, Name):
            slot, type_ = self.variable(expression.token)
            self.emit(expression.token, "LOAD", slot)
            return type_
        if isinstance(expression, Call):
            return self.emit_call(expression)
        if isinstance(expression, Unary):
            return self.emit_unary(expression)
        if isinstance(expression, Binary):
            return self.emit_binary(expression)
        raise AssertionError("unknown expression")

    def emit_call(self, call: Call) -> str:
        name = call.token.text
        if name == "read":
            if call.args:
                raise SourceError(call.token, "read expects no arguments")
            self.emit(call.token, "READ_I64")
            return "i64"
        if name not in self.functions:
            raise SourceError(call.token, f"unknown function {name!r}")
        index, function = self.functions[name]
        if len(call.args) != len(function.params):
            raise SourceError(call.token, f"{name!r} expects {len(function.params)} argument(s)")
        for arg, param in zip(call.args, function.params):
            self.emit_typed(arg, param.type)
        self.emit(call.token, "CALL", index)
        return function.result

    def emit_unary(self, expression: Unary) -> str:
        op = expression.token.kind
        if op == "!":
            self.emit_typed(expression.operand, "bool")
            self.invert_bool(expression.token)
            return "bool"
        if op == "-":
            self.emit(expression.token, "PUSH_I64", 0)
        self.emit_typed(expression.operand, "i64")
        if op == "-":
            self.emit(expression.token, "SUB")
        return "i64"

    def invert_bool(self, token: Token) -> None:
        self.emit(token, "PUSH_BOOL", False)
        self.emit(token, "EQ")

    def emit_binary(self, expression: Binary) -> str:
        # A flat sequence such as a - b - c has a left-deep AST. Evaluate that
        # spine iteratively, preserving source order and short-circuit jumps.
        pending = []
        left = expression
        while isinstance(left, Binary):
            pending.append(left)
            left = left.left
        result = self.emit_expr(left)
        for binary in reversed(pending):
            result = self.emit_binary_rhs(binary, result)
        return result

    def emit_binary_rhs(self, expression: Binary, left_type: str) -> str:
        op = expression.token.kind
        left, right = expression.left, expression.right
        if op in {"||", "&&"}:
            require_type(left_type, "bool", left.token)
            self.emit_short_circuit(expression.token, right)
            return "bool"
        if op in {"==", "!="}:
            self.emit_typed(right, left_type)
            self.emit(expression.token, "EQ")
            if op == "!=":
                self.invert_bool(expression.token)
            return "bool"
        require_type(left_type, "i64", left.token)
        self.emit_typed(right, "i64")
        if op in ARITHMETIC:
            self.emit(expression.token, ARITHMETIC[op])
            return "i64"
        if op in {">", "<="}:
            self.reverse_comparison_operands(expression.token)
        self.emit(expression.token, "LT")
        if op in {"<=", ">="}:
            self.invert_bool(expression.token)
        return "bool"

    def reverse_comparison_operands(self, token: Token) -> None:
        # LT compares in stack order. Spill only after both operands are evaluated.
        if self.comparison_slots is None:
            self.comparison_slots = self.allocate_local("i64"), self.allocate_local("i64")
        right, left = self.comparison_slots
        self.emit(token, "STORE", right)
        self.emit(token, "STORE", left)
        self.emit(token, "LOAD", right)
        self.emit(token, "LOAD", left)

    def emit_short_circuit(self, token: Token, right: Expr) -> None:
        op = token.kind
        alternate = self.emit(token, "JMP_IF_FALSE", 0)
        if op == "||":
            self.emit(token, "PUSH_BOOL", True)
        else:
            self.emit_typed(right, "bool")
        end_jump = self.emit(token, "JMP", 0)
        self.patch_jump(alternate)
        if op == "||":
            self.emit_typed(right, "bool")
        else:
            self.emit(token, "PUSH_BOOL", False)
        self.patch_jump(end_jump)


def compile_source(source: str, debug_source: str | None = None) -> dict:
    parser = Parser(lex(source))
    try:
        functions = parser.parse_program()
    except RecursionError:
        raise SourceError(parser.peek(), "source nesting is too deep") from None
    signatures = {}
    for index, function in enumerate(functions):
        name = function.name.text
        if name in signatures:
            raise SourceError(function.name, f"duplicate function {name!r}")
        signatures[name] = (index, function)
    return {
        "version": 1,
        "entry": 0,
        "functions": [Emitter(function, signatures, debug_source).compile() for function in functions],
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Compile Bandit source (.bandit) to BanditVM bytecode (.bvm.json).")
    parser.add_argument("source", type=Path)
    parser.add_argument("-g", "--debug", action="store_true",
                        help="include source positions and local variable names")
    parser.add_argument("-o", "--output", required=True, type=Path)
    args = parser.parse_args()
    try:
        source = args.source.read_text(encoding="utf-8-sig")
        program = compile_source(source, args.source.name if args.debug else None)
    except SourceError as error:
        token = error.token
        print(f"error[compile] {args.source}:{token.line}:{token.column}: {error}", file=sys.stderr)
        return 1
    except UnicodeDecodeError as error:
        prefix = error.object[:error.start].decode("utf-8-sig").replace("\r\n", "\n").replace("\r", "\n")
        line = prefix.count("\n") + 1
        column = len(prefix) - prefix.rfind("\n")
        print(f"error[compile] {args.source}:{line}:{column}: invalid UTF-8", file=sys.stderr)
        return 1
    except (OSError, UnicodeError) as error:
        print(f"error[compile] {args.source}: {error}", file=sys.stderr)
        return 1
    try:
        args.output.write_text(json.dumps(program, indent=2) + "\n", encoding="utf-8")
    except OSError as error:
        print(f"error[compile] {args.output}: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
