#!/usr/bin/env python3
"""Offline CSV localization validator & pseudo-locale generator for Umbra25D / Blood Song."""

from __future__ import annotations

import argparse
import csv
import json
import pathlib
import re
import sys

PLACEHOLDER_RE = re.compile(r"\{([a-zA-Z_][a-zA-Z0-9_]*)\}")

PSEUDO_MAP = str.maketrans(
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ",
    "àƀćđéƒĝĥîĵķĺɱñóþǫřśţúṽŵẋýźÀƁĆĐÉƑĜĤÎĴĶĹṀÑÓÞǪŘŚŢÚṼŴẊÝŹ",
)


def extract_placeholders(text: str) -> set[str]:
    return set(PLACEHOLDER_RE.findall(text))


def make_pseudo_text(text: str) -> str:
    # Keep {placeholders} untouched while accenting text and expanding ~40%
    parts = re.split(r"(\{[a-zA-Z_][a-zA-Z0-9_]*\})", text)
    out = []
    char_count = 0
    for part in parts:
        if PLACEHOLDER_RE.fullmatch(part):
            out.append(part)
        else:
            # Map only ASCII letters; preserve existing pt-BR accents cleanly
            mapped = []
            for ch in part:
                if "a" <= ch <= "z" or "A" <= ch <= "Z":
                    mapped.append(ch.translate(PSEUDO_MAP))
                    char_count += 1
                else:
                    mapped.append(ch)
            out.append("".join(mapped))
    pad_len = max(2, int(round(char_count * 0.40)))
    # Use accented fill symbols to stress line-wrap without overflowing silently
    pad = "~" * min(pad_len, 24)
    return f"[{''.join(out)} {pad}]"


def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Validate localization CSV and generate JSON + pseudo-locale")
    p.add_argument("--csv", required=True, help="Source CSV file (chave,pt-BR)")
    p.add_argument("--out-json", required=True, help="Output generated pt-BR JSON table")
    p.add_argument("--out-pseudo-json", required=True, help="Output generated qps-PLOC JSON table")
    p.add_argument("--required-keys", default="", help="Optional newline-separated file of required keys")
    p.add_argument("--check-orphans", action="store_true", help="Fail on keys not listed in --required-keys")
    return p.parse_args()


def main() -> int:
    args = parse_args()
    csv_path = pathlib.Path(args.csv)
    if not csv_path.is_file():
        print(f"ERR_MISSING_CSV: {csv_path}", file=sys.stderr)
        return 1

    entries: dict[str, str] = {}
    with csv_path.open("r", encoding="utf-8", newline="") as f:
        reader = csv.DictReader(f)
        if not reader.fieldnames or "chave" not in reader.fieldnames or "pt-BR" not in reader.fieldnames:
            print("ERR_INVALID_CSV_HEADER: expected columns 'chave,pt-BR'", file=sys.stderr)
            return 1
        for line_no, row in enumerate(reader, start=2):
            key = (row.get("chave") or "").strip()
            val = row.get("pt-BR") or ""
            if not key:
                print(f"ERR_EMPTY_KEY at line {line_no}", file=sys.stderr)
                return 1
            if key in entries:
                print(f"ERR_DUPLICATE_KEY: {key} at line {line_no}", file=sys.stderr)
                return 1
            if not val:
                print(f"ERR_EMPTY_VALUE: {key} at line {line_no}", file=sys.stderr)
                return 1
            entries[key] = val

    if args.required_keys:
        req_path = pathlib.Path(args.required_keys)
        required = {
            ln.strip()
            for ln in req_path.read_text(encoding="utf-8").splitlines()
            if ln.strip() and not ln.strip().startswith("#")
        }
        missing = sorted(required - set(entries.keys()))
        if missing:
            print(f"ERR_MISSING_KEY: {', '.join(missing)}", file=sys.stderr)
            return 1
        if args.check_orphans:
            orphans = sorted(set(entries.keys()) - required)
            if orphans:
                print(f"ERR_ORPHAN_KEY: {', '.join(orphans)}", file=sys.stderr)
                return 1

    pseudo_entries: dict[str, str] = {}
    for k, v in entries.items():
        pv = make_pseudo_text(v)
        if extract_placeholders(v) != extract_placeholders(pv):
            print(f"ERR_PLACEHOLDER_MISMATCH: {k}", file=sys.stderr)
            return 1
        pseudo_entries[k] = pv

    out_json = pathlib.Path(args.out_json)
    out_pseudo = pathlib.Path(args.out_pseudo_json)
    out_json.parent.mkdir(parents=True, exist_ok=True)
    out_pseudo.parent.mkdir(parents=True, exist_ok=True)

    out_json.write_text(
        json.dumps({"version": 1, "locale": "pt-BR", "entries": entries}, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    out_pseudo.write_text(
        json.dumps({"version": 1, "locale": "qps-PLOC", "entries": pseudo_entries}, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    print(f"Validated {len(entries)} keys -> {out_json} & {out_pseudo}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
