"""End-to-end checks across the compiler, bytecode tools and interpreter."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "examples"
COMPILER = ROOT / "tools/compiler.py"
VM = Path(sys.argv.pop(1)).resolve()


class IntegrationTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.work = Path(directory.name)
        self.program = self.work / "output.bvm.json"

    def invoke(self, *args, stdin="", code=0, output="", trace=False):
        result = subprocess.run(args, input=stdin, capture_output=True, encoding="utf-8",
                                cwd=self.work, timeout=10)
        self.assertEqual(result.returncode, code, result.stderr)
        if output is not None:
            self.assertEqual(result.stdout, output)
        if code == 0 and not trace:
            self.assertEqual(result.stderr, "")
        return result

    def compile(self, source, code=0):
        return self.invoke(sys.executable, COMPILER, source, "-o", self.program, code=code)

    def test_factorial_from_source(self):
        self.compile(EXAMPLES / "factorial.bandit")
        self.invoke(VM, "verify", self.program)
        self.invoke(VM, "run", self.program, stdin="5\n", output="120\n")
        log = self.invoke(VM, "run", "--trace", self.program, stdin="5\n",
                          output="120\n", trace=True).stderr
        self.assertIn("factorial:10 CALL [5, 4]\nfactorial:0 LOAD []\n", log)
        self.assertIn("factorial:11 MUL [5, 24]\nfactorial:12 RET [120]\n", log)

    def test_trace_loop(self):
        program = EXAMPLES / "sum.bvm.json"
        log = self.invoke(VM, "run", "--trace", program, stdin="2\n",
                          output="3\n", trace=True).stderr
        self.assertEqual(log.count("main:16 JMP []\nmain:4 PUSH_I64 []\n"), 2)
        self.assertIn("main:10 ADD [2, 1]\nmain:11 STORE [3]\n", log)

    def test_input_dependent_error(self):
        self.compile(EXAMPLES / "divide.bandit")
        self.invoke(VM, "verify", self.program)
        self.invoke(VM, "run", self.program, stdin="-3", output="-3\n")
        error = self.invoke(VM, "run", self.program, stdin="0", code=1).stderr
        self.assertIn("error[runtime]", error)
        self.assertIn("output.bvm.json:main:4: division by zero", error)

    def test_long_expressions(self):
        source = self.work / "chain.bandit"
        source.write_text("main { print(1500" + " - 1" * 1200 + ");\n"
                          "print(false" + " && read() > 0" * 600 + "); }", encoding="utf-8")
        self.compile(source)
        self.invoke(VM, "run", self.program, output="300\nfalse\n")

    def test_source_diagnostics(self):
        source = self.work / "bad.bandit"
        for text, diagnostic in [
            (b"main {\r\n    \xff\r\n}", r"2:5: invalid UTF-8"),
            (b"main { print(" + b"(" * 2000 + b"1" + b")" * 2000 + b"); }",
             r"1:\d+: source nesting is too deep"),
            (b"main { print(1 + 2 + false); }", r"1:22: expected i64, found bool"),
            (b"main { print(read(1)); }", r"1:14: read expects no arguments"),
        ]:
            with self.subTest(diagnostic=diagnostic):
                source.write_bytes(text)
                error = self.compile(source, code=1).stderr
                self.assertRegex(error, r"^error\[compile\] .*bad\.bandit:" + diagnostic)

    def test_invalid_json(self):
        valid = (EXAMPLES / "branch.bvm.json").read_bytes()
        for data, message in [
            (valid + b"\0trailing", "NUL byte"),
            (b'{"entry":1,' + valid[1:], "duplicate JSON key"),
            (valid.replace(b'"name"', b'"na\\u006de":"other","name"'), "duplicate JSON key"),
        ]:
            self.program.write_bytes(data)
            error = self.invoke(VM, "run", "--trace", self.program, code=1).stderr
            self.assertTrue(error.startswith("error[load]"), error)
            self.assertIn(message, error)

    def test_link_and_reassemble(self):
        for name in ("app", "math"):
            self.invoke(VM, "assemble", "--module", EXAMPLES / f"{name}.bvasm",
                        "-o", f"{name}.bvo.json")
        link = (VM, "link", "--entry", "app.main", "math.bvo.json", "app.bvo.json",
                "-o", self.program)
        self.invoke(*link)
        original = self.program.read_bytes()
        assembly = self.invoke(VM, "disassemble", self.program, output=None).stdout
        self.assertIn('CALL "math.twice"', assembly)
        (self.work / "linked.bvasm").write_text(assembly, encoding="utf-8")
        self.invoke(VM, "assemble", "linked.bvasm", "-o", "linked.bvm.json")
        self.assertEqual(json.loads(original), json.loads((self.work / "linked.bvm.json").read_bytes()))
        self.invoke(VM, "run", "linked.bvm.json", stdin="21", output="42\n")

        module = self.work / "app.bvo.json"
        module.write_bytes(b'{"imports":[],' + module.read_bytes()[1:])
        error = self.invoke(*link, code=1).stderr
        self.assertIn('error[link] app.bvo.json: duplicate JSON key "imports"', error)
        self.assertEqual(self.program.read_bytes(), original)


if __name__ == "__main__":
    unittest.main()
