#!/usr/bin/env python3
"""Validate Tenbin result files against schema/tenbin-result-v1.schema.json.

usage: python3 tools/check_schema.py RESULT.json [...]
needs: pip install jsonschema
"""
import json
import pathlib
import sys

import jsonschema

SCHEMA = pathlib.Path(__file__).resolve().parent.parent / "schema" / "tenbin-result-v1.schema.json"


def main(paths):
    schema = json.loads(SCHEMA.read_text(encoding="utf-8"))
    jsonschema.Draft202012Validator.check_schema(schema)
    validator = jsonschema.Draft202012Validator(schema)
    bad = 0
    for p in paths:
        doc = json.loads(pathlib.Path(p).read_text(encoding="utf-8"))
        errors = sorted(validator.iter_errors(doc), key=lambda e: list(e.path))
        if errors:
            bad += 1
            print(f"{p}: INVALID")
            for e in errors[:20]:
                print("  /" + "/".join(str(x) for x in e.path) + ": " + e.message)
        else:
            print(f"{p}: ok (schema)")
    return 1 if bad else 0


if __name__ == "__main__":
    if len(sys.argv) < 2:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1:]))
