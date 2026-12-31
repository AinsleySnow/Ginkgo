#!/usr/bin/env python3

"""Run the Ginkgo language tests."""

import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path


TESTS_DIR = Path(__file__).resolve().parent
REPO_DIR = TESTS_DIR.parent
BUILD_DIR = REPO_DIR / "build"
GINKGO = BUILD_DIR / "bin" / "Ginkgo"

GREEN = "\033[0;32m"
RED = "\033[0;31m"
RESET = "\033[0;0m"


@dataclass
class TestCase:
    name: str = ''
    sources: list[str] = None
    parameters: list[str] = None


def run_checked(command: list[str], cwd: Path) -> None:
    result = subprocess.run(command, cwd=cwd)
    if result.returncode != 0:
        raise SystemExit(result.returncode)


def ensure_build() -> None:
    if not BUILD_DIR.is_dir():
        BUILD_DIR.mkdir(parents=True)
        run_checked(["cmake", ".."], BUILD_DIR)
    if not GINKGO.is_file():
        run_checked(["cmake", "--build", str(BUILD_DIR), "-j", "10"], BUILD_DIR)


def read_nonempty_lines(path: Path) -> list[str]:
    if not path.is_file():
        return []
    return [line.strip() for line in path.read_text().splitlines() if line.strip()]


def read_test_dirs() -> list[str]:
    dirs_file = TESTS_DIR / "dirs.txt"
    if not dirs_file.is_file():
        print("Missing dirs.txt. Abort.")
        raise SystemExit(1)
    return read_nonempty_lines(dirs_file)


def parse_hint_decorator(toks: list[str]) -> TestCase:
    tc = TestCase()
    tc.name = toks[0]
    i = 1
    while i < len(toks):
        if toks[i] == ':':
            j = i + 1
            while i < len(toks):
                i += 1
                if toks[i] == ';':
                    break
            else:
                print(f"Missing ';' in hints.txt for test {tc.name}. Skip test {tc.name}.")
                return None
            tc.sources = toks[j:i]

        elif toks[i] == '<':
            j = i + 1
            while i < len(toks):
                i += 1
                if toks[i] == ';':
                    break
            else:
                print(f"Missing ';' in hints.txt for test {tc.name}. Skip test {tc.name}.")
                return None
            tc.parameters = toks[j:i]

        i += 1

    if not tc.sources:
        tc.sources = [f"{tc.name}.c"]
    return tc


def read_hints(directory: Path) -> list[TestCase]:
    tests = []
    for line in read_nonempty_lines(directory / "hints.txt"):
        words = line.split()
        tc = parse_hint_decorator(words)
        if tc:
            tests.append(tc)
    return tests


def report_result(passed: bool) -> None:
    if passed:
        print(f"{GREEN}OK{RESET}")
    else:
        print(f"{RED}FAILED{RESET}")


def run_test(directory: Path, test: TestCase, show_output: bool) -> bool:
    output = directory / "a.out"
    print(f"testing {test.name}... ", end="", flush=True)

    output.unlink(missing_ok=True)
    command = [
        str(GINKGO),
        "-I",
        str(TESTS_DIR),
        *test.sources,
        "-o",
        "a.out",
    ]
    compile_result = subprocess.run(command, cwd=directory)

    passed = False
    if compile_result.returncode == 0 and output.is_file():
        stdin_text = None
        if test.parameters:
            stdin_text = " ".join(test.parameters) + "\n"

        run_result = subprocess.run(
            ["./a.out"],
            cwd=directory,
            input=stdin_text,
            text=True,
            stdout=None if show_output else subprocess.DEVNULL,
            stderr=None if show_output else subprocess.DEVNULL,
        )
        passed = run_result.returncode == 0

    output.unlink(missing_ok=True)
    report_result(passed)
    return passed


def run_test_directory(directory: Path) -> tuple[int, int]:
    if not directory.is_dir():
        return 0, 0

    succeeded = 0
    failed = 0
    for test in read_hints(directory):
        if run_test(directory, test, show_output=False):
            succeeded += 1
        else:
            failed += 1
    return succeeded, failed


def find_test(name: str, directories: list[str]) -> tuple[Path, TestCase] | None:
    for dirname in directories:
        directory = TESTS_DIR / dirname
        for test in read_hints(directory):
            if test.name == name:
                return directory, test
    return None


def run_test_by_name(name: str, directories: list[str]) -> tuple[int, int]:
    found = find_test(name, directories)
    if found is None:
        return 0, 0

    directory, test = found
    passed = run_test(directory, test, show_output=True)
    return (1, 0) if passed else (0, 1)


def run_argument(argument: str, directories: list[str]) -> tuple[int, int]:
    directory = Path(argument)
    if not directory.is_dir():
        directory = TESTS_DIR / argument

    if directory.is_dir():
        return run_test_directory(directory)
    return run_test_by_name(argument, directories)


def main(arguments: list[str]) -> int:
    ensure_build()
    directories = read_test_dirs()

    succeeded = 0
    failed = 0
    if not arguments:
        for dirname in directories:
            dir_succeeded, dir_failed = run_test_directory(TESTS_DIR / dirname)
            succeeded += dir_succeeded
            failed += dir_failed
    else:
        for argument in arguments:
            arg_succeeded, arg_failed = run_argument(argument, directories)
            succeeded += arg_succeeded
            failed += arg_failed

    total = succeeded + failed
    print(f"{total} case(s) are tested, {succeeded} succeeded and {failed} failed.")
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
