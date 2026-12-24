"""Check the two localized documentation sets before packaging."""
import re
import sys
from pathlib import Path


def check(directory):
    def read(name):
        return (directory/name).read_text(encoding="utf-8")

    it, en = read("MailArchiver.esempio.ini"), read("MailArchiver.example.ini")
    def settings(contents):
        return [s for s in contents.splitlines() if s and not s.startswith("; ") and s != ";"]
    assert settings(it) == settings(en), "INI sections, settings or sample values differ"
    assert all(s.startswith(("[", ";")) for s in settings(en)), "Active setting in sample"
    def examples(name):
        content = read(name)
        for link in re.findall(r'\]\(([^):]+)\)', content):
            if link != "dist" and not link.startswith("#"):
                assert (directory/link.replace("%20"," ")).is_file(), link
        return [re.sub(r'\s+# .*$', '', line).strip()
                for block in re.findall(r'(?ms)^ *```[^\n]*\n(.*?)^ *```', content)
                for line in block.splitlines() if line.strip() and not line.lstrip().startswith(("#",";"))]
    assert examples("README.md") == examples("README.en.md"), "README commands differ"
    for filename, code in [("Manuale MailArchiver.rtf","1040"), ("MailArchiver Manual.rtf","1033")]:
        rtf = read(filename)
        assert rtf.startswith(r"{\rtf1") and rtf.rstrip().endswith("}")
        assert r"\deflang"+code in rtf and read("VERSION").strip() in rtf
        assert all(r"\cf1 "+str(i)+". " in rtf for i in range(1,12))
    print("Bilingual documentation OK")


if __name__ == "__main__":
    check(Path(sys.argv[1]) if len(sys.argv)>1 else Path("."))
