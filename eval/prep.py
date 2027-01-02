#!/usr/bin/env python3
"""Turn text into test lines for the decoder harness.
Line = one sentence; tokens: W:id:hanzi:py'py | P:id | B (out-of-lexicon break)."""
import sys, re, random
import pyarrow.parquet as pq
OG = sys.argv[1]; sys.path.insert(0, OG + '/corpus')
dict_path, name, parquet, out_path, nsent = sys.argv[2:7]
nsent = int(nsent)

words, punct = {}, {}
for line in open(dict_path, encoding='utf-8'):
    f = line.split()
    if len(f) < 2 or f[0].startswith('<'): continue
    wid = int(f[1])
    if len(f) == 2:
        if 70 <= wid < 100: punct[f[0]] = wid
        continue
    best, bw = None, -1.0
    for p in f[2:]:
        py, _, w = p.partition(':')
        w = float(w.rstrip('%')) if w else 100.0
        if w > bw: best, bw = py, w
    words[f[0]] = (wid, best)
maxlen = max(map(len, words))

def tokenize(s):
    out, i = [], 0
    while i < len(s):
        for l in range(min(maxlen, len(s) - i), 0, -1):
            w = s[i:i + l]
            if w in words:
                out.append('W:%d:%s:%s' % (words[w][0], w, words[w][1])); i += l; break
        else:
            c = s[i]; i += 1
            if c in punct: out.append('P:%d' % punct[c])
            elif not out or out[-1] != 'B': out.append('B')
    return out

def texts():
    if name == 'text':          # a plain UTF-8 file, one document per line
        for line in open(parquet, encoding='utf-8'):
            yield from re.split(r'(?<=[。！？!?])', line.strip())
        return
    f = pq.ParquetFile(parquet)
    if name == 'fineweb':
        from fineweb2text import work
        for b in f.iter_batches(batch_size=256, columns=['text']):
            for t in b.column(0).to_pylist():
                yield from work(t)
    else:
        col = {'tnews': 'sentence', 'iflytek': 'sentence', 'csl': 'abst', 'chid': 'content'}[name]
        for row in f.read(columns=[col]).column(0).to_pylist():
            for t in (row if isinstance(row, list) else [row]):
                yield from re.split(r'(?<=[。！？!?\n])|#idiom\d+#', t)

sents = [s.strip() for s in texts() if s and len(s.strip()) >= 6]
random.Random(20270101).shuffle(sents)
n = 0
with open(out_path, 'w', encoding='utf-8') as o:
    for s in sents:
        toks = tokenize(s)
        if sum(t[0] == 'W' for t in toks) < 3: continue
        o.write(' '.join(toks) + '\n'); n += 1
        if n >= nsent: break
print(name, len(sents), 'sentences available,', n, 'written')
