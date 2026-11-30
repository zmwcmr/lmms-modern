#!/usr/bin/env python3
"""Audit button styling against the button standard in doc/ui-spec.md §2.4.

Buttons must be styled by role (`[lmmsRole="..."]`) and size
(`[lmmsSize="..."]`). This script lists every button rule in the theme
stylesheet, classifies it, and fails when an instance-based rule (`#btn-...`)
is not in the documented exception list.

Usage:
    buildtools/button-audit.py [--theme default]
"""

import argparse
import re
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parents[1]
THEMES = REPO / "data" / "themes"

ROLES = {
    "action", "toggle", "mode", "menu", "transport", "nav", "dialog",
}
SIZES = {"regular", "compact", "nav", "dialog"}

# Rules that are still allowed to target an instance. Keep this list short and
# document the reason next to the entry; everything else must use roles.
EXCEPTIONS = {
    "#btn-mute-inv": "legacy QSS-image mute button, unused by current code",
    "#btn-stepper-down": "plugin stepper, migrated in UI-6",
    "#btn-stepper-left": "plugin stepper / LeftRightNav, migrated in UI-6",
    "#btn-stepper-right": "plugin stepper / LeftRightNav, migrated in UI-6",
    "#btn": "Lv2ProcView action buttons, migrated in UI-6",
    "#subWindowCloseButton": "sub-window title-bar close button (window chrome)",
}

SELECTOR_RE = re.compile(r"([^{}]+)\{", re.S)
BUTTON_RE = re.compile(r"Q(Push|Tool)Button")


def selectors(css):
    for match in SELECTOR_RE.finditer(css):
        block = match.group(1)
        # Skip at-rule preambles and the shared prefix of a rule list.
        for part in block.split(","):
            selector = " ".join(part.split())
            if selector and BUTTON_RE.search(selector):
                yield selector, css[: match.start()].count("\n") + 1


def audit(theme):
    css_path = THEMES / theme / "style.css"
    if not css_path.is_file():
        print(f"missing {css_path}", file=sys.stderr)
        return 1
    css = css_path.read_text(encoding="utf-8")

    role_rules, typed_rules, instance_rules = [], [], []
    bad_values = []
    for selector, line in selectors(css):
        if "[lmmsRole" in selector or "[lmmsSize" in selector:
            role_rules.append((line, selector))
            for value in re.findall(r'lmmsRole="([^"]+)"', selector):
                if value not in ROLES:
                    bad_values.append((line, "lmmsRole", value))
            for value in re.findall(r'lmmsSize="([^"]+)"', selector):
                if value not in SIZES:
                    bad_values.append((line, "lmmsSize", value))
        elif "#" in selector:
            instance_rules.append((line, selector))
        else:
            typed_rules.append((line, selector))

    print(f"theme {theme}: {len(role_rules)} role rules, "
          f"{len(typed_rules)} typed rules, {len(instance_rules)} instance rules")

    problems = 0
    for line, value, kind in bad_values:
        print(f"  line {line}: unknown {kind} value {value!r}")
        problems += 1

    for line, selector in instance_rules:
        ids = [i for i in re.findall(r"#[A-Za-z0-9_-]+", selector)]
        allowed = all(i in EXCEPTIONS for i in ids)
        if not allowed:
            print(f"  line {line}: instance style not allowed: {selector}")
            problems += 1

    if instance_rules:
        print("  documented exceptions:")
        for name, reason in EXCEPTIONS.items():
            print(f"    {name}: {reason}")

    return 1 if problems else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--theme", default="default")
    args = parser.parse_args()
    return audit(args.theme)


if __name__ == "__main__":
    sys.exit(main())
