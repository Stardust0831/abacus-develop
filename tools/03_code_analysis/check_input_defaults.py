#!/usr/bin/env python3
"""Audit INPUT registrations, historical writers, and generated help/manual.

This is a source census plus an executable metadata check, not a C++ alias
analysis or a numerical acceptance test. Run the normal reader tests too.
"""

import argparse
import ast
from collections import Counter
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys

import yaml


ROOT = Path(__file__).resolve().parents[2]
PARAMETER = "source/source_io/module_parameter/"
TOKENS = re.compile(
    r'//[^\n]*|/\*[\s\S]*?\*/|R"([^ ()\\\t\n]{0,16})\([\s\S]*?\)\1"'
    r'|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\''
)


def mask(text):
    return TOKENS.sub(lambda m: "".join("\n" if c == "\n" else " " for c in m[0]), text)


def block_end(text, start):
    code = mask(text)
    start = code.index("{", start)
    depth = 1
    for pos in range(start + 1, len(code)):
        depth += (code[pos] == "{") - (code[pos] == "}")
        if depth == 0:
            return pos + 1
    raise ValueError("Unclosed C++ block")


def source(path, base=None):
    if base:
        return subprocess.check_output(["git", "show", f"{base}:{path}"], cwd=ROOT, text=True)
    return (ROOT / path).read_text()


def registrations(base=None):
    paths = subprocess.check_output(["git", "ls-tree", "-r", "--name-only", base or "HEAD",
                                     PARAMETER], cwd=ROOT, text=True).splitlines()
    result = {}
    for path in paths:
        if not re.search(r"/read[^/]*\.cpp$", path):
            continue
        text = source(path, base)
        code = mask(text)
        for match in re.finditer(r'Input_Item item\("([^"\n]+)"\);', text):
            if not code[match.start():match.start() + 10].strip():
                continue
            end = block_end(text, code.rfind("{", 0, match.start()))
            if match[1] in result:
                raise ValueError(f"Duplicate source registration {match[1]}")
            result[match[1]] = {
                "path": path, "line": text.count("\n", 0, match.start()) + 1,
                "block": text[match.start():end],
            }
    return result


def initializers(base):
    result = {}
    for header, prefix in [("input_parameter.h", "input."), ("md_parameter.h", "input.mdp.")]:
        text = source(PARAMETER + header, base)
        text = re.sub(r"//[^\n]*|/\*[\s\S]*?\*/", "", text)
        pattern = r"(int|double|bool|std::string|std::vector\s*<[^>]+>|ModuleBase::Vector3<int>)\s+(\w+\s*[^;]*);"
        for match in re.finditer(pattern, text):
            if "(" in match[2].split("=", 1)[0]:
                continue
            for declaration in re.split(r",\s*(?=\w+\s*=)", match[2]):
                name, sep, value = declaration.partition("=")
                name = name.strip()
                if not re.fullmatch(r"\w+", name):
                    continue
                result[prefix + name] = {"type": match[1],
                    "expression": value.strip() if sep else "<C++ default initialization>",
                    "source": PARAMETER + header}
    return result


def storage(block):
    macro = re.search(r"(?:read_)?sync_\w+\(\s*((?:input|sys)\.[\w.]+)", block)
    if macro:
        return macro[1]
    bound = re.search(r"value\.assign_to\(para\.([\w.]+)\)", block)
    if bound:
        return bound[1]
    reader = re.search(r"para\.((?:input|sys)\.[\w.]+)(?:\[[^\]]*\])?\s*=(?!=)", block)
    return reader[1] if reader else None


def callback(block, name):
    start = re.search(r"item\." + name + r"\s*=", mask(block))
    return block[start.start():block_end(block, start.start())] if start else ""


def writes(block):
    """Inventory assignments, vector mutations, and the two legacy vector writers.

    Recognize the local Input_para reference used by the old cutoff callback;
    retain source expressions so this bounded source scan remains reviewable.
    """
    result = []
    code = mask(block)
    roots = {"para.input": "input", "para.sys": "sys"}
    for alias in re.finditer(r"\b(?:Input_para|System_para)\s*&\s*(\w+)\s*=\s*para\.(input|sys)\s*;", code):
        roots[alias[1]] = alias[2]

    def record(target, operation, begin, end):
        result.append({"target": target, "operation": operation,
                       "expression": block[begin:end].strip(),
                       "kind": "input" if target.startswith("input.") else "execution state"})

    mutations = "clear|resize|assign|push_back|emplace_back|pop_back|erase|insert|swap"
    for root, canonical in roots.items():
        field = r"\b" + re.escape(root) + r"\.([\w.]+)"
        for match in re.finditer(field + r"(?:\[[^\]]*\])?\s*(=(?!=)|[+*/-]=)", code):
            end = code.find(";", match.end())
            record(canonical + "." + match[1], "assignment " + match[2], match.end(), end)
        for match in re.finditer(field + r"\.(" + mutations + r")\s*\(", code):
            end = code.find(";", match.end())
            record(canonical + "." + match[1], "vector " + match[2], match.start(), end)
    for match in re.finditer(r"\b(reset_vector|parse_expression)\s*\([^;]+", code):
        targets = list(re.finditer(r"para\.((?:input|sys)\.[\w.]+)", match[0]))
        if targets:
            target = targets[0] if match[1] == "reset_vector" else targets[-1]
            record(target[1], "helper " + match[1], match.start(), match.end())
    return result


def classify_callback(block, mutations):
    if not block:
        return []
    roles = []
    if any(item["kind"] == "input" for item in mutations):
        roles.append("INPUT default or normalization")
    if any(item["kind"] == "execution state" for item in mutations):
        roles.append("derived execution state")
    code = mask(block)
    if "WARNING_QUIT" in code or "get_device_flag" in code:
        roles.append("validation")
    if "std::ofstream" in code:
        roles.append("file IO")
    if not code[code.index("{") + 1:code.rindex("}")].strip():
        roles.append("no operation")
    if not roles:
        raise ValueError(f"Unclassified historical callback: {block}")
    return roles


def syntax_bindings(block):
    pattern = r"\b((?:read_)?sync_\w+|add_\w+_bcast|bind_td_vector)\s*\([^;]+;"
    return [block[match.start():match.end()].strip() for match in re.finditer(pattern, mask(block))]


def external_input_writes():
    result = []
    pattern = (r"\b\w+\.input\.([\w.]+)(?:\[[^\]]*\])?\s*"
               r"(?:=(?!=)|[+*/-]=|\+\+|--|\.(?:clear|resize|assign|push_back|emplace_back|pop_back|erase|insert|swap)\s*\()")
    for path in sorted((ROOT / "source").rglob("*")):
        if path.suffix not in {".cpp", ".h", ".hpp", ".cu"}:
            continue
        relative = str(path.relative_to(ROOT))
        if relative.startswith(PARAMETER) or any(part.startswith("test") or part == "unittests" for part in path.parts):
            continue
        text = mask(path.read_text())
        for match in re.finditer(pattern, text):
            result.append({"source": relative, "line": text.count("\n", 0, match.start()) + 1,
                           "field": match[1]})
    expected = {("source/source_estate/param_update.cpp", field) for field in ("nelec", "nbands", "nupdown")}
    actual = {(item["source"], item["field"]) for item in result}
    if actual != expected or len(result) != 3:
        raise ValueError(f"Unreviewed post-parser INPUT writes: {result}")
    return result


def fixed_baseline_value(initializer):
    """Recognize literal storage defaults; leave computed C++ expressions for review."""
    expression = initializer["expression"].strip()
    kind = initializer["type"]
    if expression == "<C++ default initialization>":
        if kind == "std::string" or "vector" in kind:
            return ""
        return None
    if kind == "std::string":
        try:
            return ast.literal_eval(expression)
        except (ValueError, SyntaxError):
            return None
    if kind == "bool":
        return expression if expression in {"true", "false"} else None
    if "vector" in kind or "Vector3" in kind:
        return None
    try:
        return float(expression)
    except ValueError:
        return None


def verify_manual(parameters, path):
    spec = importlib.util.spec_from_file_location("input_manual", ROOT / "docs/generate_input_main.py")
    generator = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(generator)
    text = path.read_text()
    links = {item["name"]: "#" + generator.generate_anchor(item["name"]) for item in parameters}
    for item in parameters:
        rendered = generator.generate_parameter_markdown(item, links)
        if rendered.strip() not in text:
            raise ValueError(f"Manual section differs from executable declaration: {item['name']}")


def verify_cli(parameters, executable):
    for item in parameters:
        output = subprocess.check_output([str(executable), "-h", item["name"]], text=True)
        start = output.find("Default:")
        ends = [pos for marker in ("Category:", "Empty value:") if (pos := output.find(marker, start)) >= 0]
        end = min(ends) if ends else len(output)
        actual = " ".join(output[start + len("Default:"):end].split()) if start >= 0 else ""
        expected = " ".join(str(item["default_value"]).split())
        if actual != expected:
            raise ValueError(f"CLI default differs from YAML for {item['name']}: {actual!r} != {expected!r}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--yaml", type=Path, required=True, help="Fresh executable-generated parameters YAML")
    parser.add_argument("--base", required=True, help="Commit before the default migration")
    parser.add_argument("--manual", type=Path)
    parser.add_argument("--abacus", type=Path, help="Check -h for every public keyword")
    parser.add_argument("--output", type=Path, required=True, help="Write the complete per-keyword census as JSON")
    args = parser.parse_args()
    current = registrations()
    baseline = registrations(args.base)
    fields = initializers(args.base)
    parameters = yaml.safe_load(args.yaml.read_text())["parameters"]
    public = {name for name, item in current.items() if "item.internal = true" not in item["block"]}
    names = [item["name"] for item in parameters]
    if len(set(names)) != len(names) or set(names) != public:
        raise ValueError(f"Registry/YAML mismatch: {public.symmetric_difference(names)}")
    metadata = {item["name"]: item for item in parameters}
    rows = []
    fixed_checked = 0
    for name, item in current.items():
        block = item["block"]
        if "item.reset_value" in mask(block) or re.search(r"item\.default_value\s*=", mask(block)):
            raise ValueError(f"Imperative or prose-only default: {name}")
        if not re.search(r"item\.defaults(?:\.|\s*=)", mask(block)):
            raise ValueError(f"Missing source declaration: {name}")
        if len(re.findall(r"item\.defaults\.set(?:_inactive)?\(", mask(block))) > 1:
            raise ValueError(f"Shadowed default declarations: {name}")
        old = baseline.get(name, {})
        old_block = old.get("block", "")
        field = storage(block)
        reset = callback(old_block, "reset_value")
        declaration = metadata[name]["default_resolution"] if name in metadata else {"stage": "numerical", "internal": True}
        if name in public and not all(metadata[name].get(key) for key in ("type", "category", "description")):
            raise ValueError(f"Undocumented public keyword: {name}")
        if not field:
            raise ValueError(f"Missing storage mapping: {name}")
        old_field = storage(old_block) or field
        initializer = fields.get(old_field)
        if name in baseline and initializer is None:
            raise ValueError(f"Unclassified baseline initializer: {name} / {old_field}")
        if name in public and initializer and not any(key in declaration for key in
                ("cases", "normalization", "partial", "automatic")) and "value" in declaration["fallback"]:
            before = fixed_baseline_value(initializer)
            after = str(declaration["fallback"]["value"])
            if before is not None:
                matches = before == float(after) if isinstance(before, float) else before == after
                if not matches:
                    raise ValueError(f"Unreviewed fixed-default drift for {name}: {before!r} -> {after!r}")
                fixed_checked += 1
        old_writes = writes(reset)
        reader = callback(block, "read_value")
        rows.append({"name": name, "registration": {"source": item["path"], "line": item["line"]},
                     "storage": field, "baseline_storage": old_field, "baseline_initializer": initializer,
                     "declaration": declaration, "old_reset": {"source": old.get("path"),
                     "present": bool(reset), "writes": old_writes,
                     "roles": classify_callback(reset, old_writes), "body": reset},
                     "baseline_syntax_bindings": syntax_bindings(old_block),
                     "syntax_bindings": syntax_bindings(block),
                     "explicit_reader_body": reader, "explicit_reader_writes": writes(reader)})
    stages = Counter(item["default_resolution"]["stage"] for item in parameters)
    runtime = json.loads((Path(__file__).with_name("input_default_runtime.json")).read_text())
    for policy in runtime:
        if not set(policy["parameters"]).issubset(public):
            raise ValueError(f"Unknown runtime policy parameter: {policy}")
        for path in policy["sources"]:
            if not (ROOT / path).is_file():
                raise ValueError(f"Missing runtime owner: {path}")
    report = {"baseline": args.base, "public": len(public), "internal": len(current) - len(public),
              "stages": dict(stages), "tuple_declarations": sum("partial" in item["default_resolution"] for item in parameters),
              "baseline_reset_callbacks": sum(bool(callback(item["block"], "reset_value")) for item in baseline.values()),
              "post_parser_input_writes": external_input_writes(), "runtime_policies": runtime,
              "parameters": sorted(rows, key=lambda row: row["name"])}
    used = {row["storage"] for row in rows}
    report["unregistered_storage_initializers"] = {key: value for key, value in initializers(None).items() if key not in used}
    report["fixed_literal_defaults_compared"] = fixed_checked
    reset_writes = [write for row in rows for write in row["old_reset"]["writes"] if write["kind"] == "input"]
    report["baseline_reset_input_fields"] = len({write["target"] for write in reset_writes})
    report["baseline_reset_write_operations"] = dict(Counter(write["operation"] for write in reset_writes))
    report["baseline_callback_roles"] = dict(Counter(role for row in rows for role in row["old_reset"]["roles"]))
    if args.manual:
        verify_manual(parameters, args.manual)
    if args.abacus:
        verify_cli(parameters, args.abacus.resolve())
    args.output.write_text(json.dumps(report, indent=2, ensure_ascii=False) + "\n")
    print(json.dumps({key: value for key, value in report.items() if key not in {"parameters", "runtime_policies", "post_parser_input_writes", "unregistered_storage_initializers"}}, indent=2))
    print(f"PASS: {len(public)} declarations; manual={bool(args.manual)}, CLI={bool(args.abacus)}; census={args.output}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, subprocess.CalledProcessError) as error:
        sys.exit(str(error))
