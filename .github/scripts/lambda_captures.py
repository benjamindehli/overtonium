"""Finds lambdas that read a local constant left out of their capture list.

MSVC is the one compiler that refuses these. Reading a `constexpr` local inside
a lambda falls outside odr-use, so the standard lets the lambda read it
uncaptured and gcc and clang compile it happily. MSVC raises C3493 and
refuses it, which means the fault first shows up in the Windows job: it is the one compiler
in the matrix that sees it, it runs last, and it takes twenty minutes to say
so.

It has cost two round trips already. The first was 23 September 2026, the
second five days later in eleven lambdas written since. This is here so the
third is caught on push.

Reading that output is the other half of it. One lambda that fails to compile
makes every call to it an `<error type>`, so MSVC reports C2064, C2110, C2737
and C3536 all over the file and stops at a hundred errors. The lines it names
are mostly consequences. This names causes.

Four things it deliberately passes, each of which it flagged on an early run
over this repository:

  A static class member. `Character.h` keeps its constants that way precisely
  so its lambdas can read them, since a lambda reads a static member
  directly from the class.

  A constant at namespace scope, which is most of them. A lambda reads those
  directly too, and telling one from a local means knowing whether the braces
  around it belong to a function or to a namespace.

  A constant outside the lambda's scope, such as a local of a different
  function further up the file. Only declarations inside a block that encloses
  the lambda, and written before it, are in scope.

  A name that belongs to something else: `v.first` is a member of `v`, and a
  lambda that declares its own copy of a name reads that copy.

    lambda_captures.py [paths...]

Defaults to Source and Tests. Exits non-zero if it finds anything, and prints
one line per lambda saying what it reads and would have to capture.
"""

import re
import sys
from pathlib import Path

# A capture list opening with & or = takes whatever it needs, so only the ones
# naming their captures can be short of one.
LAMBDA = re.compile(r"\[([^\]\[]*)\]\s*(?:\([^)]*\))?\s*(?:mutable\s*)?"
                    r"(?:->\s*[\w:<>,&*\s]+?\s*)?\{")

CONSTEXPR = re.compile(r"(?<!\w)constexpr\s+(?:[\w:]+\s+)+(\w+)\s*=")

# What the braces belong to, read off the statement that opens them.
TYPE_OR_NAMESPACE = re.compile(r"\b(?:namespace|class|struct|union|enum)\b")

WORD = re.compile(r"\b[A-Za-z_]\w*\b")

# A name being declared: a type right before it, a word or a template closed
# against the word it belongs to, then the name and what can follow one. It
# used to be anything made of words, spaces and angle brackets before the
# name, which read `s < kStrings)` as a declaration of kStrings, took the
# lambda to be reading its own, and let a C3493 through to the Windows job on
# 14 October 2026. A keyword that takes an expression is excluded from the
# type position.
DECLARED = (r"(?:\b(?!(?:return|case|sizeof|throw|else|new|delete|co_return|"
            r"co_yield|goto)\b)[A-Za-z_]\w*|\w<[^<>;(){{}}]*>)"
            r"(?:\s+|\s*[*&]+\s*)\b{}\s*[=;,)\[{{(]")


def stripped(text: str) -> str:
    """The same text with comments and literals blanked out.

    Offsets and newlines are kept, so line numbers still work. Left as it is,
    the text would have a brace judged by whatever happens to precede it, and
    `} // namespace` at the end of one block makes the next function look like a namespace, which
    is how this check first came to pass everything it was given.
    """
    out = list(text)
    i, n = 0, len(text)

    while i < n:
        two = text[i:i + 2]

        if two == "//":
            while i < n and text[i] != "\n":
                out[i] = " "
                i += 1
        elif two == "/*":
            while i < n and text[i:i + 2] != "*/":
                if text[i] != "\n":
                    out[i] = " "
                i += 1
            for _ in range(2):
                if i < n:
                    out[i] = " "
                    i += 1
        elif text[i] in "\"'":
            quote = text[i]
            out[i] = " "
            i += 1
            while i < n and text[i] != quote:
                if text[i] == "\\":
                    out[i] = " "
                    i += 1
                if i < n and text[i] != "\n":
                    out[i] = " "
                i += 1
            if i < n:
                out[i] = " "
                i += 1
        else:
            i += 1

    return "".join(out)


def pairs(text: str) -> list[tuple[int, int, bool]]:
    """Every brace pair, and whether it belongs to a namespace or a type."""
    out = []
    stack = []

    for i, c in enumerate(text):
        if c == "{":
            stack.append(i)
        elif c == "}" and stack:
            opened = stack.pop()

            # The statement that opened it, back to the previous one.
            start = max(text.rfind(";", 0, opened), text.rfind("{", 0, opened),
                        text.rfind("}", 0, opened)) + 1

            out.append((opened, i,
                        bool(TYPE_OR_NAMESPACE.search(text[start:opened]))))

    return out


def scan(path: Path) -> list[str]:
    return scan_text(path.read_text(encoding="utf-8"), str(path))


def scan_text(source: str, label: str) -> list[str]:
    # Analysed with comments and literals blanked, so every word analysed is
    # code. Offsets are unchanged, so lines still line
    # up with the file as written.
    text = stripped(source)
    blocks = pairs(text)

    def innermost(at: int):
        best = None
        for opened, closed, is_type in blocks:
            if opened < at < closed:
                if best is None or opened > best[0]:
                    best = (opened, closed, is_type)
        return best

    # Local constants: declared inside braces that belong to neither a
    # namespace nor a type, and not static.
    locals_ = []
    for m in CONSTEXPR.finditer(text):
        line_start = text.rfind("\n", 0, m.start()) + 1

        if "static" in text[line_start:m.start()]:
            continue

        block = innermost(m.start())

        if block is not None and not block[2]:
            locals_.append((m.start(), m.group(1), block))

    problems = []

    for m in LAMBDA.finditer(text):
        capture = m.group(1)

        # A default capture is the first thing in the list and is a bare & or
        # =, so `[&]` and `[=, x]` take whatever they need and `[&in]` takes
        # one name. Reading it as "contains an &" let `[&in]` through, which
        # is a capture of one name by reference and short of everything else,
        # and cost a round trip to find out.
        if capture.split(",")[0].strip() in ("&", "="):
            continue

        captured = set(WORD.findall(capture))

        opens = m.end() - 1
        block = next((b for b in blocks if b[0] == opens), None)

        if block is None:
            continue

        body = text[opens:block[1] + 1]

        missing = set()

        for where, name, scope in locals_:
            if where >= opens or name in captured:
                continue

            # The lambda sees the constant only when it is inside the block
            # the constant was declared in. A block around both falls short: a
            # namespace holding two functions holds the constants of one and the
            # lambdas of the other.
            if not scope[0] < opens < scope[1]:
                continue

            # Skipped unless the body names it bare. A name after ., :: or ->
            # is somebody's member.
            if not re.search(r"(?<![\w.:>])" + re.escape(name) + r"\b", body):
                continue

            # Declared again inside the lambda, so that is what it reads.
            if re.search(DECLARED.format(re.escape(name)), body[1:]):
                continue

            missing.add(name)

        if missing:
            line = text[:m.start()].count("\n") + 1
            problems.append(
                f"{label}:{line}: lambda reads {', '.join(sorted(missing))} "
                f"without capturing {'it' if len(missing) == 1 else 'them'}")

    return problems


# Cases this has been wrong about, and the ones it has always been right
# about, so that a change that starts passing everything again fails here.
# Each is a whole translation unit, since scope only shows in a whole file.
CASES = [
    ("a bare capture list misses a local", 1, """
void f() {
  constexpr double sr = 48000.0;
  const auto g = [](double x) { return x / sr; };
}
"""),
    ("a default capture takes it", 0, """
void f() {
  constexpr double sr = 48000.0;
  const auto g = [&](double x) { return x / sr; };
}
"""),
    ("so does the other default", 0, """
void f() {
  constexpr double sr = 48000.0;
  const auto g = [=](double x) { return x / sr; };
}
"""),
    ("naming one by reference is not a default", 1, """
void f() {
  constexpr double sr = 48000.0;
  std::vector<float> in;
  const auto g = [&in](double x) { return in[0] / sr + x; };
}
"""),
    ("capturing it is enough", 0, """
void f() {
  constexpr double sr = 48000.0;
  const auto g = [sr](double x) { return x / sr; };
}
"""),
    ("a comment naming a namespace does not make one", 1, """
namespace {
int helper();
} // namespace

void f() {
  constexpr double sr = 48000.0;
  const auto g = [](double x) { return x / sr; };
}
"""),
    ("a static member needs no capture", 0, """
struct S {
  static constexpr double sr = 48000.0;
  void f() {
    const auto g = [](double x) { return x / sr; };
  }
};
"""),
    ("nor does one at namespace scope", 0, """
namespace {
constexpr double sr = 48000.0;
}

void f() {
  const auto g = [](double x) { return x / sr; };
}
"""),
    ("a member of something else is not a local", 0, """
void f() {
  constexpr int first = 4;
  int g(int);
}

void h() {
  const auto g = [](std::pair<int, int> v) { return v.first; };
}
"""),
    ("comparing against it is not declaring it", 1, """
void f() {
  constexpr int kStrings = 88;
  const auto g = [](int s) { return s >= 0 && s < kStrings; };
}
"""),
    ("nor is returning it", 1, """
void f() {
  constexpr int kStrings = 88;
  const auto g = [](int s) { return kStrings; };
}
"""),
    ("a lambda declaring its own reads its own", 0, """
void f() {
  constexpr int kStrings = 88;
  const auto g = [](int s) { const int kStrings = 4; return s < kStrings; };
}
"""),
    ("and so does one declaring a template type of it", 0, """
void f() {
  constexpr int kStrings = 88;
  const auto g = [](int s) { std::array<int, 3> kStrings{}; return s; };
}
"""),
    ("nor is a local of another function", 0, """
void f() {
  constexpr double sr = 48000.0;
  (void)sr;
}

void h() {
  const auto g = [](double x) { return x / sr; };
}
"""),
    ("a constant in another function of the same namespace is not seen", 0, """
namespace {
void f() {
  constexpr double sr = 48000.0;
  (void)sr;
}
void g() {
  static constexpr double sr = 44100.0;
  const auto h = [](double x) { return x / sr; };
  (void)h;
}
}
"""),
]


def self_test() -> int:
    bad = 0

    for name, wanted, source in CASES:
        found = len(scan_text(source, "case"))

        if found != wanted:
            print(f"::error::self test: {name} — wanted {wanted}, found "
                  f"{found}")
            bad += 1

    print(f"{len(CASES)} self tests, {bad} wrong")
    return bad


def main() -> int:
    if "--self-test" in sys.argv:
        return 1 if self_test() else 0

    roots = [Path(a) for a in sys.argv[1:]] or [Path("Source"), Path("Tests")]

    files = []
    for root in roots:
        files += sorted(root.rglob("*.cpp")) + sorted(root.rglob("*.h"))

    problems = []
    for path in files:
        problems += scan(path)

    for p in problems:
        print(f"::error::{p}")

    print(f"{len(files)} files scanned, {len(problems)} lambda(s) MSVC would "
          f"refuse")

    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
