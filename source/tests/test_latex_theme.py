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
        lines = ["\\begin{document}", "\\pagenumbering{roman}", "\\tableofcontents",
                 "\\pagenumbering{arabic}", "\\derenroleset{guides}",
                 "\\addcontentsline{toc}{section}{Engine guides}",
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
            "\\end{DoxyCode}", "\\derenroleset{classindex}",
            "\\hypertarget{deren-class-index}{}", "\\doxysection{After Code}",
            "Plain body text after the block. "
            "\\doxylink{codeTarget}{body link} inline {\\ttfamily find(\"albedo\") -\\/> value\\_name}",
            "\\newpage\\phantomsection\\clearemptydoublepage",
            "\\addcontentsline{toc}{section}{\\indexname}\\printindex",
            "\\end{document}",
        ]
        with tempfile.TemporaryDirectory(prefix="deren theme pagination ") as name:
            root = Path(name)
            shutil.copy2(ROOT / "docs" / "latex_theme" / "assets" / "contents-saddle.pdf", root)
            for style in (ROOT / "docs" / "latex").glob("*.sty"):
                shutil.copy2(style, root / style.name)
            (root / "refman.tex").write_text(preamble + "\n".join(lines) + "\n", encoding="utf-8")
            env = os.environ.copy()
            env["TEXINPUTS"] = str(ROOT / "docs" / "latex_theme") + os.pathsep + str(root) + os.pathsep
            (root / "refman.ind").write_text(
                r"\begin{theindex}\item Sample, \hyperpage{1}\end{theindex}", encoding="utf-8")
            # Read the actual outline and ToC on the second pass.
            for _ in range(2):
                result = subprocess.run([xelatex, "--disable-installer", "-interaction=nonstopmode",
                                         "-halt-on-error", "-file-line-error", "refman.tex"],
                                        cwd=root, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
                if result.returncode:
                    log = root / "refman.log"
                    detail = log.read_bytes() if log.exists() else result.stdout
                    self.fail(detail.decode("utf-8", errors="replace")[-2000:])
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
            outline = {title.strip(): page for level, title, page in doc.get_toc() if level == 1}
            self.assertEqual(outline["Engine guides"], 2)
            self.assertEqual(outline["1 Code Foreground Fixture"], 2)
            self.assertIn("Contents", doc[0].get_text())
            self.assertTrue(doc[0].get_text().strip().endswith("i"))
            self.assertIn("Plain body text", doc[outline["2 After Code"] - 1].get_text())
            self.assertEqual(outline["Index"], doc.page_count)
            self.assertIn("Sample", doc[-1].get_text())
            doc.close()


if __name__ == "__main__":
    unittest.main()
