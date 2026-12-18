"""Forced multipage XeLaTeX regression for R6 syntax colour and text fidelity."""
from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HELPERS = ROOT / "scripts" / "build_helpers"
sys.path.insert(0, str(HELPERS))


class ThemePaginationTests(unittest.TestCase):
    def test_multipage_code_colors_and_ascii_quotes(self):
        try:
            import fitz
        except ImportError:
            self.skipTest("PyMuPDF is not installed")
        xelatex = shutil.which("xelatex")
        source = ROOT / "docs" / "latex" / "refman.tex"
        if not xelatex or not source.is_file():
            self.skipTest("XeLaTeX or generated documentation is not available")
        preamble = source.read_text(encoding="utf-8").split("\\begin{document}", 1)[0]
        long_comment = "long comment token for pagination and foreground validation " * 80
        lines = ["\\begin{document}", "\\pagenumbering{arabic}",
                 "\\doxysection{Code Foreground Fixture}", "\\hypertarget{codeTarget}{}",
                 "\\begin{DoxyCode}{0}",
                 "\\DoxyCodeLine{\\textcolor{comment}{// " + long_comment + "}}"]
        for number in range(1, 76):
            lines.append(
                "\\DoxyCodeLine{std::string query%d = \\textcolor{stringliteral}{\"albedo\"}; "
                "\\textcolor{keywordflow}{return} value%d -\\/> next\\_step;}" % (number, number)
            )
        lines += [
            "\\DoxyCodeLine{\\doxylink{codeTarget}{linked\\_name} ordinary -\\/> value;}",
            "\\end{DoxyCode}", "\\doxysection{After Code}",
            "Plain body text after the block. "
            "\\doxylink{codeTarget}{body link} inline {\\ttfamily find(\"albedo\") -\\/> value\\_name}",
            "\\end{document}",
        ]
        with tempfile.TemporaryDirectory(prefix="deren theme pagination ") as name:
            root = Path(name)
            for style in (ROOT / "docs" / "latex").glob("*.sty"):
                shutil.copy2(style, root / style.name)
            (root / "refman.tex").write_text(preamble + "\n".join(lines) + "\n", encoding="utf-8")
            env = os.environ.copy()
            env["TEXINPUTS"] = str(ROOT / "docs" / "latex_theme") + os.pathsep + str(root) + os.pathsep
            result = subprocess.run([xelatex, "--disable-installer", "-interaction=nonstopmode",
                                     "-halt-on-error", "-file-line-error", "refman.tex"],
                                    cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertEqual(result.returncode, 0, result.stdout.decode("utf-8", errors="replace")[-2000:])
            import latex_highlight_audit
            self.assertEqual(latex_highlight_audit.main([str(root / "refman.pdf"), str(root / "highlight.csv"), "--expect-panels", "3"]), 0)
            doc = fitz.open(root / "refman.pdf")
            self.assertGreaterEqual(doc.page_count, 4)
            text = "".join(page.get_text() for page in doc)
            self.assertEqual(text.count('"albedo"'), 76)
            self.assertEqual(text.count("\u2010"), 0)
            self.assertEqual(sum(text.count(char) for char in "“”‘’"), 0)
            self.assertGreaterEqual(text.count("->"), 76)
            self.assertIn("inline find(\"albedo\") -> value_name", text.replace("\u00a0", " "))
            doc.close()


if __name__ == "__main__":
    unittest.main()
