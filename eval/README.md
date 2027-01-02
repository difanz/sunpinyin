# Decoder evaluation

`harness` drives `CIMIContext` directly and measures how well pinyin is
converted back to text, including a simulation of the corrections a user
would have to make. It is meant for comparing decoder changes, not for users.

## Build

    scons                 # in the repository root: generates config.h and tables
    eval/build.sh         # writes eval/build/harness

`build.sh` compiles a copy of `src/` with `hooks.patch` applied. The patch only
exposes what the experiments need: the start state of the lattice, the beam
width and n-best filter, and a switch for the comma appended to every
composition.

## Test data

`prep.py` turns a parquet file of text into test lines. Text is segmented by
forward maximum matching against `dict.utf8`; every word is typed with its
most common reading, syllables separated by `'`. Characters outside the
lexicon break a sentence into runs.

    prep.py OPEN_GRAM_DIR dict.utf8 NAME FILE.parquet OUT.tok NSENTENCES

`NAME` selects the text column: `fineweb` (FineWeb-2, through open-gram's
`corpus/fineweb2text.py`), or `tnews`, `iflytek`, `csl`, `chid` (CLUE).

## Running

    harness lm_sc.t3g pydict_sc.bin test.tok MODE

| mode | unit that is decoded |
|---|---|
| `run` | a whole run of in-lexicon words |
| `runctx` | the same, starting from the two tokens before the run |
| `chunk M` | every M words of a run, each starting from scratch |
| `chunkctx M` | the same, each chunk starting from the two words before it |
| `oracle K BEAM` | a whole run, K-best with beam BEAM and no score filter |

`chunk` models typing phrase by phrase; `chunkctx` assumes the earlier
phrases were committed correctly. Chunk boundaries are word boundaries of the
reference, so results for different M are not comparable with each other.

Environment variables:

| variable | effect |
|---|---|
| `SIM=1` | simulate corrections instead of scoring the first result |
| `NBEST=k` | keep k results per state (`setMaxBest`) |
| `NOTAIL=1` | do not score a comma after the composition |
| `NODYNA=1` | static candidate order |

Without `SIM` the output is character accuracy, also split by the kind of
reference token: multi-character words, single characters, and single
characters next to another one (names and words the lexicon lacks).

With `SIM` a simulated user looks at the candidate list at the first
unconfirmed position: the n-best sentences followed by the word candidates.
If a sentence is right it is picked and the unit is done; otherwise the
longest correct word is picked and the decoder searches again. Reported:
`first_hit`, the share of units whose first result is right, and
`keys/100chars`, one key per pick plus one per page of ten candidates
skipped. Every unit costs at least one key, so compare within a mode.

## Results

`lm_sc.3gm.arpa-20270101` with `dict.utf8-20131214`, first 600 sentences of
each test set. Keys per 100 characters, lower is better:

| mode | configuration | TNEWS | FineWeb-2 | iflytek |
|---|---|---|---|---|
| `run` | default | 31.9 | 30.6 | 28.6 |
| `run` | `NBEST=3` | 25.6 | 24.5 | 22.5 |
| `chunk 3` | default | 37.5 | 36.3 | 33.3 |
| `chunkctx 3` | default | 36.8 | 35.7 | 32.9 |
| `chunkctx 3` | `NBEST=3` | 32.1 | 31.3 | 28.7 |
| `chunkctx 3` | `NBEST=3 NOTAIL=1` | 31.1 | 30.5 | 27.9 |
| `chunk 2` | default | 43.5 | 43.4 | 38.9 |
| `chunkctx 2` | default | 42.0 | 41.9 | 38.2 |
| `chunkctx 2` | `NBEST=3 NOTAIL=1` | 37.6 | 37.4 | 34.3 |

Character accuracy of `run` by kind of reference token, first 1500 sentences:

| test set | multi-character words | single characters | adjacent single characters |
|---|---|---|---|
| TNEWS | 93.2% | 82.1% | 66.1% |
| FineWeb-2 | 93.7% | 88.1% | 64.7% |
| iflytek | 94.0% | 88.8% | 65.2% |
| CSL | 92.6% | 87.5% | 64.8% |
| ChID | 93.0% | 88.5% | 66.8% |

`oracle 50 512`, character accuracy of the best of the first K results:

| test set | K=1 | K=2 | K=5 | K=10 | K=50 |
|---|---|---|---|---|---|
| TNEWS | 89.7% | 93.1% | 95.7% | 96.9% | 98.8% |
| FineWeb-2 | 90.7% | 93.4% | 95.6% | 96.6% | 97.9% |
| iflytek | 92.0% | 94.5% | 96.7% | 97.5% | 98.7% |
| ChID | 90.6% | 93.3% | 95.6% | 96.8% | 98.3% |
| CSL | 89.4% | 91.9% | 94.1% | 95.3% | 97.1% |

Two changes were tried and made no difference or were worse, and are not in
the harness: weakening the lexicon cost factor that `searchFrom()` multiplies
into every word (`ic * exp2_tbl[cost]`), and ordering the word candidates by
the score of the best sentence through each of them.
