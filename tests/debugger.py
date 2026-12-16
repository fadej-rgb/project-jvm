"""Scripted BanditVM sessions. Commands and guest input must never share a stream."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

VM = Path(sys.argv.pop(1)).resolve()
ROOT = Path(__file__).resolve().parents[1]
EXAMPLES = ROOT / "examples"
FACTORIAL = EXAMPLES / "factorial.bvm.json"
INPUT = EXAMPLES / "factorial.txt"


class DebuggerTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.program = Path(tmp.name) / "program.bvm.json"

    def cli(self, *args, commands="", code=0, output=""):
        result = subprocess.run([VM, *args], input=commands, capture_output=True,
                                encoding="utf-8", timeout=10)
        self.assertEqual(result.returncode, code, result.stderr)
        self.assertEqual(result.stdout, output, result.stderr)
        return result.stderr

    def compile(self, source):
        subprocess.run([sys.executable, ROOT / "tools/compiler.py", "-g", source,
                        "-o", self.program], check=True, timeout=10)

    def test_recursive_next_and_finish(self):
        self.compile(EXAMPLES / "factorial.bandit")
        commands = (EXAMPLES / "factorial.debug").read_text(encoding="utf-8")
        log = self.cli("debug", self.program, "--input", INPUT, commands=commands, output="120\n")
        self.assertIn("breakpoint at factorial:10 CALL", log)
        self.assertIn(">* factorial:10 CALL 1 <factorial> (factorial.bandit:5:16)", log)
        self.assertIn("#0 factorial:10", log)
        self.assertIn("#1 main:2", log)
        self.assertIn("0 n: i64 = 5", log)
        self.assertIn("stack [5, 4]", log)
        self.assertIn("at factorial:11 MUL", log)
        self.assertIn("stack [5, 24]", log)
        self.assertIn("at main:2 PRINT", log)
        self.assertIn("stack [120]", log)
        self.assertIn("halted at main:3 HALT", log)

    def test_step_into_and_break_inside_next(self):
        log = self.cli("debug", "--input", INPUT, FACTORIAL, commands=
                       "step\nstep\nbreak factorial:10\ncontinue\ndelete factorial:10\n"
                       "break factorial:0\nnext\nframes\nlocals 1\nlocals\nstack 1\nquit\n")
        self.assertIn("at main:1 CALL", log)
        self.assertIn("at factorial:0 LOAD", log)
        self.assertIn("breakpoint at factorial:0 LOAD", log)
        self.assertIn("#1 factorial:11 MUL", log)
        self.assertIn("#2 main:2 PRINT", log)
        self.assertIn("0: i64 = 5", log)
        self.assertIn("0: i64 = 4", log)
        self.assertIn("stack [5]", log)

    def test_loop_and_bad_commands(self):
        commands = ("locals\nbreak main:4\nbreakpoints\ncontinue\nlocals\nstep extra\n"
                    "break main:20\nbreak unknown:1\ndelete main:7\nlocals 2\nbogus\n"
                    "where\nlocals\ncontinue\nlocals\ndelete main:4\ncontinue\nstep\ncontinue\nquit\n")
        log = self.cli("debug", EXAMPLES / "sum.bvm.json", "--input", INPUT,
                       commands=commands, output="15\n")
        self.assertIn("0: i64 = <uninitialized>", log)
        self.assertIn("breakpoints: main:4", log)
        self.assertEqual(log.count("breakpoint at main:4"), 2)
        self.assertEqual(log.count("error[debug]"), 6)
        self.assertEqual(log.count("0: i64 = 5"), 2)
        self.assertIn("0: i64 = 4", log)
        self.assertIn("1: i64 = 5", log)
        self.assertEqual(log.count("halted at main:19 HALT"), 3)

    def test_entry_breakpoint_and_no_guest_input(self):
        log = self.cli("debug", FACTORIAL, code=1, commands=
                       "help\nbreak main:0\ncontinue\ncontinue\nwhere\nstack\nstep\nquit\n")
        self.assertIn("--input FILE", log)
        self.assertEqual(log.count("breakpoint at main:0"), 1)
        self.assertEqual(log.count("expected input token"), 1)
        self.assertIn("failed at main:0 READ_I64", log)
        self.assertIn("stack []", log)

    def test_error_location_and_state(self):
        self.compile(EXAMPLES / "divide.bandit")
        zero = self.program.with_suffix(".txt")
        zero.write_text("0\n", encoding="utf-8")
        log = self.cli("run", self.program, commands="0\n", code=1)
        self.assertIn("divide.bandit:3:14", log)
        log = self.cli("debug", self.program, "--input", zero, code=1,
                       commands="break divide.bandit:3\nc\nlist\ndelete 3\nc\nstack\nlocals\nwhere\nc\nquit\n")
        self.assertIn("breakpoint at main:2 PUSH_I64 10", log)
        self.assertEqual(log.count("division by zero"), 1)
        self.assertIn("failed at main:4 DIV (divide.bandit:3:14)", log)
        self.assertIn("0 divisor: i64 = 0", log)
        self.assertIn("stack [10, 0]", log)

    def test_variable_scopes_and_unreachable_code(self):
        source = self.program.with_suffix(".bandit")
        source.write_text("""fn choose(a: bool) -> i64 {
    if (a) { return 5; let gone: i64 = 3; }
    let x: i64 = 1;
    { let x: bool = true;
      print(x);
    }
    return x;
}
main { print(choose(false)); }
""", encoding="utf-8")
        self.compile(source)
        log = self.cli("debug", self.program, commands="b 5\nb 7\nc\nlocals\nc\nlocals\nc\nq\n",
                       output="true\n1\n")
        self.assertEqual(log.count(" x: bool = true"), 1)
        self.assertEqual(log.count(" x: i64 = 1"), 2)
        self.assertNotIn("gone", log)

    def test_reject_invalid_debug_metadata(self):
        self.compile(EXAMPLES / "sum.bandit")
        data = json.loads(self.program.read_bytes())
        info = data["functions"][1]["debug"]
        for field, invalid in [("positions", []), ("positions", [[0, 1]] * len(info["positions"])),
                               ("locals", info["locals"] * 2), ("source", "")]:
            with self.subTest(field=field):
                old = info[field]
                info[field] = invalid
                self.program.write_text(json.dumps(data), encoding="utf-8")
                info[field] = old
                log = self.cli("debug", self.program, commands="continue\n", code=1)
                self.assertIn("error[load]", log)
                self.assertIn("sum_to: debug:", log)

    def test_verify_before_debug_and_cli(self):
        log = self.cli("debug", EXAMPLES / "invalid-stack.bvm.json", commands="step\n", code=1)
        self.assertTrue(log.startswith("error[verify]"), log)
        self.assertNotIn("at main:0", log)
        self.assertIn("usage:", self.cli("debug", FACTORIAL, "--input", code=2))
        self.assertIn("cannot open", self.cli("debug", FACTORIAL, "--input", self.program, code=1))

    def test_long_running_programs_yield_control(self):
        data = json.loads(FACTORIAL.read_bytes())
        data["functions"][1]["code"] = [["LOAD", 0], ["CALL", 1], ["RET"]]
        self.program.write_text(json.dumps(data), encoding="utf-8")
        log = self.cli("debug", self.program, "--input", INPUT, commands="continue\nlocals\nquit\n")
        self.assertIn("frame limit", log)
        self.assertIn("0: i64 = 5", log)
        data["functions"][0]["code"] = [["JMP", 0]]
        self.program.write_text(json.dumps(data), encoding="utf-8")
        log = self.cli("debug", self.program, commands="continue\nstep\nquit\n")
        self.assertIn("paused after 100000 instructions", log)
        self.assertEqual(log.count("at main:0 JMP 0"), 3)


if __name__ == "__main__":
    unittest.main()
