# Decoder evaluation

`harness` drives `CIMIContext` directly and measures how well pinyin is
converted back to text, including a simulation of the corrections a user
would have to make. It is meant for comparing decoder changes, not for users.

## Build

    scons                 # in the repository root: generates config.h and tables
    eval/build.sh         # writes eval/build/harness

`build.sh` compiles a copy of `src/` with `hooks.patch` applied. The patch only
exposes what the experiments need: the beam width, the n-best filter, and the
composition length from which a trailing comma is assumed.

## Test data

`prep.py` turns a parquet file of text into test lines. Text is segmented by
forward maximum matching against `dict.utf8`; every word is typed with its
most common reading, syllables separated by `'`. Characters outside the
lexicon break a sentence into runs.

    prep.py OPEN_GRAM_DIR dict.utf8 NAME FILE.parquet OUT.tok NSENTENCES

`NAME` selects the text column: `fineweb` (FineWeb-2, through open-gram's
`corpus/fineweb2text.py`), `tnews`, `iflytek`, `csl`, `chid` (CLUE), or `text`
for a plain UTF-8 file with one document per line instead of a parquet file.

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
| `NBEST=k` | keep k results per state (`setMaxBest`), default 3 |
| `TAILMIN=n` | assume a comma after compositions of n syllables or more, default 8; 0 for always |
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
each test set. "Before" is the decoder as it was (`NBEST=1 TAILMIN=0`,
modes `run` and `chunk`); "after" has three sentence candidates, the words
committed before as context and no comma after short compositions (the
defaults, modes `runctx` and `chunkctx`).

| typed as | test set | keys per 100 characters | first result right | character accuracy |
|---|---|---|---|---|
| whole runs | TNEWS | 31.9 → 25.6 | 59.7% → 60.4% | 89.0% → 89.2% |
| whole runs | FineWeb-2 | 30.6 → 24.5 | 59.4% → 63.3% | 89.6% → 90.9% |
| whole runs | iflytek | 28.6 → 22.4 | 64.0% → 67.2% | 90.9% → 92.1% |
| 3 words at a time | TNEWS | 37.5 → 31.0 | 64.5% → 71.7% | 85.8% → 88.7% |
| 3 words at a time | FineWeb-2 | 36.3 → 30.5 | 67.7% → 74.3% | 87.1% → 90.2% |
| 3 words at a time | iflytek | 33.3 → 28.0 | 71.3% → 76.5% | 89.2% → 91.3% |
| 2 words at a time | TNEWS | 43.5 → 37.7 | 66.6% → 74.6% | 83.8% → 87.8% |
| 2 words at a time | FineWeb-2 | 43.4 → 37.4 | 67.0% → 76.9% | 83.7% → 89.2% |
| 2 words at a time | iflytek | 38.9 → 34.3 | 73.5% → 80.1% | 87.4% → 90.9% |

The threshold of 8 syllables for the comma is where the gain levelled off:
with `chunkctx 3` on TNEWS, 32.1 keys for always, 31.6 for 5, 31.4 for 6,
31.0 for 8 and for never; whole runs are the same for 0 and 8 and slightly
worse for never.

Character accuracy of `run` by kind of reference token, first 1500 sentences,
before the changes:

| test set | multi-character words | single characters | adjacent single characters |
|---|---|---|---|
| TNEWS | 93.2% | 82.1% | 66.1% |
| FineWeb-2 | 93.7% | 88.1% | 64.7% |
| iflytek | 94.0% | 88.8% | 65.2% |
| CSL | 92.6% | 87.5% | 64.8% |
| ChID | 93.0% | 88.5% | 66.8% |

`oracle 50 512`, character accuracy of the best of the first K results, before
the changes:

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

## Extending the lexicon: tried, no gain

The low accuracy on adjacent single characters suggested that the lexicon of
2013 lacks words. To test it, 37,822 words were mined from 700 MB of FineWeb-2
text (sequences of tokens with a single character among them, at least 50
occurrences in at least 20 documents, cohesion of 5 bits, 2.5 bits of entropy
on either side) and appended to `dict.utf8`. Two models were then trained with
`SLM-train.mk` on the same 1.2 GB of FineWeb-2, one with each lexicon.

The new words cover 7 to 9% of the characters of the test sets and bring
adjacent single characters down from 13.0% to 8.5% on TNEWS. Accuracy did not
follow. Mode `run`, first 600 sentences:

| test set | character accuracy | keys per 100 characters |
|---|---|---|
| TNEWS | 90.30% → 90.25% | 24.4 → 24.1 |
| FineWeb-2 | 90.89% → 90.79% | 24.2 → 23.8 |
| iflytek | 92.68% → 92.79% | 21.5 → 21.1 |
| CSL | 87.98% → 87.84% | |
| ChID | 90.67% → 90.74% | |

A frequent sequence of two or three characters is already within reach of a
trigram over single characters, so making it a word adds little. What is left
among the adjacent single characters is mostly names of people, products and
fictional characters, which no general lexicon holds. With the reference
segmentation of the old lexicon, `chunkctx 3` is 0.3 to 0.6 points worse with
the new one; the likely cause, not verified, is that chunks then cut through
its words.

The same two models show how much the training text matters: trained on 1.2 GB
of FineWeb-2 alone, the old lexicon reaches 90.30% on TNEWS and 92.68% on
iflytek, against 89.24% and 91.97% for the 20270101 release, which adds
Chinese Wikipedia; on CSL, abstracts of papers, the release is ahead, 89.48%
to 87.98%.

## Training text and model size

Models trained with `SLM-train.mk` and `dict.utf8-20131214` on 1.2 GB of text,
of which 0%, 10% or 40% is Chinese Wikipedia (`wikimedia/wikipedia`
`20231101.zh`, the last 5,000 articles held out as the `wiki` test set) and
the rest FineWeb-2. "Large" prunes to 5,000,000 bigrams and 3,000,000 trigrams
instead of 2,500,000 and 1,000,000, which takes `lm_sc.t3g` from 39 MB to
85 MB. Character accuracy, mode `run`, first 600 sentences of each set:

| Wikipedia | size | TNEWS | FineWeb-2 | iflytek | ChID | CSL | wiki |
|---|---|---|---|---|---|---|---|
| 0% | default | 90.30% | 90.89% | 92.68% | 90.67% | 87.98% | 84.60% |
| 10% | default | 89.87% | 90.53% | 92.41% | 90.78% | 88.12% | 86.66% |
| 40% | default | 88.44% | 89.68% | 91.29% | 90.35% | 88.25% | 89.01% |
| 0% | large | 91.24% | 91.42% | 93.18% | 91.47% | 89.04% | 85.70% |
| 10% | large | 90.73% | 91.30% | 93.08% | 91.37% | 89.25% | 87.77% |
| 40% | large | 88.93% | 90.35% | 91.91% | 90.82% | 89.15% | 89.91% |
| 20270101 release | default | 89.24% | 90.61% | 91.97% | 90.58% | 89.48% | 89.74% |

The release was trained on 5.3 GB, 43% of it Wikipedia, and on a dump that
contains the `wiki` test articles, so its last column is too high.

Wikipedia in the training text buys accuracy on encyclopedic text and costs
it everywhere else; abstracts of papers (CSL) hardly notice. A tenth of
Wikipedia keeps most of both. The larger model gains 0.5 to 1.1 points on
every set for about 10% more decoding time; pruning to 8,000,000 and
6,000,000 (143 MB) adds nothing more on TNEWS, FineWeb-2 and iflytek.

A model trained that way on 5.0 GB, 505 MB of Wikipedia and the first 4.5 GB
that `fineweb2text.py` writes for `train/000_00000.parquet`, with
`SLM3_KEEP='100000 5000000 3000000'`, against the 20270101 release on all
4,000 sentences of each set:

| | TNEWS | FineWeb-2 | iflytek | ChID | CSL | wiki |
|---|---|---|---|---|---|---|
| 20270101 release | 89.30% | 90.69% | 92.40% | 90.28% | 89.59% | 90.39% |
| 10% Wikipedia, large | 91.27% | 92.22% | 93.95% | 91.56% | 90.45% | 89.26% |
