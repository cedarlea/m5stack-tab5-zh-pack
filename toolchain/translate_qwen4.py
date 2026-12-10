#!/usr/bin/env python3
"""Batch-translate extracted UI strings with the local Qwen4-35B-A3B (llama.cpp,
OpenAI-compatible API) and run automatic QA before anything touches source code.

Model / sampling follow D:/llm/QWEN4_LOCAL_AGENT_GUIDE.md (non-thinking mode for
batch translation: temperature 0.7, top_p 0.8, top_k 20, presence_penalty 1.5).

QA gates (each translation must pass all hard gates, otherwise retry with
feedback; after MAX_ROUNDS it falls back to the English original and is reported):
  1. printf placeholder sequence identical (%s %d %lu %.2f %% ...)
  2. C escape sequences identical (\\n, \\" ...)
  3. quotes ' and brackets [ ] count identical (string fragments are concatenated)
  4. numbers / hex / GPIO ids / protected tokens preserved
  5. display width <= 1.3x original (CJK = 2 units, ASCII = 1 unit)  [soft: retry, then warn]
Deterministic auto-fixes: original leading/trailing whitespace restored,
full-width punctuation -> half-width (font coverage + screen width), bare " escaped.

Usage:
    python translate_qwen4.py <strings_en.json> <glossary.json> <strings_zh.json>
"""
from __future__ import annotations

import json
import re
import sys
import time
import urllib.request
from pathlib import Path

BASE_URL = "http://127.0.0.1:8080/v1"
MODEL = "qwen4-35b-a3b"
BATCH = 25
MAX_ROUNDS = 3
WIDTH_RATIO = 1.3

SYSTEM_PROMPT = """你是嵌入式掌机（M5Stack Tab5，5 英寸 1280x720 屏）资深中文 UI 汉化译者。
规则：
1. 只返回一个严格合法的 JSON 对象，key 与输入完全相同，value 为译文；不要解释，不要代码块。
2. 译文精简短小（按钮文字尽量 2~5 个汉字），不得比原文更占屏幕宽度。
3. 严禁修改、删除、调换或新增任何 C printf 占位符（%s %d %u %lu %ld %06lX %.2f %% 等），顺序必须与原文一致。
4. 严禁修改转义符（\\n \\" 等）；原文中作引号用的单引号 '、方括号 [ ]、箭头 ->、竖线 | 必须原样保留且数量不变（英文缩写/所有格里的撇号如 can't、Tab5's 不算引号，正常翻译即可）。
5. 原文首尾的空格必须保留；很多条目是会被程序拼接的字符串片段，请结合上下文翻译片段本身。
6. 所有数字、十六进制值（如 0x6D）、引脚名（如 GPIO54）、型号与协议名保持不变。
7. 标点一律使用半角（, : ( ) ! ? .），不要用全角标点。
8. 专业缩写保持英文：见“保持原样”列表。
9. 严格遵循术语表。"""

PH_RE = re.compile(r"%[-+ #0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z|j|t|L)?[diuoxXfFeEgGcspn%]")
ESC_RE = re.compile(r"\\.")
NUM_RE = re.compile(r"0x[0-9A-Fa-f]+|GPIO\d+(?:/\d+)?|\d+(?:\.\d+)?")
CJK_RE = re.compile(r"[\u3400-\u9fff\uf900-\ufaff]")
FULLWIDTH = {"，": ", ", "、": ", ", "：": ": ", "；": "; ", "（": "(", "）": ")",
             "！": "!", "？": "?", "。": ".", "“": "'", "”": "'", "‘": "'", "’": "'",
             "【": "[", "】": "]", "——": "-", "…": "..."}


def disp_units(s: str) -> int:
    return sum(2 if (CJK_RE.match(ch) or ord(ch) > 0x2E7F) else 1 for ch in s)


def chat(messages, max_tokens=2048) -> str:
    body = {
        "model": MODEL, "messages": messages,
        "temperature": 0.7, "top_p": 0.8, "top_k": 20, "presence_penalty": 1.5,
        "max_tokens": max_tokens,
        "chat_template_kwargs": {"enable_thinking": False},
    }
    req = urllib.request.Request(
        f"{BASE_URL}/chat/completions", data=json.dumps(body).encode("utf-8"),
        headers={"Content-Type": "application/json", "Authorization": "Bearer sk-local"},
    )
    with urllib.request.urlopen(req, timeout=300) as r:
        data = json.loads(r.read().decode("utf-8"))
    return data["choices"][0]["message"]["content"]


def parse_json_obj(text: str) -> dict:
    t = text.strip()
    t = re.sub(r"^```(?:json)?\s*", "", t)
    t = re.sub(r"\s*```$", "", t)
    m = re.search(r"\{.*\}", t, re.S)
    return json.loads(m.group(0) if m else t)


def autofix(en: str, zh: str) -> str:
    for k, v in FULLWIDTH.items():
        zh = zh.replace(k, v)
    zh = re.sub(r'(?<!\\)"', r'\\"', zh)           # escape bare double quotes for C
    lead = en[: len(en) - len(en.lstrip(" "))]
    trail = en[len(en.rstrip(" ")):]
    zh = lead + zh.strip(" ") + trail             # restore exact edge whitespace
    return zh


# English contractions / possessives (can't, Tab5's, teams') are prose, not quoting;
# they must not be counted, otherwise every such string falls back to English.
APOS_WORD_RE = re.compile(r"(?<=[A-Za-z0-9])'(?=[A-Za-z])|(?<=[A-Za-z]s)'(?=[\s.,:;)]|$)")


def qa(en: str, zh: str, protected: list[str]) -> tuple[list[str], list[str]]:
    hard, soft = [], []
    if PH_RE.findall(en) != PH_RE.findall(zh):
        hard.append(f"占位符不一致: 原文 {PH_RE.findall(en)} 译文 {PH_RE.findall(zh)}")
    if ESC_RE.findall(en) != ESC_RE.findall(zh):
        hard.append("转义符不一致")
    en_q, zh_q = APOS_WORD_RE.sub("", en), APOS_WORD_RE.sub("", zh)
    for ch in "'[]":
        if en_q.count(ch) != zh_q.count(ch):
            hard.append(f"符号 {ch} 数量不一致")
    if "\n" in zh:
        hard.append("译文含真实换行")
    en_nums = NUM_RE.findall(PH_RE.sub("", en))
    zh_body = PH_RE.sub("", zh)
    missing = [n for n in en_nums if n not in zh_body]
    missing += [p for p in protected if p in en and p not in zh]
    if missing:
        hard.append(f"丢失数字/专有名词: {sorted(set(missing))}")
    eu, zu = disp_units(en), disp_units(zh)
    if eu >= 4 and zu > eu * WIDTH_RATIO:
        soft.append(f"过宽: 原文宽 {eu} 译文宽 {zu}，请压缩到 {int(eu * WIDTH_RATIO)} 以内")
    return hard, soft


def main():
    en_path, gl_path, out_path = map(Path, sys.argv[1:4])
    entries = json.loads(en_path.read_text(encoding="utf-8"))["entries"]
    gl = json.loads(gl_path.read_text(encoding="utf-8"))
    terms, keep = gl["terms"], gl["keep_as_is"]
    protected = [k for k in keep if re.search(r"\d", k) or "." in k or "/" in k]

    results = {e["id"]: {"en": e["en"], "zh": None, "flags": [], "rounds": 0} for e in entries}
    pending = [e for e in entries]
    feedback: dict[str, str] = {}
    t0, calls = time.time(), 0

    for rnd in range(1, MAX_ROUNDS + 1):
        if not pending:
            break
        next_pending = []
        for i in range(0, len(pending), BATCH):
            batch = pending[i : i + BATCH]
            keymap = {f"k{j+1}": e for j, e in enumerate(batch)}
            src = {k: e["en"] for k, e in keymap.items()}
            ctx = {k: e["ctx"] for k, e in keymap.items()}
            fb = {k: feedback[e["id"]] for k, e in keymap.items() if e["id"] in feedback}
            user = (
                f"术语表: {json.dumps(terms, ensure_ascii=False)}\n"
                f"保持原样: {json.dumps(keep, ensure_ascii=False)}\n\n"
                f"源码上下文（仅供理解，不要翻译）: {json.dumps(ctx, ensure_ascii=False)}\n\n"
                + (f"上一轮问题（必须修正）: {json.dumps(fb, ensure_ascii=False)}\n\n" if fb else "")
                + f"待翻译 JSON: {json.dumps(src, ensure_ascii=False)}"
            )
            try:
                out = parse_json_obj(chat([{"role": "system", "content": SYSTEM_PROMPT},
                                           {"role": "user", "content": user}]))
                calls += 1
            except Exception as ex:  # malformed JSON / HTTP error -> retry whole batch
                print(f"[round {rnd}] batch {i//BATCH+1} failed: {ex}")
                for e in batch:
                    feedback[e["id"]] = "上一轮返回不是合法 JSON"
                next_pending.extend(batch)
                continue
            for k, e in keymap.items():
                r = results[e["id"]]
                r["rounds"] = rnd
                raw = out.get(k)
                if not isinstance(raw, str) or not raw.strip():
                    feedback[e["id"]] = "缺少该 key 的译文"
                    next_pending.append(e)
                    continue
                zh = autofix(e["en"], raw)
                hard, soft = qa(e["en"], zh, protected)
                if hard or (soft and rnd < MAX_ROUNDS):
                    feedback[e["id"]] = "；".join(hard + soft)
                    r["zh"], r["flags"] = zh, hard + soft
                    next_pending.append(e)
                else:
                    r["zh"], r["flags"] = zh, soft
                    feedback.pop(e["id"], None)
        print(f"[round {rnd}] translated {len(pending)}, retry {len(next_pending)}")
        pending = next_pending

    fallback = 0
    for e in pending:  # still failing hard gates after MAX_ROUNDS
        r = results[e["id"]]
        hard, _ = qa(e["en"], r["zh"] or "", protected) if r["zh"] else (["无译文"], [])
        if hard:
            r["flags"] = ["FALLBACK_EN: " + "；".join(hard)]
            r["zh"] = e["en"]
            fallback += 1

    out = {
        "model": MODEL, "generated_at": time.strftime("%Y-%m-%d %H:%M:%S"),
        "stats": {"total": len(entries), "fallback_en": fallback,
                  "warnings": sum(1 for r in results.values() if r["flags"] and not r["flags"][0].startswith("FALLBACK")),
                  "llm_calls": calls, "seconds": round(time.time() - t0, 1)},
        "entries": [{"id": k, **v} for k, v in results.items()],
    }
    out_path.write_text(json.dumps(out, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"[translate] {out['stats']} -> {out_path}")


if __name__ == "__main__":
    main()
