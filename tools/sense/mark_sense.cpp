// mark-sense: MARK's helper for the speech sense and grammar check.
// A separate program (not linked into MARK) because llama.cpp and whisper.cpp each bring their own copy of ggml.
//
//   mark-sense --model <file.gguf> --in <sentences.txt> --out <answers.txt> [--threads n]
//
// sentences.txt: one sentence per line, "<lang>\t<sentence>" (lang "de" or "en")
// answers.txt:   one line per sentence, in the same order: "OK", "GRAMMAR: <reason>" or "NONSENSE: <reason>"
//                (MARK parses it with parseSenseVerdict; anything else counts as unclear)
// Progress on stdout: "progress <done> <total>" after each sentence. Exit code 0 = all sentences answered.
//
// Built against a pinned llama.cpp commit (see .github/workflows/build.yml, LLAMA_COMMIT).
#include "llama.h"
#include <clocale>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

// the instructions: spoken dialogue from student films and audio dramas, judged gently
const char* kSystemEn =
    "You check single sentences of spoken dialogue from student films and audio dramas. "
    "Spoken language is fine: short or incomplete sentences, colloquial words, contractions, dialect and "
    "exclamations are natural in dialogue and are OK. Only report clear mistakes.\n"
    "Answer with exactly one line and nothing else:\n"
    "OK - if the sentence is grammatical and makes sense as spoken dialogue.\n"
    "GRAMMAR: <reason in at most 10 English words> - if it has a clear grammar mistake.\n"
    "NONSENSE: <reason in at most 10 English words> - if it does not make sense (wrong word, broken logic, garbled).";
const char* kSystemDe =
    "Du prüfst einzelne Sätze gesprochener Dialoge aus Studierendenfilmen und Hörspielen. "
    "Gesprochene Sprache ist in Ordnung: kurze oder unvollständige Sätze, Umgangssprache, Verkürzungen, Dialekt und "
    "Ausrufe sind im Dialog natürlich und OK. Melde nur klare Fehler.\n"
    "Antworte mit genau einer Zeile und sonst nichts:\n"
    "OK - wenn der Satz grammatikalisch richtig ist und als gesprochener Dialog Sinn ergibt.\n"
    "GRAMMAR: <Grund auf Deutsch, höchstens 10 Wörter> - bei einem klaren Grammatikfehler.\n"
    "NONSENSE: <Grund auf Deutsch, höchstens 10 Wörter> - wenn der Satz keinen Sinn ergibt (falsches Wort, kaputte Logik).";

void batchSet(llama_batch_ext* batch, const llama_token* tokens, int32_t n, llama_pos pos0) {
    llama_batch_ext_clear(batch);
    for (int32_t i = 0; i < n; ++i) {
        const int32_t idx = llama_batch_ext_add_token(batch, 0, tokens[i]);
        const llama_pos pos = pos0 + i;
        llama_batch_ext_set_pos(batch, idx, &pos);
    }
    llama_batch_ext_set_output_logits(batch, n - 1, true);
}

std::string oneLine(std::string s) {
    for (auto& c : s) if (c == '\n' || c == '\r' || c == '\t') c = ' ';
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    return s;
}

} // namespace

int main(int argc, char** argv) {
    std::setlocale(LC_NUMERIC, "C");
    std::string modelPath, inPath, outPath;
    int threads = (int)std::max(1u, std::thread::hardware_concurrency() / 2);
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--model")) modelPath = argv[i + 1];
        else if (!std::strcmp(argv[i], "--in")) inPath = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) outPath = argv[i + 1];
        else if (!std::strcmp(argv[i], "--threads")) threads = std::max(1, std::atoi(argv[i + 1]));
    }
    if (modelPath.empty() || inPath.empty() || outPath.empty()) {
        std::fprintf(stderr, "usage: mark-sense --model <file.gguf> --in <sentences.txt> --out <answers.txt> [--threads n]\n");
        return 2;
    }
    std::vector<std::pair<std::string, std::string>> sentences;   // lang, text
    {
        std::ifstream in(inPath);
        std::string line;
        while (std::getline(in, line)) {
            const size_t tab = line.find('\t');
            if (tab == std::string::npos) continue;
            sentences.push_back({ line.substr(0, tab), oneLine(line.substr(tab + 1)) });
        }
    }
    llama_log_set([](enum ggml_log_level level, const char* text, void*) { if (level >= GGML_LOG_LEVEL_ERROR) std::fprintf(stderr, "%s", text); }, nullptr);
    llama_backend_init();
    llama_model_params mp = llama_model_default_params();
    mp.n_gpu_layers = 99;   // Metal on the Mac; ignored where there is no GPU backend
    llama_model* model = llama_model_load_from_file(modelPath.c_str(), mp);
    if (!model) { std::fprintf(stderr, "cannot load the model\n"); return 3; }
    const llama_vocab* vocab = llama_model_get_vocab(model);
    llama_context_params cp = llama_context_default_params();
    cp.n_ctx = 2048; cp.n_batch = 2048;
    cp.n_threads = threads; cp.n_threads_batch = threads;
    llama_context* ctx = llama_init_from_model(model, cp);
    if (!ctx) { std::fprintf(stderr, "cannot create the context\n"); llama_model_free(model); return 3; }
    llama_sampler* smpl = llama_sampler_chain_init(llama_sampler_chain_default_params());
    llama_sampler_chain_add(smpl, llama_sampler_init_greedy());   // deterministic: the same sentence, the same answer
    llama_batch_ext* batch = llama_batch_ext_init(ctx);
    const char* tmpl = llama_model_chat_template(model, nullptr);

    std::ofstream out(outPath, std::ios::trunc);
    int done = 0;
    for (const auto& [lang, text] : sentences) {
        llama_memory_clear(llama_get_memory(ctx), true);
        llama_sampler_reset(smpl);
        const bool de = lang == "de";
        const std::string user = std::string(de ? "Satz: \"" : "Sentence: \"") + text + "\"";
        llama_chat_message msgs[2] = { { "system", de ? kSystemDe : kSystemEn }, { "user", user.c_str() } };
        std::vector<char> buf(8192);
        int n = llama_chat_apply_template(tmpl, msgs, 2, true, buf.data(), (int32_t)buf.size());
        if (n > (int)buf.size()) { buf.resize((size_t)n); n = llama_chat_apply_template(tmpl, msgs, 2, true, buf.data(), (int32_t)buf.size()); }
        std::string answer;
        if (n > 0) {
            const std::string prompt(buf.data(), (size_t)n);
            const int nt = -llama_tokenize(vocab, prompt.c_str(), (int32_t)prompt.size(), nullptr, 0, true, true);
            std::vector<llama_token> toks((size_t)std::max(0, nt));
            if (nt > 0 && llama_tokenize(vocab, prompt.c_str(), (int32_t)prompt.size(), toks.data(), (int32_t)toks.size(), true, true) >= 0) {
                const llama_token* t = toks.data();
                int count = (int)toks.size();
                llama_token next;
                for (int steps = 0; steps < 48; ++steps) {   // one short line is enough
                    const int used = llama_memory_seq_pos_max(llama_get_memory(ctx), 0) + 1;
                    if (used + count > (int)llama_n_ctx(ctx)) break;
                    batchSet(batch, t, count, used);
                    if (llama_process(ctx, LLAMA_PROCESS_TYPE_DECODE, batch) != 0) break;
                    next = llama_sampler_sample(smpl, ctx, -1);
                    if (llama_vocab_is_eog(vocab, next)) break;
                    char piece[256];
                    const int pn = llama_token_to_piece(vocab, next, piece, sizeof piece, 0, false);
                    if (pn < 0) break;
                    answer.append(piece, (size_t)pn);
                    if (answer.find('\n') != std::string::npos && answer.find_first_not_of(" \n") < answer.find('\n')) break;
                    t = &next; count = 1;
                }
            }
        }
        // the first non-empty line
        size_t b = answer.find_first_not_of(" \r\n");
        answer = b == std::string::npos ? std::string() : answer.substr(b);
        if (const size_t nl = answer.find('\n'); nl != std::string::npos) answer = answer.substr(0, nl);
        out << oneLine(answer) << "\n";
        out.flush();
        std::printf("progress %d %zu\n", ++done, sentences.size());
        std::fflush(stdout);
    }
    llama_batch_ext_free(batch);
    llama_sampler_free(smpl);
    llama_free(ctx);
    llama_model_free(model);
    llama_backend_free();
    return done == (int)sentences.size() ? 0 : 4;
}
