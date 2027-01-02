// Decoder evaluation harness for sunpinyin. Usage: harness lm pydict test.tok mode [args]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <set>
#include <chrono>
#include "imi_context.h"
#include "imi_data.h"
#include "pinyin_seg.h"

struct Tok { char type; unsigned id; std::vector<unsigned> han; std::string py; };

static std::vector<unsigned> utf8(const std::string& s) {
    std::vector<unsigned> r;
    for (size_t i = 0; i < s.size(); ) {
        unsigned char c = s[i]; unsigned cp; int n;
        if (c < 0x80) { cp = c; n = 1; } else if (c < 0xE0) { cp = c & 0x1F; n = 2; }
        else if (c < 0xF0) { cp = c & 0x0F; n = 3; } else { cp = c & 0x07; n = 4; }
        for (int k = 1; k < n; k++) cp = (cp << 6) | (s[i + k] & 0x3F);
        r.push_back(cp); i += n;
    }
    return r;
}

struct Ctx : CIMIContext {
    bool syl(unsigned fr) { return m_lattice[fr].isSyllableFrame(); }
    void build(IPySegmentor& s) { _buildLattice(s.getSegments(), 1, true); }
    void setStart(CThreadSlm::TState st) {
        m_lattice[0].m_latticeStates.clear();
        TLatticeState s(-1.0, 0); s.m_slmState = st;
        m_lattice[0].m_latticeStates.add(s);
    }
};

static CIMIData data;
static Ctx ctx;

// decode words[b,e); returns n-best strings (deduplicated, in rank order)
static void build(const std::vector<Tok>& w, size_t b, size_t e, CThreadSlm::TState start) {
    static CQuanpinSegmentor seg;
    static CGetFuzzySyllablesOp<CPinyinData> fz; static CGetCorrectionPairOp cp; static CGetFuzzySegmentsOp fs;
    seg.setGetFuzzySyllablesOp(&fz); seg.setGetCorrectionPairOp(&cp); seg.setGetFuzzySegmentsOp(&fs);
    seg.clear(); ctx.clear(); ctx.setStart(start);
    for (size_t i = b; i < e; i++) {
        if (i > b) seg.push('\'');
        for (char c : w[i].py) seg.push(c);
    }
    ctx.build(seg);
}

static std::vector<std::vector<unsigned> > nbest(unsigned from = 0) {
    std::vector<std::vector<unsigned> > out;
    std::set<std::vector<unsigned> > seen;
    for (size_t r = 0; r < ctx.getNBest(); r++) {
        wstring ws; ctx.getBestSentence(ws, r, from);
        std::vector<unsigned> v(ws.begin(), ws.end());
        if (seen.insert(v).second) out.push_back(v);
    }
    return out;
}

static CThreadSlm::TState advance(CThreadSlm::TState st, unsigned wid) {
    CThreadSlm::TState r; data.getSlm()->transfer(st, wid, r);
    return data.getSlm()->historify(r);
}

static long s_units, s_first, s_sel, s_keys, s_fail, s_sentHit, s_rankSum, s_wordSel, s_offPage;
static const int PAGE = 10;

// Simulated user: pick, from the candidate list at the first unconfirmed
// position, the entry covering the most correct characters, until all is right.
static void simulate(const std::vector<unsigned>& ref) {
    unsigned start = 0; size_t pos = 0; bool first = true;
    s_units++;
    for (int guard = 0; guard < 200; guard++) {
        std::vector<std::vector<unsigned> > sents = nbest(start);
        std::vector<unsigned> rest(ref.begin() + pos, ref.end());
        for (size_t r = 0; r < sents.size(); r++) if (sents[r] == rest) {
            s_sel++; s_keys += 1 + r / PAGE; s_first += first && r == 0; s_sentHit += r > 0;
            return;
        }
        first = false;
        CCandidates cl; ctx.getCandidates(start, cl);
        int pick = -1; size_t plen = 0;
        for (size_t i = 0; i < cl.size(); i++) {
            size_t n = 0; while (cl[i].m_cwstr[n]) n++;
            if (n <= plen || n > rest.size()) continue;
            bool ok = true; for (size_t k = 0; k < n && ok; k++) ok = cl[i].m_cwstr[k] == rest[k];
            if (ok) { pick = i; plen = n; }
        }
        if (pick < 0) { s_fail++; return; }
        CCandidate chosen = cl[pick];
        int rank = pick;
        int idx = sents.size() + rank;
        s_sel++; s_wordSel++; s_keys += 1 + idx / PAGE; s_rankSum += rank; s_offPage += idx >= PAGE;
        ctx.makeSelection(chosen);
        start = chosen.m_end; pos += plen;
        while (start < ctx.getLastFrIdx() && !ctx.getLattice()[start + 1].isUnusedFrame() && !ctx.syl(start + 1)) start++;
        if (pos == ref.size()) return;
    }
    s_fail++;
}

int main(int argc, char** argv) {
    if (argc < 5) return 1;
    std::string mode = argv[4];
    int chunk = 0, K = 1; bool useCtx = false, oracle = false;
    // modes: run | runctx | chunk M | chunkctx M | oracle K BEAM
    if (mode == "runctx") useCtx = true;
    else if (mode == "chunk") chunk = atoi(argv[5]);
    else if (mode == "chunkctx") { chunk = atoi(argv[5]); useCtx = true; }
    else if (mode == "oracle") {
        oracle = true; K = atoi(argv[5]);
        CLatticeStates::beam_width = atoi(argv[6]); CLatticeStates::no_filter = true;
    }
    if (getenv("NOTAIL")) g_noTailComma = true;
    bool sim = getenv("SIM") != NULL;
    if (getenv("NBEST")) K = atoi(getenv("NBEST"));
    if (!data.loadResource(argv[1], argv[2])) return 2;
    ctx.setCoreData(&data); ctx.setMaxBest(K);
    ctx.setNonCompleteSyllable(false); ctx.setCharsetLevel(3);
    ctx.setDynamicCandidateOrder(!getenv("NODYNA"));

    static const int KS[] = {1, 2, 5, 10, 20, 50, 100};
    const int NK = 7;
    long units = 0, chars = 0, okchars = 0, okunits = 0, nodecode = 0;
    long c1 = 0, ok1 = 0, cm = 0, okm = 0, cs = 0, oks = 0; long hit[NK] = {0}, ochars[NK] = {0}; double nbestSum = 0;
    FILE* f = fopen(argv[3], "r"); char* line = NULL; size_t cap = 0;
    auto t0 = std::chrono::steady_clock::now();
    while (getline(&line, &cap, f) > 0) {
        std::vector<Tok> toks;
        for (char* p = strtok(line, " \n"); p; p = strtok(NULL, " \n")) {
            Tok t; t.type = p[0]; t.id = 0;
            if (t.type != 'B') {
                std::string s(p + 2); size_t a = s.find(':');
                t.id = atoi(s.substr(0, a).c_str());
                if (t.type == 'W') {
                    size_t c = s.find(':', a + 1);
                    t.han = utf8(s.substr(a + 1, c - a - 1)); t.py = s.substr(c + 1);
                }
            }
            toks.push_back(t);
        }
        for (size_t i = 0; i < toks.size(); ) {
            if (toks[i].type != 'W') { i++; continue; }
            size_t j = i; while (j < toks.size() && toks[j].type == 'W') j++;
            size_t syl = 0; for (size_t k = i; k < j; k++) syl += toks[k].han.size();
            if (syl > 60) { i = j; continue; }
            size_t step = chunk ? chunk : j - i;
            for (size_t b = i; b < j; b += step) {
                size_t e = std::min(j, b + step);
                CThreadSlm::TState st;
                if (useCtx) {   // up to two preceding tokens of the same sentence
                    size_t s0 = b; int n = 0;
                    while (s0 > 0 && n < 2 && toks[s0 - 1].type != 'B') { s0--; n++; }
                    for (size_t k = s0; k < b; k++) st = advance(st, toks[k].id);
                }
                std::vector<unsigned> ref;
                for (size_t k = b; k < e; k++) ref.insert(ref.end(), toks[k].han.begin(), toks[k].han.end());
                build(toks, b, e, st);
                if (sim) { chars += ref.size(); simulate(ref); continue; }
                std::vector<std::vector<unsigned> > nb = nbest();
                units++; chars += ref.size(); nbestSum += nb.size();
                if (nb.empty() || nb[0].size() != ref.size()) { nodecode++; continue; }
                size_t best = 0; int firstHit = -1;
                std::vector<size_t> bestAt(nb.size());
                for (size_t r = 0; r < nb.size(); r++) {
                    size_t ok = 0;
                    if (nb[r].size() == ref.size())
                        for (size_t k = 0; k < ref.size(); k++) ok += nb[r][k] == ref[k];
                    if (r == 0) {
                        okchars += ok; okunits += ok == ref.size();
                        size_t p = 0;
                        for (size_t k = b; k < e; k++) for (size_t q = 0; q < toks[k].han.size(); q++, p++) {
                            bool good = nb[0][p] == ref[p];
                            bool adj = toks[k].han.size() == 1 && ((k > 0 && toks[k-1].type == 'W' && toks[k-1].han.size() == 1) || (k + 1 < toks.size() && toks[k+1].type == 'W' && toks[k+1].han.size() == 1));
                            if (adj) { cs++; oks += good; } else if (toks[k].han.size() == 1) { c1++; ok1 += good; } else { cm++; okm += good; }
                        }
                    }
                    if (ok > best) best = ok;
                    bestAt[r] = best;
                    if (firstHit < 0 && ok == ref.size()) firstHit = r;
                }
                if (oracle) for (int q = 0; q < NK; q++) {
                    size_t r = std::min((size_t)KS[q], nb.size()) - 1;
                    ochars[q] += bestAt[r];
                    hit[q] += firstHit >= 0 && firstHit < KS[q];
                }
            }
            i = j;
        }
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (!sim) printf("units=%ld chars=%ld char_acc=%.2f%% unit_acc=%.2f%% nodecode=%ld ms/unit=%.2f avg_nbest=%.1f\n",
           units, chars, 100.0 * okchars / chars, 100.0 * okunits / units, nodecode, ms / units, nbestSum / units);
    if (sim) {
        printf("SIM units=%ld chars=%ld first_hit=%.2f%% keys/100chars=%.2f sel/unit=%.3f word_sel/100chars=%.2f mean_word_rank=%.2f offpage=%.2f%% sent_hit_r>0=%ld fail=%ld ms/unit=%.1f\n",
               s_units, chars, 100.0 * s_first / s_units, 100.0 * s_keys / chars, (double)s_sel / s_units,
               100.0 * s_wordSel / chars, s_wordSel ? (double)s_rankSum / s_wordSel : 0.0,
               s_wordSel ? 100.0 * s_offPage / s_wordSel : 0.0, s_sentHit, s_fail, ms / s_units);
        return 0;
    }
    printf("  isolated single-char: %ld acc=%.2f%% | runs of single-char: %ld acc=%.2f%% | multi-char: %ld acc=%.2f%%\n",
           c1, 100.0 * ok1 / c1, cs, 100.0 * oks / cs, cm, 100.0 * okm / cm);
    if (oracle) for (int q = 0; q < NK && KS[q] <= K; q++)
        printf("  top-%d: unit_hit=%.2f%% oracle_char_acc=%.2f%%\n", KS[q], 100.0 * hit[q] / units, 100.0 * ochars[q] / chars);
    return 0;
}
